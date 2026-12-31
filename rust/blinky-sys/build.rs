//! Compiles the library with the compiler of the system. `docs/adr/0022-crates-for-rust.md` says why it is so.
use std::env;
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicUsize, Ordering};
use std::sync::Mutex;
use std::thread;

fn main() {
    let root = root();
    let mut files = Vec::new();
    for layer in entries(&root.join("src")) {
        if layer.is_dir() {
            files.extend(sources(&layer));
        }
    }
    for module in ["vim", "lsp", "together", "large"] {
        if has(module) {
            files.extend(sources(&root.join("modules").join(module)));
        }
    }
    files.extend(sources(&root.join("grammars")).into_iter().filter(|file| is_asked(file)));

    let mut build = cc::Build::new();
    if build.get_compiler().is_like_msvc() && !build.get_compiler().is_like_clang() {
        panic!("Blinky needs clang or gcc: the compiler of Microsoft does not know its C. Set CC=clang-cl");
    }
    // The same as CMake. Without `-ffp-contract=off` the last bit of a number may be another one.
    build
        .include(root.join("include"))
        .include(root.join("src"))
        .include(root.join("modules"))
        .include(root.join("grammars"))
        .std("c11")
        .flag_if_supported("-fvisibility=hidden")
        .flag_if_supported("-ffp-contract=off")
        .warnings(false);
    // Nobody debugs the core from an app, and without this a long file is slow in a debug build.
    if env::var("OPT_LEVEL").as_deref() == Ok("0") {
        build.opt_level(2);
    }
    if env::var("CARGO_CFG_TARGET_ARCH").as_deref() == Ok("x86") {
        build.flag_if_supported("-msse2").flag_if_supported("-mfpmath=sse");
    }
    compile(&build, &files);

    for folder in ["src", "include", "grammars", "modules"] {
        println!("cargo::rerun-if-changed={}", root.join(folder).display());
    }
    println!("cargo::metadata=include={}", root.join("include").display());
}

/// As many at the same time as cargo was asked for. `cc` can do it too, and then it needs two crates more.
fn compile(build: &cc::Build, files: &[PathBuf]) {
    let jobs = env::var("NUM_JOBS").ok().and_then(|jobs| jobs.parse().ok()).unwrap_or(1);
    let next = AtomicUsize::new(0);
    let objects = Mutex::new(Vec::new());
    thread::scope(|scope| {
        for _ in 0..usize::clamp(jobs, 1, files.len()) {
            scope.spawn(|| {
                while let Some(file) = files.get(next.fetch_add(1, Ordering::Relaxed)) {
                    let made = build.clone().file(file).compile_intermediates();
                    objects.lock().expect("no compiler stopped").extend(made);
                }
            });
        }
    });
    let mut objects = objects.into_inner().expect("no compiler stopped");
    objects.sort(); // The same library in every build.
    build.clone().objects(objects).compile("blinky");
}

/// Where the C is: `c/` of the package, or of the repository, where it has links. Where git wrote a link as a file,
/// as it may do on Windows, the repository is two folders up.
fn root() -> PathBuf {
    let here =
        PathBuf::from(env::var_os("CARGO_MANIFEST_DIR").expect("cargo says where the crate is"));
    [here.join("c"), here.join("../..")]
        .into_iter()
        .find(|root| root.join("include/blinky.h").is_file() && root.join("src/api").is_dir())
        .expect("the sources in C are neither in `c/` nor in the repository around this crate")
}

fn has(feature: &str) -> bool {
    env::var_os(format!("CARGO_FEATURE_{}", feature.to_uppercase().replace('-', "_"))).is_some()
}

/// `grammars/cpp.c` is `lang-cpp`. `all.c` names all of them, and `files.c` is of the tests.
fn is_asked(file: &Path) -> bool {
    let name = file.file_stem().and_then(|name| name.to_str()).unwrap_or_default();
    let language = name.split_once("_tag_").map_or(name, |(language, _)| language);
    has(&format!("lang-{language}"))
}

fn entries(folder: &Path) -> Vec<PathBuf> {
    let all = fs::read_dir(folder).unwrap_or_else(|error| panic!("{}: {error}", folder.display()));
    let mut paths: Vec<_> =
        all.map(|entry| entry.expect("the folder can be read").path()).collect();
    paths.sort(); // The same build in every computer.
    paths
}

fn sources(folder: &Path) -> Vec<PathBuf> {
    entries(folder)
        .into_iter()
        .filter(|path| path.extension().is_some_and(|end| end == "c"))
        .collect()
}

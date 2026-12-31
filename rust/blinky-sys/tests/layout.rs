//! What the tool wrote is what the library has: `blk_layout_json` says the size of each struct, the place of each
//! field, and each number.
use blinky_sys as sys;
use std::collections::HashMap;
use std::ptr;

fn json() -> String {
    // SAFETY: without a buffer it only answers how many bytes it has.
    let bytes = unsafe { sys::blk_layout_json(ptr::null_mut(), 0) };
    let mut text = vec![0; bytes as usize];
    // SAFETY: there is room for all of them.
    unsafe { sys::blk_layout_json(text.as_mut_ptr().cast(), bytes) };
    String::from_utf8(text).expect("it is UTF-8")
}

/// `"name":` and its number, or the one of `inside` if it is an object, by the path of names, as `blk_edit.start`.
/// It is not a reader of any JSON: only of this one, which has no spaces and no strange letters.
fn numbers(json: &str) -> HashMap<String, i64> {
    let mut found = HashMap::new();
    let mut path: Vec<&str> = Vec::new();
    let mut name = "";
    let mut rest = json;
    while let Some(letter) = rest.chars().next() {
        match letter {
            '{' => path.push(name),
            '}' => drop(path.pop()),
            '"' => {
                let end = rest[1..].find('"').expect("a name ends") + 1;
                name = &rest[1..end];
                rest = &rest[end..];
            }
            '-' | '0'..='9' => {
                let end = rest.find([',', '}']).expect("a number ends");
                let parts: Vec<_> = path[1..].iter().copied().chain([name]).collect();
                found.insert(parts.join("."), rest[..end].parse().expect("a number"));
                rest = &rest[end..];
                continue;
            }
            _ => {}
        }
        rest = &rest[1..];
    }
    found
}

#[test]
fn each_struct_is_the_same() {
    let there = numbers(&json());
    let structs = there.keys().filter(|key| key.starts_with("structs.") && key.ends_with(".size"));
    let structs = structs.filter(|key| key.matches('.').count() == 2).count();
    assert!(structs > 50, "only {structs} were read");
    assert_eq!(structs, sys::LAYOUT.len(), "one is only in one of the two");
    for (name, size, fields) in sys::LAYOUT {
        assert_eq!(there.get(&format!("structs.{name}.size")), Some(&(*size as i64)), "{name}");
        let prefix = format!("structs.{name}.fields.");
        let count = there.keys().filter(|key| key.starts_with(&prefix)).count();
        assert_eq!(count, fields.len(), "the fields of {name}");
        for (field, offset) in *fields {
            let place = there.get(&format!("{prefix}{field}.offset"));
            assert_eq!(place, Some(&(*offset as i64)), "{name}.{field}");
        }
    }
}

#[test]
fn each_number_is_the_same() {
    let there = numbers(&json());
    let there: HashMap<_, _> = there
        .iter()
        .filter_map(|(key, value)| Some((key.strip_prefix("constants.")?, *value)))
        .collect();
    let here: HashMap<_, _> = sys::NUMBERS.iter().copied().collect();
    assert!(here.len() > 300, "only {} were read", here.len());
    assert_eq!(here, there);
}

/// The structs of the modules are in no JSON, so a compiler looks at them: a file with what the tool wrote, where each
/// place that is not so is an error.
#[test]
fn each_struct_of_a_module_is_the_same() {
    let mut code = String::from("#include <stddef.h>\n");
    let mut count = 0;
    let mut add = |header: &str, layout: &[sys::prelude::Layout]| {
        code += &format!("#include \"{header}\"\n");
        for (name, size, fields) in layout {
            count += 1;
            code += &format!("_Static_assert(sizeof({name}) == {size}, \"{name}\");\n");
            for (field, offset) in *fields {
                code += &format!(
                    "_Static_assert(offsetof({name}, {field}) == {offset}, \"{name}.{field}\");\n"
                );
            }
        }
    };
    add("blinky.h", sys::LAYOUT);
    #[cfg(feature = "vim")]
    add("blinky_vim.h", sys::vim::LAYOUT);
    #[cfg(feature = "lsp")]
    add("blinky_lsp.h", sys::lsp::LAYOUT);
    #[cfg(feature = "together")]
    add("blinky_together.h", sys::together::LAYOUT);
    #[cfg(feature = "large")]
    add("blinky_large.h", sys::large::LAYOUT);
    assert!(count >= sys::LAYOUT.len());
    compile(&code).expect("the compiler agrees");
    let wrong = "#include <stdint.h>\n_Static_assert(sizeof(uint32_t) == 5, \"wrong\");\n";
    assert!(compile(wrong).is_err(), "it takes anything");
}

fn compile(code: &str) -> Result<(), String> {
    let file =
        std::path::Path::new(env!("CARGO_TARGET_TMPDIR")).join(format!("layout-{}.c", code.len()));
    std::fs::write(&file, code).expect("the folder of the tests can be written");
    let compiler = std::env::var("CC").unwrap_or_else(|_| "cc".into());
    let answer = std::process::Command::new(&compiler)
        .args(["-std=c11", "-fsyntax-only", "-DBLK_UNSTABLE", "-I"])
        .arg(concat!(env!("CARGO_MANIFEST_DIR"), "/c/include"))
        .arg(&file)
        .output()
        .unwrap_or_else(|error| panic!("{compiler}: {error}"));
    let text = String::from_utf8_lossy(&answer.stderr).into_owned();
    if answer.status.success() {
        Ok(())
    } else {
        Err(text)
    }
}

#[test]
fn has_only_the_grammars_that_were_asked_for() {
    let expected = usize::from(cfg!(feature = "lang-rust"))
        + 7 * usize::from(cfg!(feature = "lang-freemarker2"));
    // With the first one there are all of them: nobody asks for that one alone here.
    if cfg!(feature = "lang-abap") {
        assert!(sys::grammars().len() > 90);
    } else {
        assert_eq!(sys::grammars().len(), expected);
    }
}

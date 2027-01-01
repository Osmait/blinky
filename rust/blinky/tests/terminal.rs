//! What may lose a text in the example of a terminal: how it reads the keys, how it saves, and how it leaves.
#![cfg(unix)]
// Its `main`, and what paints, run only in a terminal.
#[allow(dead_code)]
#[path = "../examples/terminal.rs"]
mod terminal;

use std::fs;
use std::os::unix::fs::{symlink, MetadataExt, PermissionsExt};
use std::path::{Path, PathBuf};
use std::process::Command;
use terminal::{App, Key, Keys};

const SAVE: &[u8] = b"\x13";
const LEAVE: &[u8] = b"\x11";

/// The same numbers each time.
struct Chance(u64);

impl Chance {
    fn below(&mut self, most: usize) -> usize {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 7;
        self.0 ^= self.0 << 17;
        (self.0 % most as u64) as usize
    }
}

fn text(text: &str) -> Key {
    Key::Text(text.to_owned())
}

fn other(bytes: &[u8]) -> Key {
    Key::Other(bytes.to_vec())
}

/// What a terminal sends, and the key that it is.
fn samples() -> Vec<(Vec<u8>, Key)> {
    let mut samples: Vec<_> = ["a", "(", "é", "漢", "🦀", "👩‍🚀", "e\u{301}", "two words"]
        .iter()
        .map(|letters| (letters.as_bytes().to_vec(), text(letters)))
        .collect();
    let keys: [&[u8]; 17] = [
        b"\r",
        b"\t",
        b"\x7F",
        SAVE,
        LEAVE,
        b"\x1b[A",
        b"\x1bOB",
        b"\x1b[1;2C",
        b"\x1b[1;5D",
        b"\x1b[3~",
        b"\x1b[Z",
        b"\x1b[[A",
        b"\x1b[<0;12;3M",
        b"\x1b[<0;12;3m",
        b"\x1bf",
        "\x1bé".as_bytes(),
        "\x1b漢".as_bytes(),
    ];
    samples.extend(keys.iter().map(|bytes| (bytes.to_vec(), other(bytes))));
    for (sent, pasted) in [
        ("", ""),
        ("one\rtwo\r\nthree\n\tfour", "one\ntwo\nthree\n\tfour"),
        ("\x13\x11\x1b[A \x1b[20 \x1b[200~", "\x13\x11\x1b[A \x1b[20 \x1b[200~"),
        ("xééé漢漢", "xééé漢漢"),
    ] {
        let bytes = format!("\x1b[200~{sent}\x1b[201~").into_bytes();
        samples.push((bytes, Key::Paste(pasted.to_owned())));
    }
    samples.push((b"\r\n".to_vec(), other(b"\r")));
    // It is no letter, and it is seen.
    samples.push((b"\xFF".to_vec(), text("\u{FFFD}")));
    samples
}

/// Letters that come in two parts are the same letters.
fn put(keys: &mut Vec<Key>, key: Key) {
    match (keys.last_mut(), key) {
        (Some(Key::Text(before)), Key::Text(more)) => before.push_str(&more),
        (_, key) => keys.push(key),
    }
}

fn read(parts: &[&[u8]]) -> Vec<Key> {
    let mut keys = Keys::default();
    let mut all = Vec::new();
    for part in parts {
        keys.add(part);
        while let Some(key) = keys.next(false) {
            put(&mut all, key);
        }
    }
    all
}

#[test]
fn the_keys_are_the_same_wherever_a_read_ends() {
    let samples = samples();
    let mut chance = Chance(1);
    for _ in 0..400 {
        let mut bytes = Vec::new();
        let mut wanted = Vec::new();
        for _ in 0..=chance.below(6) {
            let (more, key) = &samples[chance.below(samples.len())];
            bytes.extend_from_slice(more);
            put(&mut wanted, key.clone());
        }
        assert_eq!(read(&[&bytes]), wanted, "{bytes:?}");
        for cut in 1..bytes.len() {
            assert_eq!(read(&[&bytes[..cut], &bytes[cut..]]), wanted, "{bytes:?} at {cut}");
        }
        for size in 1..4 {
            let parts: Vec<_> = bytes.chunks(size).collect();
            assert_eq!(read(&parts), wanted, "{bytes:?} each {size}");
        }
    }
}

#[test]
fn only_an_escape_does_not_wait_for_the_rest() {
    let mut keys = Keys::default();
    keys.add(b"\x1b");
    assert!(keys.has_escape());
    assert_eq!(keys.next(false), None);
    assert_eq!(keys.next(true), Some(other(b"\x1b")));
    for (start, end, wanted) in [
        ("漢".as_bytes(), &b""[..], text("漢")),
        (b"\x1b[200~one", b" two\x1b[201~", Key::Paste("one two".to_owned())),
    ] {
        let (start, more) = start.split_at(start.len() - 1);
        keys.add(start);
        assert!(!keys.has_escape());
        assert_eq!(keys.next(true), None, "however late it is");
        keys.add(more);
        keys.add(end);
        assert_eq!(keys.next(false), Some(wanted));
    }
}

/// An empty folder for one test. One that failed may leave what cannot be removed.
fn folder(name: &str) -> PathBuf {
    let all = Path::new(env!("CARGO_TARGET_TMPDIR"));
    let mut folders = (0..).map(|number| all.join(format!("terminal-{name}-{number}")));
    let folder = folders.find(|folder| fs::remove_dir_all(folder).is_ok() || !folder.exists());
    let folder = folder.expect("there are many numbers");
    fs::create_dir_all(&folder).expect("the folder of the tests can be written");
    folder
}

fn mode_set(path: &Path, mode: u32) {
    fs::set_permissions(path, fs::Permissions::from_mode(mode)).expect("it is of this test");
}

fn open(path: &Path) -> App {
    App::open(path.to_str().expect("it is UTF-8")).expect("it opens")
}

/// As the example does it, with reads of `size` bytes. `false` if it left.
fn send(app: &mut App, keys: &mut Keys, bytes: &[u8], size: usize) -> bool {
    for part in bytes.chunks(size) {
        keys.add(part);
        while let Some(key) = keys.next(false) {
            if !app.press(&key) {
                return false;
            }
        }
    }
    true
}

#[test]
fn a_long_text_arrives_whole() {
    let file = folder("paste").join("a.txt");
    for letters in ["é".repeat(3000), format!("x{}", "é".repeat(3000)), "漢".repeat(2000)] {
        for (start, end) in [("", ""), ("\x1b[200~", "\x1b[201~")] {
            for size in [1, 7, 512, 1023, 1024, 65536] {
                let mut app = open(&file);
                let sent = format!("{start}{letters}{end}");
                assert!(send(&mut app, &mut Keys::default(), sent.as_bytes(), size));
                assert!(app.editor.document().text() == letters, "{size} bytes in each read");
            }
        }
    }
}

#[test]
fn leaving_asks_while_something_is_not_saved() {
    let file = folder("leaving").join("a.txt");
    fs::write(&file, "one\n").unwrap();
    let mut keys = Keys::default();
    assert!(!send(&mut open(&file), &mut keys, LEAVE, 9), "nothing changed");
    let mut app = open(&file);
    assert!(send(&mut app, &mut keys, b"new \x11", 9));
    assert!(app.said.starts_with("Not saved"), "{}", app.said);
    assert!(send(&mut app, &mut keys, b"more \x11", 9), "the yes was for what there was then");
    assert!(send(&mut app, &mut keys, SAVE, 9));
    assert_eq!(fs::read(&file).unwrap(), b"new more one\n");
    assert!(!send(&mut app, &mut keys, LEAVE, 9), "it is saved");
    assert!(!send(&mut open(&file), &mut keys, b"x\x11\x11", 9), "the second one leaves");
}

#[test]
fn a_file_that_is_not_utf_8_asks_before_it_loses_bytes() {
    let file = folder("latin").join("a.txt");
    fs::write(&file, b"caf\xE9\n").unwrap();
    let mut app = open(&file);
    let mut keys = Keys::default();
    assert!(send(&mut app, &mut keys, b"x\x13", 9));
    assert!(app.said.starts_with("Not UTF-8"), "{}", app.said);
    assert_eq!(fs::read(&file).unwrap(), b"caf\xE9\n");
    assert!(send(&mut app, &mut keys, SAVE, 9));
    assert_eq!(app.said, "Saved");
    assert_eq!(fs::read(&file).unwrap(), "xcaf\u{FFFD}\n".as_bytes());
    assert!(send(&mut app, &mut keys, b"y\x13", 9));
    assert_eq!(app.said, "Saved", "now it is UTF-8");
}

#[test]
fn an_error_is_said_and_the_editor_stays_open() {
    let folder = folder("error");
    let file = folder.join("none").join("a.txt");
    let mut app = open(&file);
    let mut keys = Keys::default();
    assert!(send(&mut app, &mut keys, b"new\x13", 9));
    assert!(app.said.starts_with("Cannot save: "), "{}", app.said);
    assert!(app.screen(40, 3).contains("Cannot save: "));
    assert!(app.is_unsaved());
    fs::create_dir(folder.join("none")).unwrap();
    assert!(send(&mut app, &mut keys, SAVE, 9));
    assert_eq!((app.said.as_str(), app.is_unsaved()), ("Saved", false));
    assert_eq!(fs::read(&file).unwrap(), b"new");
}

/// Each way in which a file may be there. The path that the editor opens is `a.txt`, and the answer is
/// the file that has the text.
type Kind = (&'static str, fn(&Path, &[u8]) -> PathBuf);

const KINDS: &[Kind] = &[
    ("plain", |folder, old| file_make(folder.join("a.txt"), old, 0o644)),
    ("private", |folder, old| file_make(folder.join("a.txt"), old, 0o600)),
    ("program", |folder, old| file_make(folder.join("a.txt"), old, 0o775)),
    ("nobody writes it", |folder, old| file_make(folder.join("a.txt"), old, 0o444)),
    ("a link", |folder, old| {
        symlink("other.txt", folder.join("a.txt")).unwrap();
        file_make(folder.join("other.txt"), old, 0o640)
    }),
    ("a link to a link", |folder, old| {
        symlink("link", folder.join("a.txt")).unwrap();
        symlink(folder.join("other.txt"), folder.join("link")).unwrap();
        file_make(folder.join("other.txt"), old, 0o640)
    }),
    ("two names", |folder, old| {
        let file = file_make(folder.join("other.txt"), old, 0o640);
        fs::hard_link(&file, folder.join("a.txt")).unwrap();
        file
    }),
    ("a folder that takes no files", |folder, old| {
        let file = file_make(folder.join("a.txt"), old, 0o644);
        mode_set(folder, 0o555);
        file
    }),
    ("nobody writes the folder nor the file", |folder, old| {
        let file = file_make(folder.join("a.txt"), old, 0o444);
        mode_set(folder, 0o555);
        file
    }),
    #[cfg(target_os = "macos")]
    ("a list that lets nobody take it away", |folder, old| {
        let file = file_make(folder.join("a.txt"), old, 0o644);
        list_change(&file, &["+a", "everyone deny delete"]);
        file
    }),
];

#[cfg(target_os = "macos")]
fn list_change(file: &Path, how: &[&str]) {
    assert!(Command::new("chmod").args(how).arg(file).status().unwrap().success());
}

fn file_make(file: PathBuf, text: &[u8], mode: u32) -> PathBuf {
    fs::write(&file, text).unwrap();
    mode_set(&file, mode);
    file
}

/// The names of a folder, and where each link goes.
fn names(folder: &Path) -> Vec<(PathBuf, Option<PathBuf>)> {
    let names = fs::read_dir(folder).unwrap().map(|entry| entry.unwrap().path());
    let mut names: Vec<_> = names.map(|path| (path.clone(), fs::read_link(path).ok())).collect();
    names.sort();
    names
}

/// Opens the file, writes another text in the place of its own, and saves. What is said if it cannot.
fn save(file: &Path, text: &[u8]) -> Result<(), String> {
    let mut app = open(file);
    app.editor.run(blinky::Do::SelectAll).unwrap();
    app.editor.run(blinky::Do::DeleteLeft).unwrap();
    app.editor.paste(std::str::from_utf8(text).unwrap()).unwrap();
    assert!(app.press(&other(SAVE)), "it stays open");
    assert_eq!(app.editor.document().text().as_bytes(), text, "{}", app.said);
    if app.said == "Saved" {
        Ok(())
    } else {
        Err(app.said)
    }
}

/// Saves in another process, where no file may have more than some 8 or 16 kB, as the shells do not
/// agree: as a disk without room. Whether it was saved.
fn save_limited(file: &Path, text: &Path) -> bool {
    let limited = "trap '' XFSZ; ulimit -f 16; exec \"$0\" --exact --ignored limited";
    let test = std::env::current_exe().unwrap();
    let mut shell = Command::new("sh");
    shell.args(["-c", limited]).arg(test).env("FILE", file).env("TEXT", text);
    let done = shell.output().expect("there is a shell");
    let said = String::from_utf8_lossy(&done.stdout);
    assert!(said.contains("1 passed") || said.contains("Cannot save"), "{said}");
    done.status.success()
}

#[test]
#[ignore = "save_limited runs it"]
fn limited() {
    let (file, text) = (std::env::var("FILE").unwrap(), std::env::var("TEXT").unwrap());
    save(Path::new(&file), &fs::read(text).unwrap()).unwrap();
}

/// Whatever goes wrong, the file has all of the new text or all of the old one, and the rest is as it was.
#[test]
fn a_save_is_whole_or_it_is_not() {
    let all = folder("save");
    let texts = [Vec::new(), b"short\n".to_vec(), b"a line of the file\n".repeat(2000)];
    let mut failed = 0;
    for (number, (name, make)) in KINDS.iter().enumerate() {
        for (from, old) in texts.iter().enumerate() {
            for (to, new) in texts.iter().enumerate() {
                for is_limited in [false, true] {
                    let case = format!("{name}, {} to {}, {is_limited}", old.len(), new.len());
                    let folder = all.join(format!("{number}-{from}-{to}-{is_limited}"));
                    fs::create_dir(&folder).unwrap();
                    let file = make(&folder, old);
                    let (before, there) = (fs::metadata(&file).unwrap(), names(&folder));
                    let path = folder.join("a.txt");
                    let is_saved = if is_limited {
                        let text = all.join("text");
                        fs::write(&text, new).unwrap();
                        save_limited(&path, &text)
                    } else {
                        save(&path, new).is_ok()
                    };
                    let has = fs::read(&file).unwrap();
                    assert!(
                        has == if is_saved { &new[..] } else { &old[..] },
                        "{case}: {is_saved}"
                    );
                    failed += usize::from(!is_saved);
                    let after = fs::metadata(&file).unwrap();
                    let same = |one: &fs::Metadata| (one.mode(), one.uid(), one.gid(), one.nlink());
                    assert_eq!(same(&after), same(&before), "{case}");
                    assert_eq!(names(&folder), there, "{case}: nothing is left beside it");
                    // Another file took its place, unless none can: so a power cut leaves one of the two.
                    let is_over = ["two names", "a folder that takes no files"].contains(name)
                        || name.starts_with("a list");
                    let is_other = after.ino() != before.ino();
                    assert!(!is_saved || is_other || is_over, "{case}: it was written over");
                    // Only the limit, and what nobody writes, which for root is as any other one.
                    let is_closed = name.starts_with("nobody");
                    assert!(is_saved || is_closed || is_limited, "{case}");
                    mode_set(&folder, 0o755);
                    #[cfg(target_os = "macos")]
                    list_change(&file, &["-N"]);
                }
            }
        }
    }
    assert!(failed >= 9, "the limit does nothing: {failed}");
}

#[test]
fn a_new_file_is_made_where_its_name_says() {
    let folder = folder("new");
    let path = |name: &str| folder.join(name);
    save(&path("a.txt"), b"one").unwrap();
    assert_eq!(fs::read(path("a.txt")).unwrap(), b"one");
    symlink("there.txt", path("link")).unwrap();
    save(&path("link"), b"two").unwrap();
    assert_eq!(fs::read(path("there.txt")).unwrap(), b"two");
    assert!(fs::read_link(path("link")).is_ok(), "the link stays");
    save(&path("none/a.txt"), b"three").unwrap_err();
    // Without room for all of it there is no file, and the link stays.
    symlink("later.txt", path("empty link")).unwrap();
    fs::write(path("long"), b"a line of the file\n".repeat(2000)).unwrap();
    let there = names(&folder);
    for name in ["b.txt", "empty link"] {
        assert!(!save_limited(&path(name), &path("long")));
        assert_eq!(names(&folder), there, "{name}");
    }
}

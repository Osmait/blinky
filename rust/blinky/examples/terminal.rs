//! A small editor for a terminal of Linux or macOS, without any other crate:
//!
//! ```sh
//! cargo run --release --example terminal --features all-languages -- src/main.rs
//! ```
//!
//! Arrows, with Shift to select, the wheel and the button of the mouse, Tab, Ctrl+Z, Ctrl+Y, Ctrl+D for the next
//! match, Ctrl+A, Ctrl+S to save and Ctrl+Q to leave. With `--print` it writes the first screen and ends.
//!
//! What may lose a text is tried by `tests/terminal.rs`: how it saves, how it reads the keys, and how it leaves.
use blinky::{Command, Do, Document, Editor, Frame, Language, Look, Piece, View, Words, Wrap};
use std::error::Error;
use std::fs::{self, File, Metadata};
use std::io::{self, IsTerminal, Read, Seek, Write};
use std::os::unix::fs::{MetadataExt, OpenOptionsExt};
use std::path::Path;
use std::process::{self, Stdio};
use std::sync::mpsc::{self, RecvTimeoutError};
use std::thread;
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};

/// The colour of each kind of piece: the longest start that is here.
const THEME: &[(&str, &str)] = &[
    ("comment", "\x1b[90m"),
    ("keyword", "\x1b[35m"),
    ("number", "\x1b[33m"),
    ("string", "\x1b[32m"),
    ("type", "\x1b[36m"),
    ("tag", "\x1b[34m"),
    ("attribute", "\x1b[33m"),
];
const BRACKETS: [&str; 3] = ["\x1b[33m", "\x1b[35m", "\x1b[36m"];
const NUMBERS_WIDTH: u32 = 5;

fn colour_of(piece: &Piece<'_>) -> &'static str {
    if let Some(level) = piece.bracket_level() {
        return BRACKETS[level as usize % BRACKETS.len()];
    }
    let colour = THEME.iter().find(|(name, _)| piece.colour.starts_with(name));
    colour.map_or("", |(_, colour)| colour)
}

/// A frame as text with escapes. Each row is letters, whose places in the terminal the core knows.
fn draw(frame: &Frame<'_>, rows: u32) -> blinky::Result<String> {
    let mut screen = String::from("\x1b[?25l\x1b[H");
    for row in frame.rows() {
        if row.is_first_of_line() {
            screen += &format!("\x1b[90m{:>4}\x1b[m ", row.line() + 1);
        } else {
            screen += "     ";
        }
        let selected: Vec<_> = row.selections().map(|(range, _)| range).collect();
        let letters = row.letters()?;
        let mut letters = letters.iter().peekable();
        let mut before = (false, "");
        for piece in row.pieces() {
            let colour = colour_of(&piece);
            let end = piece.start + piece.text.len();
            while let Some(letter) = letters.next_if(|letter| letter.range.start < end) {
                let is_selected = selected.iter().any(|range| range.contains(&letter.range.start));
                let text = &row.text()[letter.range.clone()];
                if (is_selected, colour) != before {
                    before = (is_selected, colour);
                    screen += if is_selected { "\x1b[m\x1b[7m" } else { "\x1b[m" };
                    screen += colour;
                }
                if text.starts_with(char::is_control) {
                    // A tab is as wide as the core says.
                    screen.extend((letter.left..letter.right).map(|_| ' '));
                } else {
                    screen += text;
                }
            }
        }
        screen += "\x1b[m\x1b[K\r\n";
    }
    for _ in frame.rows().len()..rows as usize {
        screen += "\x1b[K\r\n";
    }
    Ok(screen)
}

fn cursor_show(frame: &Frame<'_>) -> blinky::Result<String> {
    match frame.cursors().find(|cursor| cursor.is_main) {
        Some(cursor) => {
            let column = cursor.row.left_of(cursor.byte)? + 1 + u64::from(NUMBERS_WIDTH);
            Ok(format!("\x1b[{};{column}H\x1b[?25h", cursor.row.y() + 1))
        }
        None => Ok(String::new()),
    }
}

/// `stty` changes the terminal, so that nothing of libc is needed here.
fn stty(arguments: &[&str]) -> io::Result<String> {
    let answer = process::Command::new("stty").args(arguments).stdin(Stdio::inherit()).output()?;
    Ok(String::from_utf8_lossy(&answer.stdout).trim().to_owned())
}

/// Columns and rows, without the one of the bottom, where the file is said.
fn size() -> (u32, u32) {
    let said = stty(&["size"]).unwrap_or_default();
    let mut numbers = said.split(' ').filter_map(|number| number.parse().ok());
    let (rows, columns) = (numbers.next().unwrap_or(24), numbers.next().unwrap_or(80));
    (u32::max(columns, NUMBERS_WIDTH + 2) - NUMBERS_WIDTH, u32::max(rows, 2) - 1)
}

// The file ---------------------------------------------------------------------------------------

/// Writes the text in the file. If it cannot, it says why, and the file has what it had.
pub fn save(path: &str, text: &[u8]) -> io::Result<()> {
    // Where the links end: they stay.
    let real = match fs::canonicalize(path) {
        Err(error) if error.kind() == io::ErrorKind::NotFound => {
            let made = File::create(path)?;
            let real = fs::canonicalize(path)?;
            return fill(&made, text).inspect_err(|_| drop(fs::remove_file(real)));
        }
        real => real?,
    };
    // Who may not write a file could still put another one in its place, so this asks before.
    let file = File::options().read(true).write(true).open(&real)?;
    if replace(&real, &file.metadata()?, text)? {
        return Ok(());
    }
    write_over(&file, text)
}

/// Puts a new file in the place of the old one, when all the text is on the disk: if the power goes,
/// the name is of the old text or of all the new one. `false` if no other file can be the same for
/// everybody who uses it.
fn replace(path: &Path, old: &Metadata, text: &[u8]) -> io::Result<bool> {
    // Its other names would keep the text of before.
    if old.nlink() > 1 || !old.is_file() {
        return Ok(false);
    }
    let now = SystemTime::now().duration_since(UNIX_EPOCH).unwrap_or_default().as_nanos();
    let beside = path.with_file_name(format!(".blinky-{}-{now}", process::id()));
    // Nobody else reads it until it has the permissions of the old one.
    let made = match File::options().write(true).create_new(true).mode(0o600).open(&beside) {
        // The folder takes no new files, and the file may be written.
        Err(error) if error.kind() == io::ErrorKind::PermissionDenied => return Ok(false),
        made => made?,
    };
    let done = dress(path, &beside, old).and_then(|is_same| {
        if !is_same {
            return Ok(false);
        }
        fill(&made, text)?;
        // Something may be mounted there, as one file that is given to a container.
        Ok(fs::rename(&beside, path).is_ok())
    });
    if !matches!(done, Ok(true)) && fs::remove_file(&beside).is_err() {
        // On macOS the list of the old one may say that nobody takes the file away.
        let _ = process::Command::new("chmod").arg("-N").arg(&beside).output();
        let _ = fs::remove_file(&beside);
    }
    done
}

/// Gives a file the owner, the permissions and the lists of who may that another one has. `cp` knows
/// the ones of each system. `false` if it cannot have the same.
fn dress(from: &Path, to: &Path, old: &Metadata) -> io::Result<bool> {
    let Ok(copied) = process::Command::new("cp").arg("-a").args([from, to]).output() else {
        return Ok(false);
    };
    if !copied.status.success() {
        let why = String::from_utf8_lossy(&copied.stderr).trim().to_owned();
        return Err(io::Error::other(if why.is_empty() { copied.status.to_string() } else { why }));
    }
    let new = fs::metadata(to)?;
    Ok((new.uid(), new.gid(), new.mode()) == (old.uid(), old.gid(), old.mode()))
}

/// Writes over the file itself, which stays the one that it is. If there is no room, what it had goes
/// back. If the power goes in the middle a part is lost, so it is only for the ones that no other file
/// can replace.
fn write_over(mut file: &File, text: &[u8]) -> io::Result<()> {
    let mut old = Vec::new();
    file.read_to_end(&mut old)?;
    fill(file, text).inspect_err(|_| drop(fill(file, &old)))
}

/// Leaves the text in a file, and nothing else, and waits until the disk has it.
fn fill(mut file: &File, text: &[u8]) -> io::Result<()> {
    file.rewind()?;
    file.write_all(text)?;
    file.set_len(text.len() as u64)?;
    match file.sync_all() {
        // A disk of the network may not know how to say it.
        Err(error) if error.kind() == io::ErrorKind::Unsupported => Ok(()),
        done => done,
    }
}

// The keys ---------------------------------------------------------------------------------------

const PASTE_START: &[u8] = b"\x1b[200~";
const PASTE_END: &[u8] = b"\x1b[201~";

/// What a person does.
#[derive(Clone, Debug, PartialEq)]
pub enum Key {
    /// Letters, one after another.
    Text(String),
    /// What the terminal pastes.
    Paste(String),
    /// A key that writes no letter, or the mouse, as the terminal says it.
    Other(Vec<u8>),
}

/// What the terminal sends, cut in keys. A read may bring several, and only a part of the last one.
#[derive(Default)]
pub struct Keys {
    bytes: Vec<u8>,
    /// The end of a paste is not before here.
    looked: usize,
    is_after_return: bool,
}

impl Keys {
    pub fn add(&mut self, bytes: &[u8]) {
        self.bytes.extend_from_slice(bytes);
    }

    /// There is an Escape, which is a key if nothing comes after it. The rest of a letter or of a paste
    /// comes, however late it is.
    pub fn has_escape(&self) -> bool {
        self.bytes.first() == Some(&0x1B) && !self.bytes.starts_with(PASTE_START)
    }

    /// The next one, or `None` until the rest of it comes. With `is_late` an Escape does not wait.
    pub fn next(&mut self, is_late: bool) -> Option<Key> {
        if self.is_after_return && self.bytes.first() == Some(&b'\n') {
            self.bytes.remove(0); // The other half of a line break.
        }
        let bytes = &self.bytes[..];
        let first = *bytes.first()?;
        let (key, size) = if bytes.starts_with(PASTE_START) {
            let from = usize::max(self.looked, PASTE_START.len());
            let end = bytes[from..].windows(PASTE_END.len()).position(|part| part == PASTE_END);
            let Some(end) = end.map(|end| from + end) else {
                self.looked = bytes.len().saturating_sub(PASTE_END.len() - 1);
                return None;
            };
            let text = String::from_utf8_lossy(&bytes[PASTE_START.len()..end]);
            (Key::Paste(text.replace("\r\n", "\n").replace('\r', "\n")), end + PASTE_END.len())
        } else if first == 0x1B {
            let size = sequence_size(bytes).or(is_late.then_some(bytes.len()))?;
            (Key::Other(bytes[..size].to_vec()), size)
        } else if first.is_ascii_control() {
            (Key::Other(vec![first]), 1)
        } else {
            let end = bytes.iter().position(u8::is_ascii_control).unwrap_or(bytes.len());
            match std::str::from_utf8(&bytes[..end]) {
                Ok(text) => (Key::Text(text.to_owned()), end),
                Err(error) if error.valid_up_to() > 0 => {
                    let end = error.valid_up_to();
                    (Key::Text(String::from_utf8_lossy(&bytes[..end]).into_owned()), end)
                }
                // A letter that is cut: the rest of it comes in the next read.
                Err(error) if error.error_len().is_none() && end == bytes.len() => return None,
                Err(error) => (Key::Text("\u{FFFD}".to_owned()), error.error_len().unwrap_or(end)),
            }
        };
        self.is_after_return = first == b'\r';
        self.looked = 0;
        self.bytes.drain(..size);
        Some(key)
    }
}

/// How long the key is that starts with an Escape, or `None` if the rest of it did not come yet.
fn sequence_size(bytes: &[u8]) -> Option<usize> {
    let whole = |size: usize| (bytes.len() >= size).then_some(size);
    match bytes.get(1)? {
        b'[' if *bytes.get(2)? == b'[' => whole(4), // F1 to F5 of the console of Linux.
        b'[' => {
            let end = bytes[2..].iter().position(|byte| (0x40..=0x7E).contains(byte))?;
            Some(2 + end + 1)
        }
        b'O' => whole(3),
        0x00..=0x1F => Some(1), // Escape, and then another key.
        // Alt and a letter.
        0x20..=0x7F => Some(2),
        0x80..=0xDF => whole(3),
        0xE0..=0xEF => whole(4),
        0xF0..=0xFF => whole(5),
    }
}

/// What a key does. `None` is a key that this example does not know.
fn command_of(keys: &[u8]) -> Option<Command<'static>> {
    let (last, inside) = keys.split_last()?;
    if inside == [0x1B] {
        return None; // Alt and a letter.
    }
    let has_shift = inside.ends_with(b";2");
    let has_control = inside.ends_with(b";5");
    let kind = match (inside.first(), last) {
        (Some(0x1B), b'A') => Do::Up,
        (Some(0x1B), b'B') => Do::Down,
        (Some(0x1B), b'C') if has_control => Do::WordRight,
        (Some(0x1B), b'D') if has_control => Do::WordLeft,
        (Some(0x1B), b'C') => Do::Right,
        (Some(0x1B), b'D') => Do::Left,
        (Some(0x1B), b'H') => Do::Home,
        (Some(0x1B), b'F') => Do::End,
        (Some(0x1B), b'Z') => Do::Outdent,
        (Some(0x1B), b'~') => match inside.get(2)? {
            b'3' => Do::DeleteRight,
            b'5' => return Some(Command::new(Do::Up).by_pages()),
            b'6' => return Some(Command::new(Do::Down).by_pages()),
            _ => return None,
        },
        (None, 0x1B) => Do::OneCursor,
        (None, 0x7F | 0x08) => Do::DeleteLeft,
        (None, b'\t') => Do::Tab,
        (None, 0x01) => Do::SelectAll,
        (None, 0x04) => Do::AddNextMatch,
        (None, 0x19) => Do::Redo,
        (None, 0x1A) => Do::Undo,
        _ => return None,
    };
    let command = Command::new(kind);
    let command = if kind == Do::WordRight { command.words(Words::End) } else { command };
    Some(if has_shift { command.selecting() } else { command })
}

/// The mouse with the button down, as the terminal said it last: it says nothing while it is still.
struct Drag {
    column: i32,
    row: i32,
    /// It started in the first row, and did not leave it yet.
    is_top: bool,
    /// A key ends it until the mouse moves again. If the terminal did not say that the button went up,
    /// the text would go on.
    is_stopped: bool,
}

impl Drag {
    /// Rows that the text goes down each time, as the mouse is out of it. A terminal says nothing over
    /// its first row, so that one counts as out, as in Vim, but not for who selects a word there. Under
    /// the text there is the line of the file.
    fn down(&self, rows: u32) -> i64 {
        match self.row {
            _ if self.is_stopped => 0,
            row if row > rows as i32 => 1,
            ..=1 if !self.is_top => -1,
            _ => 0,
        }
    }
}

/// The editor with its file: everything but the terminal.
pub struct App {
    pub editor: Editor,
    pub view: View,
    /// Of the text on the screen.
    rows: u32,
    drag: Option<Drag>,
    path: String,
    /// The text that the file has.
    saved: u32,
    /// The file is not UTF-8, and saving it loses some of its bytes.
    is_lossy: bool,
    /// The key that asked if the person is sure. The same one again is a yes.
    asked: Option<u8>,
    /// What the last line of the screen says.
    pub said: String,
}

impl App {
    pub fn open(path: &str) -> Result<App, Box<dyn Error>> {
        let file = match fs::read(path) {
            Err(error) if error.kind() == io::ErrorKind::NotFound => Vec::new(),
            file => file?,
        };
        let language = Language::of_file(path, &String::from_utf8_lossy(&file)).unwrap_or_default();
        let document = Document::open(&file, language)?;
        let editor = Editor::new(&document)?;
        Ok(App {
            view: View::new(&editor, Look::cells(75, 23).wrap(Wrap::Width))?,
            editor,
            rows: 23,
            drag: None,
            path: path.to_owned(),
            saved: document.content(),
            is_lossy: document.replaced_invalid(),
            asked: None,
            said: String::from("Ctrl+S saves, Ctrl+Q leaves"),
        })
    }

    pub fn is_unsaved(&self) -> bool {
        self.editor.document().content() != self.saved
    }

    /// Does what a key says. `false` is to leave. No error ends the editor, which has the only copy of
    /// what was written: it is said.
    pub fn press(&mut self, key: &Key) -> bool {
        let asked = self.asked.take();
        self.said.clear();
        if let Some(drag) = &mut self.drag {
            drag.is_stopped = true;
        }
        let done = match key {
            Key::Text(text) => self.editor.type_text(text),
            Key::Paste(text) => self.editor.paste(text),
            Key::Other(keys) => match keys[..] {
                [0x11] if !self.is_unsaved() || asked == Some(0x11) => return false,
                [0x11] => {
                    self.ask(0x11, "Not saved: Ctrl+Q again leaves");
                    return true;
                }
                [0x13] => {
                    self.save(asked == Some(0x13));
                    return true;
                }
                [b'\r' | b'\n'] => self.editor.type_text("\n"),
                _ => match command_of(keys) {
                    Some(command) => self.editor.run(command),
                    None => self.mouse(keys),
                },
            },
        };
        if let Err(error) = done {
            self.said = error.to_string();
        }
        true
    }

    /// `ESC [ < button ; column ; row M`, which a terminal sends for its mouse. With an `m` at the end the
    /// button went up.
    fn mouse(&mut self, keys: &[u8]) -> blinky::Result<bool> {
        let Some((end, said)) = keys.strip_prefix(b"\x1b[<").and_then(<[u8]>::split_last) else {
            return Ok(false);
        };
        let said = String::from_utf8_lossy(said);
        let numbers: Vec<i32> = said.split(';').filter_map(|number| number.parse().ok()).collect();
        let [button, column, row] = numbers[..] else { return Ok(false) };
        match button {
            // It goes up wherever it is, and one that goes down in the line of the file selects nothing.
            0 if *end == b'm' || row > self.rows as i32 => self.drag = None,
            0 => {
                let hit = self.view.hit(column - 1 - NUMBERS_WIDTH as i32, row - 1)?;
                self.editor.run(Command::new(Do::MoveTo).at(&hit))?;
                self.drag = Some(Drag { column, row, is_top: row == 1, is_stopped: false });
            }
            32 => {
                let Some(before) = &self.drag else { return Ok(false) };
                let is_top = before.is_top && row <= 1;
                self.drag = Some(Drag { column, row, is_top, is_stopped: false });
                self.drag_select()?;
            }
            64 => self.view.scroll_by(-3)?,
            65 => self.view.scroll_by(3)?,
            _ => {}
        }
        Ok(true)
    }

    /// Selects up to the mouse, or to the nearest row that is seen.
    fn drag_select(&mut self) -> blinky::Result<bool> {
        let Some(drag) = &self.drag else { return Ok(false) };
        let row = drag.row.clamp(1, self.rows as i32);
        let hit = self.view.hit(drag.column - 1 - NUMBERS_WIDTH as i32, row - 1)?;
        self.editor.run(Command::new(Do::LastMoveTo).at(&hit).selecting())
    }

    /// How often the text goes on with a mouse that is out of it, or `None` if it does not. In Monaco it is
    /// 30 rows each second, or a whole screen of them.
    pub fn drag_each(&self) -> Option<Duration> {
        let drag = self.drag.as_ref()?;
        (drag.down(self.rows) != 0).then(|| Duration::from_secs(1) / u32::max(self.rows, 30))
    }

    /// The next row of it, also while the mouse is still. Whether there was one.
    pub fn drag_on(&mut self) -> blinky::Result<bool> {
        let Some(drag) = &self.drag else { return Ok(false) };
        let down = drag.down(self.rows);
        let before = self.view.extent()?.scroll_top;
        self.view.scroll_by(down)?;
        if self.view.extent()?.scroll_top == before {
            return Ok(false);
        }
        self.drag_select()?;
        Ok(true)
    }

    fn ask(&mut self, key: u8, what: &str) {
        self.asked = Some(key);
        self.said = what.to_owned();
    }

    fn save(&mut self, is_sure: bool) {
        if self.is_lossy && !is_sure {
            self.ask(0x13, "Not UTF-8, and some bytes would be lost: Ctrl+S again saves");
            return;
        }
        let text = self.editor.document().to_bytes().map_err(io::Error::other);
        self.said = match text.and_then(|text| save(&self.path, &text)) {
            Ok(()) => {
                self.saved = self.editor.document().content();
                self.is_lossy = false;
                String::from("Saved")
            }
            Err(error) => format!("Cannot save: {error}"),
        };
    }

    /// The whole screen, whose last line is the one of the file.
    pub fn screen(&mut self, columns: u32, rows: u32) -> String {
        let (text, cursor) = self
            .paint(columns, rows)
            .unwrap_or_else(|error| (format!("\x1b[H\x1b[J{error}\r\n"), String::new()));
        let state = if self.is_unsaved() { " *" } else { "" };
        // What is said goes first, and the rest of a long line is cut.
        let gap = if self.said.is_empty() { "" } else { "  " };
        let (said, path) = (&self.said, &self.path);
        format!("{text}\x1b[?7l{said}{gap}\x1b[7m {path}{state} \x1b[m\x1b[K\x1b[?7h{cursor}")
    }

    fn paint(&mut self, columns: u32, rows: u32) -> blinky::Result<(String, String)> {
        self.rows = rows;
        self.view.set_look(self.view.look().size(columns, rows))?;
        let frame = self.view.frame()?;
        Ok((draw(&frame, rows)?, cursor_show(&frame)?))
    }
}

/// The keys come from another thread, as only so may one wait for a while, and no more.
fn keys_read() -> mpsc::Receiver<Vec<u8>> {
    let (sender, receiver) = mpsc::channel();
    thread::spawn(move || {
        let mut bytes = [0; 1024];
        loop {
            match io::stdin().read(&mut bytes) {
                Err(error) if error.kind() == io::ErrorKind::Interrupted => {}
                Ok(count) if count > 0 && sender.send(bytes[..count].to_vec()).is_ok() => {}
                _ => return, // There is no terminal any more.
            }
        }
    });
    receiver
}

fn edit(app: &mut App) -> io::Result<()> {
    let receiver = keys_read();
    let mut keys = Keys::default();
    let mut is_new = true;
    let mut moved = Instant::now(); // The text, with a drag that is out of it.
    loop {
        if is_new {
            let (columns, rows) = size();
            print!("{}", app.screen(columns, rows));
            io::stdout().flush()?;
        }
        let wait = match app.drag_each() {
            _ if keys.has_escape() => Duration::from_millis(50),
            Some(each) => each.saturating_sub(moved.elapsed()),
            None => Duration::from_secs(3600),
        };
        let bytes = match receiver.recv_timeout(wait) {
            Ok(bytes) => bytes,
            Err(RecvTimeoutError::Timeout) => Vec::new(),
            Err(RecvTimeoutError::Disconnected) => return Ok(()),
        };
        is_new = false;
        keys.add(&bytes);
        while let Some(key) = keys.next(bytes.is_empty()) {
            is_new = true;
            if !app.press(&key) {
                return Ok(());
            }
        }
        if app.drag_each().is_some_and(|each| moved.elapsed() >= each) {
            moved = Instant::now();
            is_new |= app.drag_on().unwrap_or_else(|error| {
                app.said = error.to_string();
                true
            });
        }
    }
}

fn main() -> Result<(), Box<dyn Error>> {
    let mut paths: Vec<_> = std::env::args().skip(1).collect();
    let is_printed = paths.iter().any(|path| path == "--print");
    paths.retain(|path| path != "--print");
    let Some(path) = paths.first() else { return Err("which file?".into()) };
    let mut app = App::open(path)?;
    if is_printed || !io::stdin().is_terminal() {
        while !app.editor.rest() {}
        print!("{}", draw(&app.view.frame()?, 0)?.replace("\r\n", "\n"));
        return Ok(());
    }
    let before = stty(&["-g"])?;
    stty(&["raw", "-echo"])?;
    print!("\x1b[?1049h\x1b[?1002h\x1b[?1006h\x1b[?2004h");
    let result = edit(&mut app);
    // The terminal goes back also after an error, which is said later.
    print!("\x1b[?2004l\x1b[?1006l\x1b[?1002l\x1b[?25h\x1b[?1049l");
    io::stdout().flush()?;
    stty(&[&before])?;
    Ok(result?)
}

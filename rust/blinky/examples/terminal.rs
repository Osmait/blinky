//! A small editor for a terminal, without any other crate:
//!
//! ```sh
//! cargo run --release --example terminal --features all-languages -- src/main.rs
//! ```
//!
//! Arrows, with Shift to select, the wheel and the button of the mouse, Tab, Ctrl+Z, Ctrl+Y, Ctrl+D for the next
//! match, Ctrl+A, Ctrl+S to save and Ctrl+Q to leave. With `--print` it writes the first screen and ends.
use blinky::{Command, Do, Document, Editor, Frame, Language, Look, Piece, View, Words, Wrap};
use std::error::Error;
use std::io::{self, IsTerminal, Read, Write};
use std::process::{self, Stdio};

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

/// What a key does. `None` is a key that this example does not know.
fn command_of(keys: &[u8]) -> Option<Command<'static>> {
    let (last, inside) = keys.split_last()?;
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

/// `ESC [ < button ; column ; row M`, which a terminal sends for its mouse.
fn mouse(keys: &[u8], editor: &mut Editor, view: &mut View) -> blinky::Result<bool> {
    let Some(said) = keys.strip_prefix(b"\x1b[<").and_then(|said| said.strip_suffix(b"M")) else {
        return Ok(false);
    };
    let said = String::from_utf8_lossy(said);
    let numbers: Vec<i32> = said.split(';').filter_map(|number| number.parse().ok()).collect();
    if let [button, column, row] = numbers[..] {
        match button {
            64 => view.scroll_by(-3)?,
            65 => view.scroll_by(3)?,
            0 | 32 => {
                let hit = view.hit(column - 1 - NUMBERS_WIDTH as i32, row - 1)?;
                let command = Command::new(Do::MoveTo).at(&hit);
                editor.run(if button == 32 { command.selecting() } else { command })?;
            }
            _ => {}
        }
    }
    Ok(true)
}

fn edit(path: &str, editor: &mut Editor, view: &mut View) -> Result<(), Box<dyn Error>> {
    let mut saved = editor.document().content();
    let mut keys = [0; 1024];
    let mut said = String::from("Ctrl+S saves, Ctrl+Q leaves");
    loop {
        let (columns, rows) = size();
        view.set_look(view.look().size(columns, rows))?;
        let frame = view.frame()?;
        let state = if editor.document().content() == saved { "" } else { " *" };
        let screen = draw(&frame, rows)? + &format!("\x1b[7m {path}{state} \x1b[m {said}\x1b[K");
        print!("{screen}{}", cursor_show(&frame)?);
        io::stdout().flush()?;

        let count = io::stdin().read(&mut keys)?;
        said.clear();
        let keys = &keys[..count];
        match keys {
            [] | [0x11] => return Ok(()),
            [0x13] => {
                std::fs::write(path, editor.document().to_bytes()?)?;
                saved = editor.document().content();
                said = String::from("Saved");
            }
            _ if mouse(keys, editor, view)? => {}
            _ => {
                let done = match (command_of(keys), std::str::from_utf8(keys)) {
                    (Some(command), _) => editor.run(command),
                    // What is typed, or what the terminal pastes.
                    (None, Ok(text)) if !text.starts_with('\x1b') => {
                        editor.type_text(&text.replace("\r\n", "\n").replace('\r', "\n"))
                    }
                    _ => Ok(false),
                };
                if let Err(error) = done {
                    said = error.to_string();
                }
            }
        }
    }
}

fn main() -> Result<(), Box<dyn Error>> {
    let mut paths: Vec<_> = std::env::args().skip(1).collect();
    let is_printed = paths.iter().any(|path| path == "--print");
    paths.retain(|path| path != "--print");
    let Some(path) = paths.first() else { return Err("which file?".into()) };
    let file = match std::fs::read(path) {
        Err(error) if error.kind() == io::ErrorKind::NotFound => Vec::new(),
        file => file?,
    };
    let language = Language::of_file(path, &String::from_utf8_lossy(&file)).unwrap_or_default();
    let document = Document::open(&file, language)?;
    let mut editor = Editor::new(&document)?;
    let mut view = View::new(&editor, Look::cells(75, 23).wrap(Wrap::Width))?;
    if is_printed || !io::stdin().is_terminal() {
        while !editor.rest() {}
        print!("{}", draw(&view.frame()?, 0)?.replace("\r\n", "\n"));
        return Ok(());
    }
    let before = stty(&["-g"])?;
    stty(&["raw", "-echo"])?;
    print!("\x1b[?1049h\x1b[?1002h\x1b[?1006h");
    let result = edit(path, &mut editor, &mut view);
    // The terminal goes back also after an error, which is said later.
    print!("\x1b[?1006l\x1b[?1002l\x1b[?25h\x1b[?1049l");
    io::stdout().flush()?;
    stty(&[&before])?;
    result
}

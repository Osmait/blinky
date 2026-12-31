//! What goes wrong is an error, whatever the order is, and never the end of the program.
use blinky::{
    Command, Do, Document, Edit, Editor, Error, Language, Limits, Look, Mark, Search, Selection,
    Settings, View, Wrap,
};
use std::cell::RefCell;
use std::rc::Rc;

#[test]
fn a_document_that_is_used_does_not_close() {
    let document = Document::new("text").unwrap();
    let editor = Editor::new(&document).unwrap();
    let document = document.close().expect_err("it has an editor").0;
    drop(editor);
    let snapshot = document.snapshot().unwrap();
    let document = document.close().expect_err("it has a snapshot").0;
    drop(snapshot);
    document.close().expect("nobody uses it");
}

#[test]
fn everything_can_be_dropped_in_any_order() {
    for order in 0..24 {
        let document = Document::new("one\ntwo").unwrap();
        let editor = Editor::new(&document).unwrap();
        let view = View::new(&editor, Look::cells(9, 9)).unwrap();
        let snapshot = document.snapshot().unwrap();
        let mut things: Vec<Box<dyn std::any::Any>> =
            vec![Box::new(document), Box::new(editor), Box::new(view), Box::new(snapshot)];
        let mut left = order;
        for count in (1..=4).rev() {
            drop(things.remove(left % count));
            left /= count;
        }
    }
}

#[test]
fn a_snapshot_is_read_and_dropped_in_another_thread() {
    let document = Document::new("before").unwrap();
    let snapshot = document.snapshot().unwrap();
    let mut editor = Editor::new(&document).unwrap();
    let reader = std::thread::spawn(move || {
        let mut text = Vec::new();
        for _ in 0..1000 {
            text = snapshot.chunks().flatten().copied().collect();
        }
        (String::from_utf8(text).unwrap(), snapshot)
    });
    for _ in 0..200 {
        editor.type_text("x").unwrap();
    }
    drop((editor, document));
    let (text, snapshot) = reader.join().unwrap();
    assert_eq!(text, "before");
    // The last one that uses the memory is in a thread that never saw the document.
    std::thread::spawn(move || drop(snapshot)).join().unwrap();
}

#[test]
fn there_are_sixteen_snapshots() {
    let document = Document::new("text").unwrap();
    let kept: Vec<_> = (0..16).map(|_| document.snapshot().unwrap()).collect();
    assert_eq!(document.snapshot().unwrap_err(), Error::LimitReached);
    drop(kept);
    document.snapshot().unwrap();
}

#[test]
fn an_editor_has_one_view() {
    let editor = Editor::new(&Document::new("").unwrap()).unwrap();
    let view = View::new(&editor, Look::cells(9, 9)).unwrap();
    assert_eq!(View::new(&editor, Look::cells(9, 9)).unwrap_err(), Error::Busy);
    drop(view);
    View::new(&editor, Look::cells(9, 9)).unwrap();
}

#[test]
fn a_place_that_is_not_one_is_an_error() {
    let document = Document::new("é\n").unwrap();
    let mut editor = Editor::new(&document).unwrap();
    let mut view = View::new(&editor, Look::cells(9, 9)).unwrap();
    for wrong in [1, 9, usize::MAX] {
        assert_eq!(document.place(wrong), Err(Error::Invalid));
        assert_eq!(document.text_in(0..wrong), Err(Error::Invalid));
        assert_eq!(document.edit(wrong..wrong, "x"), Err(Error::Invalid));
        assert_eq!(editor.select(&[Selection::at(wrong)]), Err(Error::Invalid));
        assert!(document.mark(&Mark::new(0..wrong, 1)).is_err());
        assert!(view.spot(wrong).is_err());
        let _ = editor.run(Command::new(Do::MoveTo).place(wrong));
        let _ = editor.word_at(wrong);
    }
    #[allow(clippy::reversed_empty_ranges)]
    let reversed = 2..0;
    assert_eq!(document.text_in(reversed.clone()), Err(Error::Invalid));
    assert_eq!(document.edit(reversed, "x"), Err(Error::Invalid));
    assert_eq!(editor.select(&[]), Err(Error::Invalid));
    let crossed = [Edit::new(0..2, "a"), Edit::new(0..2, "b")];
    assert_eq!(document.edit_all(&crossed), Err(Error::Invalid));
    assert_eq!(editor.edit_all(&crossed), Err(Error::Invalid));
    assert_eq!(document.text(), "é\n");
    assert_eq!(document.line(7), None);
    assert!(document.search("", Search::default()).map_or(true, |found| found.is_empty()));
}

#[test]
fn a_text_that_is_not_utf8_is_replaced() {
    let document = Document::open(b"a\xFFb", Language::PLAIN).unwrap();
    assert!(document.replaced_invalid());
    assert_eq!(document.text(), "a\u{FFFD}b");
    assert!(!Document::new("a").unwrap().replaced_invalid());
}

#[test]
fn a_document_grows_by_itself() {
    let limits = Limits::default().room(1 << 16).cursors(10);
    let document = Document::with_limits("", Language::PLAIN, limits).unwrap();
    let mut editor = Editor::new(&document).unwrap();
    let long = "0123456789\n".repeat(100_000);
    editor.paste(&long).unwrap();
    assert_eq!(document.len(), long.len());
    document.edit(0..0, &long).unwrap();
    assert_eq!(document.lines_count(), 200_001);
    editor.run(Do::Undo).unwrap();
    editor.run(Do::Undo).unwrap();
    assert!(document.is_empty());
    while !editor.rest() {}
}

#[test]
fn a_limit_of_cursors_is_kept() {
    let limits = Limits::default().cursors(3);
    let document = Document::with_limits("a\na\na\na\na\n", Language::PLAIN, limits).unwrap();
    let mut editor = Editor::new(&document).unwrap();
    let many: Vec<_> = (0..5).map(|line| Selection::at(2 * line)).collect();
    let _ = editor.select(&many);
    assert!(editor.selections().len() <= 3);
    editor.run(Do::SelectMatches).unwrap();
    assert!(editor.selections().len() <= 3);
}

/// What measures the letters is of the app, and may do anything with the rest.
#[test]
fn what_measures_may_use_or_drop_everything() {
    type Shared = Rc<RefCell<Option<View>>>;
    for what in 0..4 {
        let document = Document::new("some letters: ñ é ü 漢\nab").unwrap();
        let mut editor = Editor::new(&document).unwrap();
        let mut other = Editor::new(&document).unwrap();
        let place: Shared = Rc::default();
        let inside = Rc::clone(&place);
        let mut turns = 0;
        let measure = move |letter: &str, _| {
            turns += 1;
            match what {
                // Another editor writes in the middle.
                0 if turns < 20 => drop(other.type_text(letter)),
                // Its own view goes away, if nobody is using it.
                1 => drop(inside.try_borrow_mut().map(|mut view| view.take())),
                // Widths that no letter has.
                2 => return if turns % 2 == 0 { 0 } else { u32::MAX },
                _ => {}
            }
            64 * 8
        };
        let look = Look::pixels(200, 100, 20, 8.0).wrap(Wrap::Width);
        let view = View::measured(&editor, look, measure);
        if let Ok(view) = view {
            *place.borrow_mut() = Some(view);
        }
        for kind in [Do::Down, Do::RowEnd, Do::AddUp, Do::ColumnRight] {
            let _ = editor.run(kind);
        }
        if let Some(view) = place.borrow_mut().as_mut() {
            let _ = view.frame().map(|frame| format!("{frame:?}"));
        }
        while what != 2 && !editor.rest() {}
        place.borrow_mut().take();
    }
}

/// A generator that always gives the same.
struct Chance(u64);

impl Chance {
    fn below(&mut self, end: u64) -> u64 {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 7;
        self.0 ^= self.0 << 17;
        self.0 % end.max(1)
    }
}

/// Every command, in any order and with anything in it, with a frame from time to time. The core stops the
/// program when it is used wrong, and safe code must not be able to do it.
#[test]
fn no_command_stops_the_program() {
    let kinds: Vec<Do> = (0..).map_while(Do::from_number).collect();
    assert!(kinds.len() > 100);
    // `SEEDS=100..400` for other ones. With 285 the core of 0.8.0 does not come back from `Do::BlankAfter`: the rows of a
    // view that nobody measured become fewer while it walks over them.
    let seeds = std::env::var("SEEDS").unwrap_or_else(|_| "1..13".into());
    let (first, end) = seeds.split_once("..").expect("two numbers");
    for seed in first.parse().unwrap()..end.parse().unwrap() {
        let mut chance = Chance(0x9E37_79B9_7F4A_7C15_u64.wrapping_mul(seed));
        let text = "fn a(b) {\n\tif \"c\" { d(1) } // é 漢 😀\n}\n\n    e\r\nf".repeat(3);
        let language = Language::find("rust").unwrap_or_default();
        let document = Document::open(&text, language).unwrap();
        let mut editors = [Editor::new(&document).unwrap(), Editor::new(&document).unwrap()];
        let look = Look::cells(20, 6).wrap(Wrap::Width);
        let mut views = editors.each_ref().map(|editor| View::new(editor, look).unwrap());
        let mut snapshots = Vec::new();
        for _ in 0..400 {
            let which = chance.below(2) as usize;
            let (editor, view) = (&mut editors[which], &mut views[which]);
            let kind = kinds[chance.below(kinds.len() as u64) as usize];
            let texts = ["(", "\n", "}", "\"", "word", "", "é", "a\r\nb", "\t"];
            let mut some = || texts[chance.below(texts.len() as u64) as usize];
            let (text, all) = (some(), [some(), some()]);
            let end = document.len() as u64;
            let mut command = Command::new(kind).text(text).place(chance.below(end + 2) as usize);
            if chance.below(4) == 0 {
                command = command.texts(&all);
            }
            if chance.below(2) == 0 {
                command = command.how(1 << chance.below(16)).count(chance.below(5) as u32);
            }
            let _ = editor.run(command);
            match chance.below(12) {
                0 => view.frame().unwrap().rows().for_each(|row| drop(row.letters().unwrap())),
                1 => drop(editor.rest()),
                2 => drop(editor.toggle_fold(chance.below(20) as usize)),
                3 => snapshots.push(document.snapshot().ok()),
                4 => snapshots.clear(),
                5 => {
                    let hit = view.hit(chance.below(30) as i32 - 5, chance.below(10) as i32 - 2);
                    let _ = editor.run(Command::new(Do::CreateCursor).at(&hit.unwrap()));
                }
                6 => {
                    let tabs = chance.below(9) as u32;
                    let settings = Settings::default().tab_size(tabs).inserts_spaces(tabs > 3);
                    editor.set_settings(settings).unwrap();
                }
                7 => {
                    let size = (chance.below(50) as u32, chance.below(9) as u32);
                    view.set_look(look.size(size.0, size.1)).unwrap();
                }
                8 => drop(document.undo()),
                9 => drop(document.mark(&Mark::new(0..chance.below(end + 1) as usize, 3))),
                _ => {}
            }
        }
        assert_eq!(document.text().len(), document.len());
    }
}

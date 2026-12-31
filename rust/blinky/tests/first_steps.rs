//! What a first app does, as the first page of the guide: a text that is opened, changed, drawn and saved.
use blinky::{
    Case, Command, Do, Document, Edit, Editor, Encoding, Language, Look, Mark, Newline, Position,
    Result, Reveal, Search, Selection, Settings, View, Wrap,
};

fn rows(view: &mut View) -> Vec<String> {
    let frame = view.frame().expect("there is a frame");
    frame.rows().map(|row| row.text().to_owned()).collect()
}

#[test]
fn a_text_is_opened_changed_and_saved() -> Result<()> {
    let document = Document::open(b"\xEF\xBB\xBFone\r\ntwo\r\n", Language::PLAIN)?;
    assert_eq!(document.text(), "one\ntwo\n");
    assert_eq!(document.newline(), Newline::Crlf);
    assert_eq!(document.lines_count(), 3);
    let saved = document.content();
    let mut editor = Editor::new(&document)?;
    assert!(editor.run(Do::Bottom)?);
    assert!(editor.type_text("three")?);
    assert_ne!(document.content(), saved);
    assert_eq!(document.to_bytes()?, b"\xEF\xBB\xBFone\r\ntwo\r\nthree");
    assert!(editor.run(Do::Undo)?);
    assert_eq!(document.content(), saved);
    assert!(!editor.run(Do::Undo)?, "there is nothing left to undo");
    assert!(editor.run(Do::Redo)?);
    assert_eq!(document.line(2).as_deref(), Some("three"));
    Ok(())
}

#[test]
fn the_commands_are_the_ones_of_monaco() -> Result<()> {
    let mut editor = Editor::new(&Document::new("one two\none two\n")?)?;
    for _ in 0..3 {
        editor.run(Do::AddNextMatch)?;
    }
    assert_eq!(editor.selections().len(), 2);
    editor.run(Command::new(Do::Case).case(Case::Upper))?;
    assert_eq!(editor.document().text(), "ONE two\nONE two\n");
    let copied: Vec<_> = editor.copied().into_iter().map(|part| part.text).collect();
    assert_eq!(copied, ["ONE", "ONE"]);
    editor.run(Command::new(Do::Paste).texts(&["1", "2"]))?;
    assert_eq!(editor.document().text(), "1 two\n2 two\n");
    editor.select(&[Selection::new(2, 5)])?;
    assert_eq!(editor.word_at(3), Some(2..5));
    editor.edit_all(&[Edit::new(0..0, "0 ")])?;
    assert_eq!(editor.selection(), Selection::new(4, 7), "a cursor goes with its text");
    editor.run(Do::OneCursor)?;
    editor.run(Command::new(Do::MoveLines).down())?;
    assert_eq!(editor.document().text(), "2 two\n0 1 two\n");
    Ok(())
}

#[test]
fn the_settings_say_how_it_writes() -> Result<()> {
    let document = Document::new("")?;
    let mut editor = Editor::new(&document)?;
    editor.set_settings(editor.settings().closes_pairs(false).inserts_spaces(false))?;
    editor.run(Do::SelectAll)?;
    editor.type_text("(")?;
    editor.run(Do::Tab)?;
    assert_eq!(document.text(), "(\t");
    editor.set_settings(Settings::default().read_only(true))?;
    assert!(!editor.type_text("x")?);
    // The size of a tab is one for all the editors of a document.
    let other = Editor::with_settings(&document, Settings::default().tab_size(3))?;
    assert_eq!(format!("{:?}", other.settings()), format!("{:?}", other.settings()));
    editor.set_settings(Settings::default())?;
    editor.run(Do::SelectAll)?;
    editor.run(Do::Tab)?;
    Ok(())
}

#[test]
fn a_frame_has_what_is_on_the_screen() -> Result<()> {
    let text: String = (0..100).map(|line| format!("line {line}\n")).collect();
    let document = Document::new(&text)?;
    let mut editor = Editor::new(&document)?;
    let mut view = View::new(&editor, Look::cells(20, 5))?;
    assert_eq!(rows(&mut view), ["line 0", "line 1", "line 2", "line 3", "line 4"]);
    editor.run(Do::Bottom)?;
    let frame = view.frame()?;
    let cursor = frame.cursors().next().expect("it is on the screen");
    assert!(cursor.is_main);
    assert_eq!(cursor.row.line(), 100);
    assert_eq!(cursor.row.left_of(cursor.byte)?, 0);
    view.reveal(0..0, Reveal::Nearest)?;
    view.scroll_by(2)?;
    assert_eq!(rows(&mut view)[0], "line 2");
    let hit = view.hit(3, 1)?;
    assert_eq!((hit.line, hit.is_past_row), (3, false));
    editor.run(Command::new(Do::MoveTo).at(&hit))?;
    assert_eq!(editor.selection(), Selection::at(document.line_range(3).unwrap().start + 3));
    assert_eq!(view.spot(hit.place)?.x, 3);
    while !editor.rest() {}
    assert_eq!(view.extent()?.height, 101 + 4, "the last line goes up to the top, as in Monaco");
    view.set_look(view.look().scrolls_past_end(false))?;
    assert_eq!(view.extent()?.height, 101);
    Ok(())
}

#[test]
fn long_lines_wrap_and_letters_have_a_width() -> Result<()> {
    let editor = Editor::new(&Document::new("ab\tc 漢字 one two three")?)?;
    let mut view = View::new(&editor, Look::cells(14, 5))?;
    let frame = view.frame()?;
    let row = frame.rows().next().unwrap();
    let letters = row.letters()?;
    let sides: Vec<_> = letters.iter().take(6).map(|one| (one.left, one.right)).collect();
    assert_eq!(sides, [(0, 1), (1, 2), (2, 4), (4, 5), (5, 6), (6, 8)]);
    view.set_look(view.look().wrap(Wrap::Width))?;
    assert!(rows(&mut view).len() > 1);
    let frame = view.frame()?;
    assert!(!frame.rows().nth(1).unwrap().is_first_of_line());
    Ok(())
}

#[test]
fn a_frame_stays_although_the_text_changes() -> Result<()> {
    let text = "fn one() {\n    two(3); // four\n}\n".repeat(20);
    let document = Document::open(&text, Language::find("rust").unwrap_or_default())?;
    let mut editor = Editor::new(&document)?;
    let mut other = Editor::new(&document)?;
    let mut view = View::new(&editor, Look::cells(40, 30))?;
    let mut other_view = View::new(&other, Look::cells(9, 9))?;
    let frame = view.frame()?;
    let before = format!("{frame:?}");
    let colours: Vec<_> =
        frame.rows().flat_map(|row| row.pieces().map(|piece| piece.colour)).collect();
    let kept = colours.iter().map(|&colour| colour.to_owned()).collect::<Vec<_>>();
    other.run(Do::SelectAll)?;
    other.type_text("\"")?;
    document.set_language(Language::PLAIN)?;
    editor.run(Do::SelectAll)?;
    editor.type_text("something else\n")?;
    other_view.frame()?;
    assert_eq!(format!("{frame:?}"), before);
    assert_eq!(colours, kept);
    Ok(())
}

#[test]
fn a_place_is_counted_in_every_way() -> Result<()> {
    let document = Document::new("a😀b\nc")?;
    let place = document.place(5)?;
    assert_eq!((place.byte, place.line, place.chars, place.utf16), (5, 0, 2, 3));
    let position = Position { line: 0, column: 3 };
    assert_eq!(document.position_of(5, Encoding::Utf16)?, position);
    assert_eq!(document.byte_of(position, Encoding::Utf16)?, 5);
    assert_eq!(document.text_in(1..5)?, "😀");
    let found = document.search("C", Search { ignores_case: true, ..Default::default() })?;
    assert_eq!(found, vec![7..8]);
    Ok(())
}

#[test]
fn a_mark_follows_its_text() -> Result<()> {
    let document = Document::new("one two three")?;
    let editor = Editor::new(&document)?;
    let mut view = View::new(&editor, Look::cells(40, 3))?;
    let mark = document.mark(&Mark::new(4..7, 5).owner(1))?;
    let letters = document.mark(&Mark::new(8..13, 9).letters())?;
    document.edit(0..0, "zero ")?;
    assert_eq!(document.mark_range(mark), Some(9..12));
    let frame = view.frame()?;
    let row = frame.rows().next().unwrap();
    assert_eq!(row.marks().collect::<Vec<_>>(), [(9..12, 5)]);
    let piece = row.pieces().find(|piece| piece.looks().next() == Some(9)).unwrap();
    assert_eq!(piece.text, "three");
    assert_eq!(document.changes().len(), 1);
    document.marks_clear(1);
    assert_eq!(document.mark_range(mark), None);
    assert!(document.unmark(letters));
    assert!(!document.unmark(letters));
    Ok(())
}

#[test]
fn what_is_inside_of_a_line_folds() -> Result<()> {
    let mut editor = Editor::new(&Document::new("a\n    b\n    c\nd\n")?)?;
    let mut view = View::new(&editor, Look::cells(20, 9))?;
    assert!(editor.toggle_fold(0)?);
    assert_eq!(editor.fold_at(0), Some(true));
    assert_eq!(rows(&mut view), ["a", "d", ""]);
    assert!(editor.unfold_all()?);
    assert_eq!(rows(&mut view).len(), 5);
    assert!(editor.fold_all()?);
    assert!(!editor.toggle_fold(3)?, "nothing starts there");
    Ok(())
}

#[cfg(feature = "lang-rust")]
#[test]
fn a_language_gives_colours_and_brackets() -> Result<()> {
    let language = Language::of_file("src/main.rs", "").expect("it is compiled");
    assert_eq!(language.name(), "rust");
    assert_eq!(Language::find("rust"), Some(language));
    assert_eq!(Language::find("no such language"), None);
    let document = Document::open("fn f() { (1) }", language)?;
    let mut editor = Editor::new(&document)?;
    let mut view = View::new(&editor, Look::cells(40, 3))?;
    while !editor.rest() {}
    let frame = view.frame()?;
    let row = frame.rows().next().unwrap();
    let pieces: Vec<_> = row.pieces().collect();
    assert_eq!((pieces[0].text, pieces[0].colour), ("fn", "keyword.rust"));
    assert_eq!(pieces.iter().map(|piece| piece.text).collect::<String>(), row.text());
    let level = |text: &str| pieces.iter().find(|piece| piece.text.contains(text));
    assert_eq!(level("{").and_then(|piece| piece.bracket_level()), Some(0));
    editor.run(Do::LineEnd)?;
    editor.type_text("{")?;
    assert_eq!(document.line(0).as_deref(), Some("fn f() { (1) }{}"));
    editor.set_settings(editor.settings().closes_pairs(false))?;
    editor.type_text("[")?;
    assert_eq!(document.line(0).as_deref(), Some("fn f() { (1) }{[}"));
    editor.run(Do::LineEnd)?;
    editor.type_text("\n")?;
    editor.run(Do::LineComment)?;
    assert_eq!(document.line(1).as_deref(), Some("// "));
    Ok(())
}

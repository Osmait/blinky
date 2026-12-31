use crate::command::Command;
use crate::commands::Do;
use crate::document::{raw_edits, Document, Edit};
use crate::error::{check, done, Error, Result};
use crate::language;
use crate::memory::ALLOCATOR;
use crate::sys;
use crate::view::Measure;
use std::cell::Cell;
use std::fmt;
use std::ops::Range;
use std::ptr;
use std::rc::Rc;

/// Of asking for something that is missing.
const TURNS_MAX: u32 = 1024;
/// That a command waits for, some milliseconds. Then it goes on.
const WAITED_LINES: u32 = 2000;
/// Letters whose width is asked at once.
const LETTERS: usize = 64;

/// What a cursor selects, from the place where it started to the one of the cursor. Both are the
/// same if there is nothing selected.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Selection {
    pub anchor: usize,
    pub cursor: usize,
}

impl Selection {
    /// Only a cursor.
    pub fn at(byte: usize) -> Self {
        Selection { anchor: byte, cursor: byte }
    }

    pub fn new(anchor: usize, cursor: usize) -> Self {
        Selection { anchor, cursor }
    }

    pub fn range(self) -> Range<usize> {
        self.anchor.min(self.cursor)..self.anchor.max(self.cursor)
    }

    pub fn is_empty(self) -> bool {
        self.anchor == self.cursor
    }
}

/// How an editor writes. What nobody says is as in Monaco.
#[derive(Clone, Copy, Debug)]
pub struct Settings {
    pub(crate) raw: sys::blk_editor_settings,
}

impl Default for Settings {
    /// Four spaces.
    fn default() -> Self {
        let mut raw = sys::blk_editor_settings::new();
        raw.tab_size = 4;
        Settings { raw }
    }
}

impl Settings {
    /// What the text already has, with four spaces if it has no indentation. A `Makefile` and a file
    /// of Go start with tabs.
    pub fn of(document: &Document) -> Self {
        let mut settings = Settings::default();
        let mut inserts_spaces =
            u32::from(!matches!(document.language().name(), "makefile" | "go"));
        // SAFETY: the document is alive, and nobody changes it meanwhile.
        unsafe {
            let text = sys::blk_document_text(document.as_ptr());
            sys::blk_text_guess_indentation(text, &mut settings.raw.tab_size, &mut inserts_spaces);
        }
        settings.inserts_spaces(inserts_spaces != 0)
    }

    fn flag(mut self, flag: u32, is_on: bool) -> Self {
        self.raw.flags = if is_on { self.raw.flags | flag } else { self.raw.flags & !flag };
        self
    }

    /// The columns of a tab, which are also the ones of a level. All the editors of a document have
    /// the same one: the last that was given.
    pub fn tab_size(mut self, columns: u32) -> Self {
        self.raw.tab_size = columns.max(1);
        self
    }

    /// Spaces or tabs, for the indentation.
    pub fn inserts_spaces(self, inserts: bool) -> Self {
        self.flag(sys::BLK_SETTING_TABS, !inserts)
    }

    /// The commands that edit do nothing.
    pub fn read_only(self, is_read_only: bool) -> Self {
        self.flag(sys::BLK_SETTING_READ_ONLY, is_read_only)
    }

    /// What is typed goes over what is there.
    pub fn overtype(self, is_on: bool) -> Self {
        self.flag(sys::BLK_SETTING_OVERTYPE, is_on)
    }

    /// A bracket or a quote brings the other one.
    pub fn closes_pairs(mut self, closes: bool) -> Self {
        let how = if closes { sys::BLK_CLOSE_BY_LANGUAGE } else { sys::BLK_CLOSE_NEVER };
        self.raw.close_brackets = how;
        self.raw.close_quotes = how;
        self.raw.close_comments = how;
        self
    }

    /// Enter indents as the language says.
    pub fn indents(mut self, indents: bool) -> Self {
        self.raw.auto_indent = if indents { sys::BLK_INDENT_FULL } else { sys::BLK_INDENT_NONE };
        self
    }
}

/// A part of what the cursors copy.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Copied {
    /// What goes to the clipboard.
    pub text: String,
    /// There was nothing selected, so it is a whole line. A paste of it says
    /// [`sys::BLK_HOW_WHOLE_LINE_TEXT`] in [`Command::how`].
    pub is_line: bool,
}

pub(crate) struct EditorInner {
    pub(crate) raw: *mut sys::blk_editor,
    pub(crate) document: Document,
    folds: Cell<*mut sys::blk_folds>,
    settings: Cell<Settings>,
    /// The one that it has, or NULL. The view takes it out before it goes.
    pub(crate) view: Cell<*mut sys::blk_view>,
    /// It is not here while it runs, so one that asks for something finds none, and gets an error.
    pub(crate) measure: Cell<Option<Measure>>,
}

impl Drop for EditorInner {
    fn drop(&mut self) {
        // SAFETY: its view is gone, because it keeps this alive. The parts of the document live
        // longer, and the editor leaves them first, as the header asks.
        unsafe {
            if !self.folds.get().is_null() {
                sys::blk_folds_destroy(self.folds.get());
            }
            sys::blk_editor_indents_set(self.raw, ptr::null_mut());
            sys::blk_editor_brackets_set(self.raw, ptr::null_mut());
            sys::blk_editor_colours_set(self.raw, ptr::null_mut());
            sys::blk_editor_destroy(self.raw);
        }
    }
}

/// The cursors over a document, and the commands that move them and write. They do what Monaco does.
///
/// It keeps its document alive. Several editors may be over the same one.
pub struct Editor {
    pub(crate) inner: Rc<EditorInner>,
}

impl Editor {
    /// With the indentation that the text already has.
    pub fn new(document: &Document) -> Result<Self> {
        Self::with_settings(document, Settings::of(document))
    }

    pub fn with_settings(document: &Document, settings: Settings) -> Result<Self> {
        let owner = &document.inner;
        // All of the text again, as in capitals, or with other blanks before each line.
        let written = document.len() as u64 * 5 / 4 + u64::from(owner.edits_max) * 128;
        let mut settings = settings;
        settings.raw.cursors_limit = owner.cursors_max;
        let mut options = sys::blk_editor_options::new();
        options.cursors_max = owner.cursors_max;
        options.allocator = ALLOCATOR;
        options.document = owner.raw.0;
        options.edits_max = owner.edits_max;
        options.text_bytes_max = written.min(1_073_741_822) as u32;
        options.settings = &settings.raw;
        let mut raw = ptr::null_mut();
        // SAFETY: the document lives longer, because the editor keeps it.
        check(unsafe { sys::blk_editor_create(&options, &mut raw) })?;
        let inner = Rc::new(EditorInner {
            raw,
            document: document.share(),
            folds: Cell::new(ptr::null_mut()),
            settings: Cell::new(settings),
            view: Cell::new(ptr::null_mut()),
            measure: Cell::new(None),
        });
        let mut editor = Editor { inner };
        editor.parts_set()?;
        let mut editors = owner.editors.borrow_mut();
        editors.retain(|one| one.strong_count() > 0);
        editors.push(Rc::downgrade(&editor.inner));
        drop(editors);
        editor.tab_size_share()?;
        editor.set_focus(true);
        Ok(editor)
    }

    fn parts_set(&self) -> Result<()> {
        let owner = &self.inner.document.inner;
        let raw = self.inner.raw;
        // SAFETY: the languages live until the end, and the parts as long as the document.
        unsafe {
            check(sys::blk_editor_language_set(raw, language::all(), owner.language.get().0))?;
            check(sys::blk_editor_colours_set(raw, owner.colours.get()))?;
            check(sys::blk_editor_brackets_set(raw, owner.brackets.get()))?;
            check(sys::blk_editor_indents_set(raw, owner.indents.get()))?;
            let mut options = sys::blk_folds_options::new();
            options.allocator = ALLOCATOR;
            options.editor = raw;
            let mut folds = ptr::null_mut();
            check(sys::blk_folds_create(&options, &mut folds))?;
            self.inner.folds.set(folds);
        }
        Ok(())
    }

    /// The one that it writes in, also if the app dropped its own.
    pub fn document(&self) -> &Document {
        &self.inner.document
    }

    // Commands ------------------------------------------------------------------------------------

    /// Runs a command. `false` if there was nothing to do, as undo at the start.
    ///
    /// ```
    /// use blinky::{Command, Do, Document, Editor, Words};
    ///
    /// let mut editor = Editor::new(&Document::new("one two")?)?;
    /// editor.run(Command::new(Do::WordRight).words(Words::End).selecting())?;
    /// editor.type_text("1")?;
    /// assert_eq!(editor.document().text(), "1 two");
    /// editor.run(Do::Undo)?;
    /// assert_eq!(editor.document().text(), "one two");
    /// # Ok::<(), blinky::Error>(())
    /// ```
    ///
    /// What the core asks for in the middle is given here: colours, widths and memory. Only when
    /// [`Do::Type`] fails with [`from_keyboard`](Command::from_keyboard) may some of its letters be
    /// written already, because each one is a command.
    pub fn run<'a>(&mut self, command: impl Into<Command<'a>>) -> Result<bool> {
        done(self.inner.run(&command.into())?)
    }

    /// What a person types. Enter is `\n`, which indents, and a bracket brings the other one.
    pub fn type_text(&mut self, text: &str) -> Result<bool> {
        self.run(Command::new(Do::Type).from_keyboard().text(text))
    }

    /// What comes from the clipboard. If it is what [`copied`](Self::copied) gave of several cursors,
    /// [`Command::texts`] gives each one its own.
    pub fn paste(&mut self, text: &str) -> Result<bool> {
        self.run(Command::new(Do::Paste).from_keyboard().text(text))
    }

    /// Changes of the app, as a rename, in any order and with the places of before. They are one step
    /// of undo, and the cursors go with their text. `false` also if the editor is read-only:
    /// [`Document::edit_all`] is for that.
    pub fn edit_all(&mut self, edits: &[Edit<'_>]) -> Result<bool> {
        let edits = raw_edits(edits);
        let count = u32::try_from(edits.len()).map_err(|_| Error::LimitReached)?;
        loop {
            let mut answer = sys::blk_editor_answer::new();
            // SAFETY: the edits and their texts live until it returns.
            let result =
                unsafe { sys::blk_editor_edit(self.inner.raw, edits.as_ptr(), count, &mut answer) };
            let is_short = result != sys::BLK_OK && answer.missing_bytes > 0;
            if !is_short || !self.inner.document.inner.grow(answer.missing_bytes) {
                return done(result);
            }
        }
    }

    /// The parts that the cursors copy, in the order of the text. The clipboard has them with a line
    /// break between each two. [`Do::Cut`] takes them out.
    pub fn copied(&self) -> Vec<Copied> {
        let raw = self.inner.raw;
        // SAFETY: with no room it only counts, and then there is room for all of them.
        let parts = unsafe {
            let count = sys::blk_editor_copied(raw, ptr::null_mut(), 0);
            let mut parts = vec![sys::blk_copied::default(); count as usize];
            sys::blk_editor_copied(raw, parts.as_mut_ptr(), count);
            parts
        };
        let part = |part: sys::blk_copied| {
            let range = part.start as usize..part.end as usize;
            let mut text = self.document().text_in(range).unwrap_or_default();
            if part.is_line != 0 {
                text.push('\n');
            }
            Copied { text, is_line: part.is_line != 0 }
        };
        parts.into_iter().map(part).collect()
    }

    // Cursors -------------------------------------------------------------------------------------

    /// All of them, the main one first.
    pub fn selections(&self) -> Vec<Selection> {
        let raw = self.inner.raw;
        // SAFETY: with no room it only counts, and then there is room for all of them.
        let selections = unsafe {
            let count = sys::blk_editor_selections(raw, ptr::null_mut(), 0);
            let mut selections = vec![sys::blk_selection::default(); count as usize];
            sys::blk_editor_selections(raw, selections.as_mut_ptr(), count);
            selections
        };
        let selection = |one: sys::blk_selection| Selection {
            anchor: one.anchor as usize,
            cursor: one.cursor as usize,
        };
        selections.into_iter().map(selection).collect()
    }

    /// The main one.
    pub fn selection(&self) -> Selection {
        let mut main = sys::blk_selection::default();
        // SAFETY: there is room for one, and there is always one.
        unsafe { sys::blk_editor_selections(self.inner.raw, &mut main, 1) };
        Selection { anchor: main.anchor as usize, cursor: main.cursor as usize }
    }

    /// Puts the cursors in other places. The screen stays where it is:
    /// [`View::reveal`](crate::View::reveal) goes there.
    pub fn select(&mut self, selections: &[Selection]) -> Result<()> {
        if selections.is_empty() {
            return Err(Error::Invalid);
        }
        let raw: Vec<_> = selections
            .iter()
            .map(|one| sys::blk_selection { anchor: one.anchor as u64, cursor: one.cursor as u64 })
            .collect();
        let count = u32::try_from(raw.len()).map_err(|_| Error::LimitReached)?;
        // SAFETY: the selections live until it returns.
        self.inner.measured(|| unsafe {
            sys::blk_editor_select(self.inner.raw, raw.as_ptr(), count, ptr::null_mut())
        })
    }

    /// The word at a place, or that ends there.
    pub fn word_at(&self, byte: usize) -> Option<Range<usize>> {
        let mut word = sys::blk_range::default();
        // SAFETY: the editor is alive.
        check(unsafe { sys::blk_editor_word(self.inner.raw, byte as u64, &mut word) }).ok()?;
        Some(word.start as usize..word.end as usize)
    }

    // Settings ------------------------------------------------------------------------------------

    pub fn settings(&self) -> Settings {
        self.inner.settings.get()
    }

    pub fn set_settings(&mut self, settings: Settings) -> Result<()> {
        let mut settings = settings;
        settings.raw.cursors_limit = self.inner.document.inner.cursors_max;
        // SAFETY: the settings are copied, and have no text of the app.
        check(unsafe { sys::blk_editor_settings_set(self.inner.raw, &settings.raw) })?;
        self.inner.settings.set(settings);
        self.tab_size_share()
    }

    /// The brackets and the indentation of a document have one size of a tab, so all its editors do.
    fn tab_size_share(&mut self) -> Result<()> {
        let tab_size = self.settings().raw.tab_size;
        for other in self.inner.document.inner.editors() {
            let settings = other.settings.get().tab_size(tab_size);
            if other.settings.get().raw.tab_size == tab_size {
                continue;
            }
            // SAFETY: the other one is alive.
            check(unsafe { sys::blk_editor_settings_set(other.raw, &settings.raw) })?;
            other.settings.set(settings);
        }
        Ok(())
    }

    /// Whether it has the keyboard. Undo brings back the cursors of an editor that has it, and only
    /// then is the pair of a bracket marked. It starts with it, so an app with several editors says
    /// it of each one.
    pub fn set_focus(&mut self, has_focus: bool) {
        // SAFETY: the editor is alive.
        unsafe { sys::blk_editor_focus_set(self.inner.raw, u32::from(has_focus)) };
    }

    // Folds ---------------------------------------------------------------------------------------

    /// Whether a line starts something that can be folded, and if it is folded.
    pub fn fold_at(&self, line: usize) -> Option<bool> {
        let line = u32::try_from(line).ok()?;
        let mut fold = sys::blk_fold::default();
        // SAFETY: the folds live as long as the editor.
        check(unsafe { sys::blk_folds_at_line(self.inner.folds.get(), line, &mut fold) }).ok()?;
        Some(fold.is_collapsed != 0)
    }

    /// Folds what starts in a line, or opens it. `false` if nothing does.
    pub fn toggle_fold(&mut self, line: usize) -> Result<bool> {
        let line = u32::try_from(line).map_err(|_| Error::Invalid)?;
        self.inner.folds_end();
        if self.fold_at(line as usize).is_none() {
            return Ok(false);
        }
        self.inner.fold(sys::BLK_FOLDS_DO_TOGGLE, &[line])
    }

    pub fn fold_all(&mut self) -> Result<bool> {
        self.inner.folds_end();
        self.inner.fold(sys::BLK_FOLDS_DO_FOLD_ALL, &[])
    }

    pub fn unfold_all(&mut self) -> Result<bool> {
        self.inner.folds_end();
        self.inner.fold(sys::BLK_FOLDS_DO_UNFOLD_ALL, &[])
    }

    // Later ---------------------------------------------------------------------------------------

    /// Some of what is left for when the app has nothing to do: colours, pairs, what can be folded and
    /// how high the text is. It takes some milliseconds at most. `true` when there is no more, until
    /// something changes.
    pub fn rest(&mut self) -> bool {
        self.inner.rest(500)
    }

    /// For the functions of [`crate::sys`] that this crate does not have. Whoever uses it does not
    /// destroy it, nor leaves in it something that lives longer.
    pub fn as_ptr(&self) -> *mut sys::blk_editor {
        self.inner.raw
    }
}

impl fmt::Debug for Editor {
    fn fmt(&self, to: &mut fmt::Formatter<'_>) -> fmt::Result {
        to.debug_struct("Editor")
            .field("document", &self.inner.document)
            .field("selection", &self.selection())
            .finish_non_exhaustive()
    }
}

impl EditorInner {
    /// Tries a command until it ends, and gives it what it asks for.
    fn run(&self, command: &Command<'_>) -> Result<sys::blk_result> {
        let piece =
            |text: &&str| sys::blk_piece { text: text.as_ptr(), text_bytes: text.len() as u64 };
        let texts: Vec<_> = command.texts.iter().map(piece).collect();
        let mut rest = command.raw;
        rest.text = command.text.as_ptr();
        rest.text_bytes = command.text.len() as u64;
        rest.texts = if texts.is_empty() { ptr::null() } else { texts.as_ptr() };
        rest.texts_count = u32::try_from(texts.len()).map_err(|_| Error::LimitReached)?;
        let document = &self.document.inner;
        let mut has_waited = false;
        let mut turns = 0;
        loop {
            let mut answer = sys::blk_editor_answer::new();
            // SAFETY: the texts live until this returns. After each call, what goes next is only a
            // part of the same text.
            let (result, next) = unsafe {
                let result = sys::blk_editor_do(self.raw, &rest, &mut answer);
                (result, sys::blk_editor_command_next(&mut rest, result, &answer))
            };
            has_waited &= answer.text_done == 0;
            let goes_on = match next {
                sys::BLK_NEXT_WIDTHS => self.widths_give(&mut turns),
                sys::BLK_NEXT_COLOURS => {
                    if !self.colours_wait(has_waited, answer.line_needed) {
                        rest.flags |= sys::BLK_HOW_WITHOUT_TOKENS;
                    }
                    has_waited = true;
                    true
                }
                // It may be full, or a snapshot may hold what could be used again.
                sys::BLK_NEXT_ROOM => document.grow(answer.missing_bytes),
                _ => false,
            };
            if !goes_on {
                if answer.is_almost_full != 0 {
                    document.grow_ahead();
                }
                return Ok(result);
            }
        }
    }

    /// Colours some lines more for a command that lacks them. `false` if it has to go on without
    /// them.
    fn colours_wait(&self, has_waited: bool, line: u32) -> bool {
        let colours = self.document.inner.colours.get();
        let mut info = sys::blk_document_colours_info::new();
        // SAFETY: the colours live as long as the document.
        unsafe {
            if has_waited {
                return false;
            }
            if sys::blk_document_colours_run(colours, WAITED_LINES) != 0 {
                return true;
            }
            sys::blk_document_colours_info_get(colours, &mut info);
        }
        info.lines_known > line
    }

    // Widths --------------------------------------------------------------------------------------

    /// Asks the app for the widths that are missing. `false` if it cannot say them.
    pub(crate) fn widths_give(&self, turns: &mut u32) -> bool {
        let mut letters = [sys::blk_letter_width::default(); LETTERS];
        let view = self.view.get();
        if view.is_null() || *turns == TURNS_MAX {
            return false;
        }
        *turns += 1;
        // SAFETY: the view is alive while it is here, and there is room for that many.
        let count = unsafe {
            sys::blk_view_widths_missing(view, letters.as_mut_ptr(), LETTERS as u32) as usize
        };
        let letters = &mut letters[..count.min(LETTERS)];
        let Some(mut measure) = self.measure.take() else {
            return letters.is_empty();
        };
        for letter in letters.iter_mut() {
            let bytes = (letter.text_bytes as usize).min(letter.text.len());
            // Only the first bytes of a longer one: up to the last `char` that is whole.
            let text = match std::str::from_utf8(&letter.text[..bytes]) {
                Ok(text) => text,
                Err(error) => {
                    let whole = &letter.text[..error.valid_up_to()];
                    std::str::from_utf8(whole).unwrap_or_default()
                }
            };
            letter.width = measure(text, crate::view::Font::of(letter.font));
        }
        // What measures is of the app, and may have dropped the view, or given it another one.
        if self.view.get() != view {
            return false;
        }
        self.measure.set(Some(measure));
        // SAFETY: the view is still the one of before.
        let result =
            unsafe { sys::blk_view_widths_set(view, letters.as_ptr(), letters.len() as u32) };
        letters.is_empty() || result == sys::BLK_OK
    }

    /// Calls something again until no width is missing.
    pub(crate) fn measured(&self, mut call: impl FnMut() -> sys::blk_result) -> Result<()> {
        let mut turns = 0;
        loop {
            let result = call();
            if result != sys::BLK_NEEDS_WIDTHS || !self.widths_give(&mut turns) {
                return check(result);
            }
        }
    }

    // Folds ---------------------------------------------------------------------------------------

    /// `true` if there are no steps left, or if they have to wait.
    fn folds_step(&self) -> bool {
        let mut state = sys::BLK_FOLDS_DONE;
        // SAFETY: the folds live as long as the editor.
        let result = unsafe { sys::blk_folds_step(self.folds.get(), &mut state) };
        result != sys::BLK_OK || state != sys::BLK_FOLDS_MORE
    }

    /// A command of folds needs all of them, as they are now.
    fn folds_end(&self) {
        let indents = self.document.inner.indents.get();
        // SAFETY: the indentation lives as long as the document.
        while unsafe { sys::blk_document_indents_run(indents, 100_000) } == 0 {}
        while !self.folds_step() {}
    }

    fn fold(&self, kind: u32, lines: &[u32]) -> Result<bool> {
        let mut command = sys::blk_folds_command::new();
        command.kind = kind;
        command.lines = if lines.is_empty() { ptr::null() } else { lines.as_ptr() };
        command.lines_count = lines.len() as u32;
        // SAFETY: the folds live as long as the editor, and the lines until it returns.
        done(unsafe { sys::blk_folds_do(self.folds.get(), &command) })
    }

    // Later ---------------------------------------------------------------------------------------

    fn rest(&self, lines: u32) -> bool {
        let document = &self.document.inner;
        document.widen();
        // SAFETY: the parts live as long as the document.
        let mut is_done = unsafe {
            let colours = sys::blk_document_colours_run(document.colours.get(), lines) != 0;
            let brackets = sys::blk_document_brackets_run(document.brackets.get(), lines) != 0;
            let indents = sys::blk_document_indents_run(document.indents.get(), lines) != 0;
            colours && brackets && indents
        };
        is_done = is_done && self.folds_step();
        let view = self.view.get();
        if view.is_null() {
            return is_done;
        }
        // SAFETY: the view is alive while it is here.
        let (is_measured, missing) = unsafe {
            let is_measured = sys::blk_view_step(view) != 0;
            (is_measured, sys::blk_view_widths_missing(view, ptr::null_mut(), 0))
        };
        // Without an answer they stay as they are, and nobody waits for them.
        if !is_measured && missing > 0 && !self.widths_give(&mut 0) {
            return is_done;
        }
        is_done && is_measured
    }
}

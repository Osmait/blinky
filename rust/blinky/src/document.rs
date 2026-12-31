use crate::editor::EditorInner;
use crate::error::{check, done, Error, Result};
use crate::language::{self, Language};
use crate::memory::ALLOCATOR;
use crate::snapshot::Snapshot;
use crate::sys;
use crate::text::{Encoding, Place, Position, Search, Text};
use std::cell::{Cell, RefCell};
use std::fmt;
use std::ops::Range;
use std::ptr;
use std::rc::{Rc, Weak};
use std::sync::Arc;

const MIB: u64 = 1 << 20;
/// Up to this, the document grows before it forgets the oldest undo.
const ROOM_AHEAD_MAX: u64 = 64 * MIB;
/// A document grows 31 times at most.
const ROOM_TURNS: u32 = 35;

/// The text alone, whose memory lives until the last snapshot goes, in whatever thread that is.
pub(crate) struct RawDocument(pub(crate) *mut sys::blk_document);

// SAFETY: only the thread of `Document` uses the pointer. The others keep it, and the last one of
// all destroys it, when nobody else has it.
unsafe impl Send for RawDocument {}
// SAFETY: the same: nothing can be done with a `&RawDocument` out of this crate.
unsafe impl Sync for RawDocument {}

impl Drop for RawDocument {
    fn drop(&mut self) {
        // SAFETY: what was made for it is gone, and so are its snapshots, which keep it alive.
        let result = unsafe { sys::blk_document_destroy(self.0) };
        debug_assert_eq!(result, sys::BLK_OK, "something still uses the document");
    }
}

/// What the editors of a document share.
pub(crate) struct DocumentInner {
    pub(crate) raw: Arc<RawDocument>,
    pub(crate) colours: Cell<*mut sys::blk_document_colours>,
    pub(crate) brackets: Cell<*mut sys::blk_document_brackets>,
    pub(crate) indents: Cell<*mut sys::blk_document_indents>,
    pub(crate) marks: Cell<*mut sys::blk_decorations>,
    pub(crate) language: Cell<Language>,
    /// So that all of them have the same language and the same size of a tab.
    pub(crate) editors: RefCell<Vec<Weak<EditorInner>>>,
    pub(crate) cursors_max: u32,
    pub(crate) edits_max: u32,
    room: Cell<u64>,
    replaced_invalid: bool,
}

impl Drop for DocumentInner {
    fn drop(&mut self) {
        // SAFETY: the editors and the views that used them are gone, because they keep this alive.
        // Each one was made once or is NULL, and the text goes after them.
        unsafe {
            if !self.marks.get().is_null() {
                sys::blk_decorations_destroy(self.marks.get());
            }
            if !self.indents.get().is_null() {
                sys::blk_document_indents_destroy(self.indents.get());
            }
            if !self.brackets.get().is_null() {
                sys::blk_document_brackets_destroy(self.brackets.get());
            }
            if !self.colours.get().is_null() {
                sys::blk_document_colours_destroy(self.colours.get());
            }
        }
    }
}

/// How much a document may have. All of it is reserved when it is made, and only what is used takes
/// memory of the computer.
#[derive(Clone, Copy, Debug)]
pub struct Limits {
    cursors: u32,
    marks: u32,
    lines: u32,
    room: usize,
}

impl Default for Limits {
    /// 10,000 cursors, 10,000 marks, and room to write a quarter of the text, or 1 MiB. The room for
    /// the text grows by itself.
    fn default() -> Self {
        Limits { cursors: 10_000, marks: 10_000, lines: 0, room: 0 }
    }
}

impl Limits {
    /// The cursors that an editor may have, from 1 to 100,000. Each one takes some 2 KiB.
    pub fn cursors(self, cursors: u32) -> Self {
        Limits { cursors: cursors.clamp(1, 100_000), ..self }
    }

    /// The [marks](Document::mark) that there may be, of 56 bytes.
    pub fn marks(self, marks: u32) -> Self {
        Limits { marks: marks.clamp(1, 1 << 24), ..self }
    }

    /// The lines that one command may change, if they will be many more than there are now.
    pub fn lines(self, lines: u32) -> Self {
        Limits { lines: lines.min(1 << 28), ..self }
    }

    /// The bytes that can be written, with their undo, before it asks for more memory.
    pub fn room(self, bytes: usize) -> Self {
        Limits { room: bytes, ..self }
    }
}

/// How lines end when the text is saved. Inside there is only `\n`.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Newline {
    Lf,
    Crlf,
}

/// One change of [`Document::edit_all`]: these bytes, for this text.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Edit<'a> {
    pub range: Range<usize>,
    pub text: &'a str,
}

impl<'a> Edit<'a> {
    pub fn new(range: Range<usize>, text: &'a str) -> Self {
        Edit { range, text }
    }
}

pub(crate) fn raw_edits(edits: &[Edit<'_>]) -> Vec<sys::blk_edit> {
    let raw = |edit: &Edit<'_>| sys::blk_edit {
        start: edit.range.start as u64,
        end: edit.range.end as u64,
        text: edit.text.as_ptr(),
        text_bytes: edit.text.len() as u64,
        ..Default::default()
    };
    edits.iter().map(raw).collect()
}

/// What the last command changed, to tell it to somebody who has the text too, as a language server.
/// The places of each one are the ones of its own moment.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Change {
    pub start: Place,
    pub end_old: Place,
    pub end_new: Place,
}

/// Something that is painted over a part of the text and follows it: an error, a match, a
/// breakpoint. `look` is a number of the app, which says how it looks, below
/// [`LOOK_BRACKET_MATCH`](crate::LOOK_BRACKET_MATCH).
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Mark {
    range: Range<usize>,
    look: u32,
    owner: u32,
    paint: u32,
    flags: u32,
    grows: bool,
}

impl Mark {
    /// Behind the letters, as a box.
    pub fn new(range: Range<usize>, look: u32) -> Self {
        Mark { range, look, owner: 0, paint: sys::BLK_PAINT_BACK, flags: 0, grows: false }
    }

    /// What it paints is the letters: they come in the looks of each [`Piece`](crate::Piece).
    pub fn letters(self) -> Self {
        Mark { paint: sys::BLK_PAINT_TEXT, ..self }
    }

    /// From one side to the other of each of its lines.
    pub fn whole_lines(self) -> Self {
        Mark { flags: self.flags | sys::BLK_DECORATION_WHOLE_LINE, ..self }
    }

    /// What is written at its ends goes inside.
    pub fn grows(self) -> Self {
        Mark { grows: true, ..self }
    }

    /// To remove them together, with [`Document::marks_clear`]. It is zero if nobody says it.
    pub fn owner(self, owner: u32) -> Self {
        Mark { owner, ..self }
    }

    fn raw(&self) -> sys::blk_decoration_options {
        let mut raw = sys::blk_decoration_options::new();
        raw.marks = if self.grows { sys::BLK_MARK_END_AFTER } else { sys::BLK_MARK_START_AFTER };
        raw.start = self.range.start as u64;
        raw.end = self.range.end as u64;
        raw.decoration.look = self.look;
        raw.decoration.paint = self.paint;
        raw.decoration.flags = self.flags;
        raw.decoration.owner = self.owner;
        raw
    }
}

/// Which one it is, of the document that gave it.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct MarkId {
    index: u32,
    age: u32,
}

/// The document is still used, by an editor, a view or a snapshot, and here it is again.
pub struct StillUsed(pub Document);

impl fmt::Debug for StillUsed {
    fn fmt(&self, to: &mut fmt::Formatter<'_>) -> fmt::Result {
        to.write_str("StillUsed")
    }
}

impl fmt::Display for StillUsed {
    fn fmt(&self, to: &mut fmt::Formatter<'_>) -> fmt::Result {
        to.write_str("an editor, a view or a snapshot still uses the document")
    }
}

impl std::error::Error for StillUsed {}

/// A text and its undo, with its colours, its brackets and its marks. All its places are bytes.
///
/// Its editors keep it alive, so it can be dropped at any moment.
pub struct Document {
    pub(crate) inner: Rc<DocumentInner>,
}

impl Document {
    /// A text without a language.
    pub fn new(text: &str) -> Result<Self> {
        Self::open(text, Language::PLAIN)
    }

    /// The text of a file. What is not UTF-8 becomes U+FFFD, and
    /// [`replaced_invalid`](Self::replaced_invalid) says so. A byte order mark and the line endings
    /// are kept for [`to_bytes`](Self::to_bytes).
    pub fn open(text: impl AsRef<[u8]>, language: Language) -> Result<Self> {
        Self::with_limits(text, language, Limits::default())
    }

    pub fn with_limits(text: impl AsRef<[u8]>, language: Language, limits: Limits) -> Result<Self> {
        let text = text.as_ref();
        let bytes = text.len() as u64;
        let breaks = text.iter().filter(|&&byte| byte == b'\n' || byte == b'\r').count();
        let lines = u64::from(limits.lines).max(breaks as u64 + 1);
        let edits_max = (lines + lines / 4).clamp(16_384, 1 << 28) as u32;
        let room = if limits.room > 0 { limits.room as u64 } else { (bytes / 4).max(MIB) };
        let mut options = sys::blk_document_options::new();
        options.allocator = ALLOCATOR;
        options.text = text.as_ptr();
        options.text_bytes = bytes;
        options.text_bytes_max = bytes.saturating_add(room);
        options.undo_steps_max = 4 * edits_max;
        options.edits_max = 2 * limits.cursors + 64;
        options.anchors_max = 8 * limits.cursors + 1024;
        let mut raw = ptr::null_mut();
        // SAFETY: the text lives until it returns, and is copied.
        let mut result = unsafe { sys::blk_document_create(&options, &mut raw) };
        let replaced_invalid = result == sys::BLK_INVALID;
        if replaced_invalid {
            options.flags = sys::BLK_DOCUMENT_REPLACES_INVALID;
            // SAFETY: the same.
            result = unsafe { sys::blk_document_create(&options, &mut raw) };
        }
        check(result)?;
        let inner = DocumentInner {
            raw: Arc::new(RawDocument(raw)),
            colours: Cell::new(ptr::null_mut()),
            brackets: Cell::new(ptr::null_mut()),
            indents: Cell::new(ptr::null_mut()),
            marks: Cell::new(ptr::null_mut()),
            language: Cell::new(language),
            editors: RefCell::new(Vec::new()),
            cursors_max: limits.cursors,
            edits_max,
            room: Cell::new(room),
            replaced_invalid,
        };
        // If one fails, dropping `inner` takes back the ones before.
        inner.parts_open(options.text_bytes_max, limits.marks)?;
        Ok(Document { inner: Rc::new(inner) })
    }

    pub(crate) fn share(&self) -> Document {
        Document { inner: Rc::clone(&self.inner) }
    }

    /// Gives its memory back now, or says that something still uses it. Nobody has to call it: a
    /// document that is only dropped goes with the last thing that uses it.
    pub fn close(self) -> Result<(), StillUsed> {
        if Rc::strong_count(&self.inner) > 1 || Arc::strong_count(&self.inner.raw) > 1 {
            return Err(StillUsed(self));
        }
        Ok(())
    }

    // Reading -------------------------------------------------------------------------------------

    /// All the text, copied. For a long one, or for another thread, there is
    /// [`snapshot`](Self::snapshot).
    pub fn text(&self) -> String {
        self.inner.read(|text| text.read(0..text.end().byte)).unwrap_or_default()
    }

    /// A part of it, copied.
    pub fn text_in(&self, range: Range<usize>) -> Result<String> {
        self.inner.read(|text| text.read(range))
    }

    /// A line without its line break, copied.
    pub fn line(&self, line: usize) -> Option<String> {
        self.inner.read(|text| text.read(text.line(line)?).ok())
    }

    /// The bytes of a line, without its line break.
    pub fn line_range(&self, line: usize) -> Option<Range<usize>> {
        self.inner.read(|text| text.line(line))
    }

    /// Bytes.
    pub fn len(&self) -> usize {
        self.inner.read(|text| text.end().byte)
    }

    pub fn is_empty(&self) -> bool {
        self.len() == 0
    }

    /// One at least.
    pub fn lines_count(&self) -> usize {
        self.inner.read(|text| text.end().line + 1)
    }

    pub fn place(&self, byte: usize) -> Result<Place> {
        self.inner.read(|text| text.place(byte))
    }

    pub fn position_of(&self, byte: usize, encoding: Encoding) -> Result<Position> {
        self.inner.read(|text| text.position_of(byte, encoding))
    }

    /// It always gives a place: the end of the line if the column is too long, and the end of the
    /// text if there is no such line.
    pub fn byte_of(&self, position: Position, encoding: Encoding) -> Result<usize> {
        self.inner.read(|text| text.byte_of(position, encoding))
    }

    /// Where a text is, from the start to the end.
    pub fn search(&self, pattern: &str, how: Search) -> Result<Vec<Range<usize>>> {
        self.inner.read(|text| text.search(pattern, how))
    }

    /// The text as it is now, for another thread or for later.
    pub fn snapshot(&self) -> Result<Snapshot> {
        Snapshot::take(&self.inner.raw)
    }

    /// The bytes of its file, with the line endings and the byte order mark that it had.
    pub fn to_bytes(&self) -> Result<Vec<u8>> {
        let info = self.inner.info();
        self.inner.read(|text| text.save(info.newline, info.has_mark != 0))
    }

    /// It goes up with each change.
    pub fn version(&self) -> u64 {
        self.inner.info().version
    }

    /// The same number is the same text, also after undo. An app keeps the one of the file, to know
    /// if there is something to save.
    pub fn content(&self) -> u32 {
        self.inner.info().content
    }

    pub fn can_undo(&self) -> bool {
        self.inner.info().can_undo != 0
    }

    pub fn can_redo(&self) -> bool {
        self.inner.info().can_redo != 0
    }

    /// The file had something that was not UTF-8, which is lost if it is saved.
    pub fn replaced_invalid(&self) -> bool {
        self.inner.replaced_invalid
    }

    pub fn newline(&self) -> Newline {
        if self.inner.info().newline == sys::BLK_NEWLINE_CRLF {
            Newline::Crlf
        } else {
            Newline::Lf
        }
    }

    pub fn language(&self) -> Language {
        self.inner.language.get()
    }

    /// What the last command, undo or redo changed.
    pub fn changes(&self) -> Vec<Change> {
        let raw = self.inner.raw.0;
        // SAFETY: with no room it only counts, and then there is room for all of them.
        let changes = unsafe {
            let count = sys::blk_document_changes(raw, ptr::null_mut(), 0);
            let mut changes = vec![sys::blk_change::default(); count as usize];
            sys::blk_document_changes(raw, changes.as_mut_ptr(), count);
            changes
        };
        let change = |change: sys::blk_change| Change {
            start: Place::of(change.start),
            end_old: Place::of(change.end_old),
            end_new: Place::of(change.end_new),
        };
        changes.into_iter().map(change).collect()
    }

    // Changing ------------------------------------------------------------------------------------

    /// Another text for some bytes. Undo does not bring the cursors back:
    /// [`Editor::edit_all`](crate::Editor::edit_all) does.
    pub fn edit(&self, range: Range<usize>, text: &str) -> Result<bool> {
        self.edit_all(&[Edit { range, text }])
    }

    /// Several at once, in order and without two over the same bytes. All the places are the ones of
    /// before, and all of it is one step of undo.
    pub fn edit_all(&self, edits: &[Edit<'_>]) -> Result<bool> {
        self.inner.edit(&raw_edits(edits))
    }

    /// `false` if there is nothing to undo. [`Do::Undo`](crate::Do::Undo) of an editor also brings
    /// its cursors back.
    pub fn undo(&self) -> Result<bool> {
        // SAFETY: the document is alive.
        done(unsafe { sys::blk_document_undo(self.inner.raw.0, ptr::null_mut()) })
    }

    pub fn redo(&self) -> Result<bool> {
        // SAFETY: the document is alive.
        done(unsafe { sys::blk_document_redo(self.inner.raw.0, ptr::null_mut()) })
    }

    /// It can be undone.
    pub fn set_newline(&self, newline: Newline) -> Result<bool> {
        let number = match newline {
            Newline::Lf => sys::BLK_NEWLINE_LF,
            Newline::Crlf => sys::BLK_NEWLINE_CRLF,
        };
        // SAFETY: the document is alive.
        done(unsafe { sys::blk_document_newline_set(self.inner.raw.0, number, 0, ptr::null_mut()) })
    }

    /// For the document and for all its editors.
    pub fn set_language(&self, language: Language) -> Result<()> {
        let (inner, all) = (&self.inner, language::all());
        // SAFETY: all of them are alive, and the languages live until the end.
        unsafe {
            check(sys::blk_document_colours_language_set(inner.colours.get(), language.0))?;
            check(sys::blk_document_indents_language_set(inner.indents.get(), language.0))?;
            for editor in inner.editors() {
                check(sys::blk_editor_language_set(editor.raw, all, language.0))?;
            }
        }
        inner.language.set(language);
        Ok(())
    }

    // Marks ---------------------------------------------------------------------------------------

    /// Puts a mark, which the views of the document paint.
    pub fn mark(&self, mark: &Mark) -> Result<MarkId> {
        let mut added = sys::blk_mark::default();
        // SAFETY: the marks live as long as the document.
        check(unsafe {
            sys::blk_decorations_add(self.inner.marks.get(), &mark.raw(), &mut added)
        })?;
        Ok(MarkId { index: added.index, age: added.age })
    }

    /// Where it is now, or `None` if it was removed.
    pub fn mark_range(&self, mark: MarkId) -> Option<Range<usize>> {
        let mut found = sys::blk_decoration_options::new();
        // SAFETY: the marks live as long as the document, and one that is not there is an answer.
        check(unsafe { sys::blk_decorations_get(self.inner.marks.get(), mark.raw(), &mut found) })
            .ok()?;
        Some(found.start as usize..found.end as usize)
    }

    /// `false` if it was not there.
    pub fn unmark(&self, mark: MarkId) -> bool {
        // SAFETY: the same.
        let result = unsafe { sys::blk_decorations_remove(self.inner.marks.get(), mark.raw()) };
        result == sys::BLK_OK
    }

    /// Removes the ones of an [owner](Mark::owner).
    pub fn marks_clear(&self, owner: u32) {
        // SAFETY: the same.
        unsafe { sys::blk_decorations_clear(self.inner.marks.get(), owner) };
    }

    /// For the functions of [`crate::sys`] that this crate does not have. Whoever uses it does not
    /// destroy it, nor leaves in it something that lives longer.
    pub fn as_ptr(&self) -> *mut sys::blk_document {
        self.inner.raw.0
    }
}

impl MarkId {
    fn raw(self) -> sys::blk_mark {
        sys::blk_mark { index: self.index, age: self.age }
    }
}

impl fmt::Debug for Document {
    fn fmt(&self, to: &mut fmt::Formatter<'_>) -> fmt::Result {
        to.debug_struct("Document")
            .field("len", &self.len())
            .field("version", &self.version())
            .field("language", &self.language())
            .finish_non_exhaustive()
    }
}

impl DocumentInner {
    fn parts_open(&self, bytes_max: u64, marks_max: u32) -> Result<()> {
        let languages = language::all();
        let language = self.language.get().0;
        let lines = self.read(|text| text.end().line as u64 + 1);
        let lines_max = (bytes_max / 8 + 1000).max(2 * lines).min(1 << 29) as u32;
        let document = self.raw.0;
        let mut colours = sys::blk_document_colours_options::new();
        colours.lines_max = lines_max;
        colours.language = language;
        colours.allocator = ALLOCATOR;
        colours.languages = languages;
        colours.document = document;
        // SAFETY: the document and the languages are alive, and the document lives longer.
        unsafe {
            let mut raw = ptr::null_mut();
            check(sys::blk_document_colours_create(&colours, &mut raw))?;
            self.colours.set(raw);
            let mut brackets = sys::blk_document_brackets_options::new();
            brackets.allocator = ALLOCATOR;
            brackets.colours = raw;
            brackets.languages = languages;
            brackets.document = document;
            let mut raw = ptr::null_mut();
            check(sys::blk_document_brackets_create(&brackets, &mut raw))?;
            self.brackets.set(raw);
            let mut indents = sys::blk_document_indents_options::new();
            indents.lines_max = lines_max;
            indents.language = language;
            indents.allocator = ALLOCATOR;
            indents.document = document;
            indents.languages = languages;
            let mut raw = ptr::null_mut();
            check(sys::blk_document_indents_create(&indents, &mut raw))?;
            self.indents.set(raw);
            let mut raw = ptr::null_mut();
            check(sys::blk_decorations_create(&ALLOCATOR, document, marks_max, &mut raw))?;
            self.marks.set(raw);
        }
        Ok(())
    }

    /// Nothing that changes the document can run inside of `with`, which is only of this crate.
    pub(crate) fn read<T>(&self, with: impl FnOnce(Text<'_>) -> T) -> T {
        // SAFETY: the text is valid until the next call that may change the document.
        with(unsafe { Text::new(sys::blk_document_text(self.raw.0)) })
    }

    pub(crate) fn info(&self) -> sys::blk_document_info {
        let mut info = sys::blk_document_info::new();
        // SAFETY: the document is alive.
        let result = unsafe { sys::blk_document_info_get(self.raw.0, &mut info) };
        debug_assert_eq!(result, sys::BLK_OK);
        info
    }

    pub(crate) fn editors(&self) -> Vec<Rc<EditorInner>> {
        self.editors.borrow().iter().filter_map(Weak::upgrade).collect()
    }

    // Room ----------------------------------------------------------------------------------------

    /// More memory, twice as much each time. `false` if there is none.
    pub(crate) fn grow(&self, missing: u64) -> bool {
        let reserve = |bytes| {
            // SAFETY: the document is alive, and nobody has its text now.
            unsafe { sys::blk_document_reserve(self.raw.0, bytes) == sys::BLK_OK }
        };
        let mut wanted = missing.max(self.room.get());
        if !reserve(wanted) {
            if missing == 0 || missing == wanted || !reserve(missing) {
                return false;
            }
            wanted = missing;
        }
        self.room.set(wanted.saturating_mul(2));
        true
    }

    /// Before a key has to forget the oldest undo.
    pub(crate) fn grow_ahead(&self) {
        if self.room.get() < ROOM_AHEAD_MAX {
            self.grow(0);
        }
    }

    /// More room for the colours, the brackets and the indentation, if some lines had none. Without
    /// memory they stay plain.
    pub(crate) fn widen(&self) {
        let mut colours = sys::blk_document_colours_info::new();
        let mut brackets = sys::blk_document_brackets_info::new();
        let mut indents = sys::blk_document_indents_info::new();
        // SAFETY: all of them live as long as this.
        unsafe {
            sys::blk_document_colours_info_get(self.colours.get(), &mut colours);
            sys::blk_document_brackets_info_get(self.brackets.get(), &mut brackets);
            sys::blk_document_indents_info_get(self.indents.get(), &mut indents);
        }
        if colours.is_full != 0 || brackets.is_full != 0 || indents.is_full != 0 {
            self.grow(0);
        }
    }

    fn edit(&self, edits: &[sys::blk_edit]) -> Result<bool> {
        let mut command = sys::blk_command::new();
        command.edits = edits.as_ptr();
        command.count = u32::try_from(edits.len()).map_err(|_| Error::LimitReached)?;
        let mut result = sys::BLK_LIMIT_REACHED;
        for _ in 0..ROOM_TURNS {
            let mut answer = sys::blk_answer::new();
            // SAFETY: the edits and their texts live until it returns.
            result = unsafe { sys::blk_document_edit(self.raw.0, &command, &mut answer) };
            if result == sys::BLK_OK {
                break;
            }
            // The oldest undo is only forgotten when there is a lot of it, or when more room does
            // not help.
            let forgets = command.flags & sys::BLK_COMMAND_FORGETS != 0;
            let is_short = answer.missing_bytes > 0;
            let is_ahead = is_short && (forgets || self.room.get() < ROOM_AHEAD_MAX);
            if is_ahead && self.grow(answer.missing_bytes) {
                continue;
            }
            if is_ahead && forgets {
                return Err(Error::OutOfMemory);
            }
            if forgets || (!is_short && result != sys::BLK_LIMIT_REACHED) {
                break;
            }
            command.flags = sys::BLK_COMMAND_FORGETS;
        }
        done(result)
    }
}

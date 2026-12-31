use crate::editor::EditorInner;
use crate::error::Result;
use crate::sys;
use crate::view::{BRACKET_LEVELS, LOOK_BRACKET_ALONE, LOOK_BRACKET_FIRST, LOOK_BRACKET_MATCH};
use std::fmt;
use std::ops::Range;
use std::ptr;

/// The names of the colours of a frame. The core gives them until the next frame of any view of the
/// document, and this frame may be there for longer, so they are copied. The memory is used again.
#[derive(Default)]
pub(crate) struct Names {
    /// In order: the number of each one, and where it is in `text`.
    types: Vec<(u32, Range<usize>)>,
    text: String,
}

impl Names {
    /// # Safety
    /// The frame is the last one that was made, and the colours are the ones of its document.
    pub(crate) unsafe fn fill(
        &mut self,
        colours: *const sys::blk_document_colours,
        frame: &sys::blk_frame,
    ) {
        self.types.clear();
        self.text.clear();
        // SAFETY: the frame is valid.
        for piece in unsafe { slice(frame.pieces, frame.pieces_count) } {
            let Err(at) = self.types.binary_search_by_key(&piece.token, |(token, _)| *token) else {
                continue;
            };
            let start = self.text.len();
            let mut name = ptr::null();
            let mut bytes = 0;
            // SAFETY: the name is valid until the next frame, and is copied before it.
            unsafe {
                let result =
                    sys::blk_document_colours_type(colours, piece.token, &mut name, &mut bytes);
                if piece.token != sys::BLK_PIECE_NO_TYPE && result == sys::BLK_OK {
                    self.text.push_str(&String::from_utf8_lossy(slice(name, bytes as u32)));
                }
            }
            self.types.insert(at, (piece.token, start..self.text.len()));
        }
    }

    fn get(&self, token: u32) -> &str {
        match self.types.binary_search_by_key(&token, |(token, _)| *token) {
            Ok(at) => &self.text[self.types[at].1.clone()],
            Err(_) => "",
        }
    }
}

/// # Safety
/// There are `count` of them for as long as `'a`, or `count` is zero.
unsafe fn slice<'a, T>(first: *const T, count: u32) -> &'a [T] {
    if count == 0 {
        return &[];
    }
    // SAFETY: the caller says it.
    unsafe { std::slice::from_raw_parts(first, count as usize) }
}

/// The part of `all` that starts at one and has so many. Never out of it.
fn part<T>(all: &[T], first: u32, count: u32) -> &[T] {
    let first = (first as usize).min(all.len());
    let end = first.saturating_add(count as usize).min(all.len());
    &all[first..end]
}

fn range_of(range: sys::blk_row_range) -> Range<usize> {
    range.start as usize..range.end as usize
}

/// What is on the screen, row by row. It stays as it is until it is dropped, whatever happens to the
/// text, and the view cannot be used until then.
pub struct Frame<'a> {
    raw: sys::blk_frame,
    view: *mut sys::blk_view,
    editor: &'a EditorInner,
    names: &'a Names,
}

impl<'a> Frame<'a> {
    /// # Safety
    /// `raw` is the last frame of `view`, which nobody uses or destroys during `'a`.
    pub(crate) unsafe fn new(
        raw: sys::blk_frame,
        view: *mut sys::blk_view,
        editor: &'a EditorInner,
        names: &'a Names,
    ) -> Self {
        Frame { raw, view, editor, names }
    }

    /// From the top of the screen to the bottom.
    pub fn rows(&self) -> impl ExactSizeIterator<Item = Row<'_>> + DoubleEndedIterator {
        // SAFETY: the frame is valid while this lives, as `new` asks.
        let rows = unsafe { slice(self.raw.rows, self.raw.rows_count) };
        rows.iter().enumerate().map(|(index, raw)| Row { frame: self, raw, index: index as u32 })
    }

    /// Some colours are not the right ones yet. The next frames go on with them.
    pub fn is_late(&self) -> bool {
        self.raw.is_late != 0
    }

    /// How far the screen is to the right, in pixels.
    pub fn scroll_left(&self) -> u32 {
        self.raw.scroll_left
    }

    /// Where the cursors that are on the screen are. The main one is not always the first one.
    pub fn cursors(&self) -> impl Iterator<Item = Cursor<'_>> {
        // SAFETY: the frame is valid while this lives.
        let cursors = unsafe { slice(self.raw.cursors, self.raw.cursors_count) };
        cursors.iter().filter_map(|cursor| {
            let row = self.rows().nth(cursor.row as usize)?;
            Some(Cursor { row, byte: cursor.at as usize, is_main: cursor.selection == 0 })
        })
    }
}

impl fmt::Debug for Frame<'_> {
    fn fmt(&self, to: &mut fmt::Formatter<'_>) -> fmt::Result {
        to.debug_list().entries(self.rows()).finish()
    }
}

/// A cursor in a row of a frame.
#[derive(Clone, Debug)]
pub struct Cursor<'a> {
    pub row: Row<'a>,
    /// Of the text of the row, before which it is.
    pub byte: usize,
    pub is_main: bool,
}

/// A row of a frame. Its places are bytes of its own [`text`](Self::text).
#[derive(Clone, Copy)]
pub struct Row<'a> {
    frame: &'a Frame<'a>,
    raw: &'a sys::blk_frame_row,
    index: u32,
}

/// Some letters of a row that are painted in one way.
#[derive(Clone, Copy, Debug)]
pub struct Piece<'a> {
    pub text: &'a str,
    /// Where it starts in the text of the row.
    pub start: usize,
    /// What it is, as `keyword.rust`, or an empty text. A theme looks for the longest start of it that
    /// it knows: `keyword.rust`, and then `keyword`.
    pub colour: &'a str,
    looks: &'a [u32],
}

impl<'a> Piece<'a> {
    /// The ones of the [marks](crate::Document::mark) that paint letters.
    pub fn looks(&self) -> impl Iterator<Item = u32> + 'a {
        self.looks.iter().copied().filter(|&look| look < LOOK_BRACKET_MATCH)
    }

    /// If it is a bracket, how many pairs are around it, from zero, and then again after
    /// [`BRACKET_LEVELS`](crate::BRACKET_LEVELS).
    pub fn bracket_level(&self) -> Option<u32> {
        let levels = LOOK_BRACKET_FIRST..LOOK_BRACKET_FIRST + BRACKET_LEVELS;
        let look = self.looks.iter().find(|look| levels.contains(look))?;
        Some(look - LOOK_BRACKET_FIRST)
    }

    /// It is a bracket without the other one.
    pub fn is_bracket_alone(&self) -> bool {
        self.looks.contains(&LOOK_BRACKET_ALONE)
    }
}

/// A letter as a person sees it, with all that is joined to it.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Letter {
    pub range: Range<usize>,
    /// Units from the start of the text.
    pub left: u64,
    pub right: u64,
}

impl<'a> Row<'a> {
    /// Its letters.
    pub fn text(&self) -> &'a str {
        let frame = &self.frame.raw;
        // SAFETY: the frame is valid during `'a`.
        let all = unsafe { slice(frame.text, frame.text_bytes) };
        // The core only has UTF-8, and a row never ends inside of a letter.
        std::str::from_utf8(part(all, self.raw.text, self.raw.bytes)).unwrap_or_default()
    }

    /// The letters of a part of it, or nothing if it is not one.
    fn text_of(&self, range: Range<usize>) -> &'a str {
        self.text().get(range).unwrap_or_default()
    }

    /// The line where it is, from zero.
    pub fn line(&self) -> usize {
        self.raw.line as usize
    }

    /// It is where its line starts, which is where its number goes.
    pub fn is_first_of_line(&self) -> bool {
        self.raw.row_in_line == 0
    }

    /// Pixels from the top of the screen. The first one may start above it.
    pub fn y(&self) -> i64 {
        self.raw.top as i64 - self.frame.raw.scroll_top as i64
    }

    pub fn height(&self) -> u32 {
        self.raw.height
    }

    /// The same number is a row that is painted as before, so an app keeps what it painted.
    pub fn stamp(&self) -> u64 {
        self.raw.stamp
    }

    /// All its letters, from the first one to the last one.
    pub fn pieces(&self) -> impl Iterator<Item = Piece<'a>> + 'a {
        let row = *self;
        let frame = &row.frame.raw;
        // SAFETY: the frame is valid during `'a`.
        let (pieces, looks) = unsafe {
            (slice(frame.pieces, frame.pieces_count), slice(frame.looks, frame.looks_count))
        };
        part(pieces, row.raw.pieces, row.raw.pieces_count).iter().map(move |piece| Piece {
            text: row.text_of(range_of(piece.range)),
            start: piece.range.start as usize,
            colour: row.frame.names.get(piece.token),
            looks: part(looks, piece.looks, piece.looks_count),
        })
    }

    /// What goes behind its letters: where, and the look of a [mark](crate::Document::mark) or
    /// [`LOOK_BRACKET_MATCH`]. The first ones are painted first.
    pub fn marks(&self) -> impl Iterator<Item = (Range<usize>, u32)> + 'a {
        let frame = &self.frame.raw;
        // SAFETY: the frame is valid during `'a`.
        let marks = unsafe { slice(frame.decorations, frame.decorations_count) };
        part(marks, self.raw.decorations, self.raw.decorations_count)
            .iter()
            .filter(|mark| mark.row_flags & sys::BLK_ROW_IS_HIDDEN == 0)
            .filter(|mark| mark.decoration.paint & !sys::BLK_PAINT_TEXT != 0)
            .map(|mark| (range_of(mark.range), mark.decoration.look))
    }

    /// What is selected in it. `true` if the selection goes on in the next row, so that an app paints
    /// the line break too.
    pub fn selections(&self) -> impl Iterator<Item = (Range<usize>, bool)> + 'a {
        let (frame, index) = (&self.frame.raw, self.index);
        // SAFETY: the frame is valid during `'a`.
        let all = unsafe { slice(frame.selections, frame.selections_count) };
        all.iter()
            .filter(move |one| one.row == index)
            .map(|one| (range_of(one.range), one.row_flags & sys::BLK_ROW_ENDS == 0))
    }

    /// Where each of its letters is, for what is painted by hand or in a terminal: a tab is as wide as
    /// it has to be. It reads the text as it is now, so it goes before any change.
    pub fn letters(&self) -> Result<Vec<Letter>> {
        let mut letters = Vec::new();
        let mut count = 0;
        loop {
            let (frame, row) = (self.frame, self.raw.row);
            // SAFETY: the view is alive while the frame is, and there is room for that many.
            frame.editor.measured(|| unsafe {
                let room = letters.len() as u32;
                sys::blk_view_letters(frame.view, row, 0, letters.as_mut_ptr(), room, &mut count)
            })?;
            if count as usize <= letters.len() {
                break;
            }
            letters.resize(count as usize, sys::blk_row_letter::default());
        }
        letters.truncate(count as usize);
        let letter = |raw: sys::blk_row_letter| Letter {
            range: range_of(raw.range),
            left: raw.left,
            right: raw.right,
        };
        Ok(letters.into_iter().map(letter).collect())
    }

    /// Units from the start of the text to a byte of the row, as the one of a cursor. In a terminal
    /// they are columns. As [`letters`](Self::letters), it goes before any change.
    pub fn left_of(&self, byte: usize) -> Result<u64> {
        let place = u32::try_from(byte).unwrap_or(u32::MAX);
        let range = sys::blk_row_range { start: place, end: u32::MAX };
        let mut found = sys::blk_row_box::default();
        let mut count = 0;
        // SAFETY: the view is alive while the frame is, and there is room for one.
        self.frame.editor.measured(|| unsafe {
            sys::blk_view_boxes(self.frame.view, self.raw.row, range, &mut found, 1, &mut count)
        })?;
        Ok(if count == 0 { self.raw.width } else { found.left })
    }
}

impl fmt::Debug for Row<'_> {
    fn fmt(&self, to: &mut fmt::Formatter<'_>) -> fmt::Result {
        to.debug_struct("Row").field("line", &self.line()).field("text", &self.text()).finish()
    }
}

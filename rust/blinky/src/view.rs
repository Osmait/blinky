use crate::editor::{Editor, EditorInner};
use crate::error::{check, Error, Result};
use crate::frame::{Frame, Names};
use crate::memory::ALLOCATOR;
use crate::sys;
use std::fmt;
use std::ops::Range;
use std::ptr;
use std::rc::Rc;

/// The look of the two brackets of the pair of the cursor, in [`Row::marks`](crate::Row::marks).
/// The ones of the app are below it.
pub const LOOK_BRACKET_MATCH: u32 = 0xFFFF_FF00;
pub(crate) const LOOK_BRACKET_ALONE: u32 = LOOK_BRACKET_MATCH + 1;
pub(crate) const LOOK_BRACKET_FIRST: u32 = LOOK_BRACKET_MATCH + 2;
/// How many levels of brackets have a colour of their own. After them it starts again.
pub const BRACKET_LEVELS: u32 = 6;

/// The kind of letters that something is painted with.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Font {
    Normal,
    Bold,
    Italic,
    BoldItalic,
}

impl Font {
    pub(crate) fn of(number: u32) -> Self {
        match number {
            sys::BLK_FONT_BOLD => Font::Bold,
            sys::BLK_FONT_ITALIC => Font::Italic,
            sys::BLK_FONT_BOLD_ITALIC => Font::BoldItalic,
            _ => Font::Normal,
        }
    }
}

/// How wide a letter is, in units.
pub(crate) type Measure = Box<dyn FnMut(&str, Font) -> u32>;

/// Where a line that does not fit goes on.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Wrap {
    /// In the same row: the screen moves sideways.
    Off,
    /// In the next one.
    Width,
    /// The same, at a column, or before it if it does not fit.
    Column(u32),
}

/// How large the screen and the letters are.
#[derive(Clone, Copy, Debug)]
pub struct Look {
    raw: sys::blk_view_settings,
    past_end: bool,
}

impl Look {
    fn usual() -> Self {
        let mut raw = sys::blk_view_settings::new();
        // SAFETY: `size` is there, and it only writes numbers in it.
        let result = unsafe { sys::blk_view_settings_usual(&mut raw) };
        debug_assert_eq!(result, sys::BLK_OK);
        // The ones that it colours before it says that it is late.
        raw.colour_lines = 200;
        Look { raw, past_end: true }
    }

    /// A terminal: a letter takes one cell, or two if it is wide, and all is counted in cells.
    pub fn cells(columns: u32, rows: u32) -> Self {
        let mut look = Look::usual();
        look.raw.width = columns.clamp(1, 65_535);
        look.raw.height = rows.max(1);
        look.raw.row_height = 1;
        look.raw.units = 1;
        look.raw.narrow = 1;
        look.raw.wide = 2;
        look.raw.control = 1;
        // Pixels, that here would be columns: only the ones that keep the cursor on the screen.
        look.raw.reveal_left = 0;
        look.raw.reveal_right = 1;
        look.raw.columns_after = 1;
        look
    }

    /// A window: pixels, and the width of a letter of a font where all have the same one. With another
    /// font there is [`View::measured`].
    pub fn pixels(width: u32, height: u32, row_height: u32, letter_width: f32) -> Self {
        const UNITS: u32 = 64;
        let mut look = Look::usual();
        look.raw.width = width.clamp(1, 65_535);
        look.raw.height = height.max(1);
        look.raw.row_height = row_height.max(1);
        look.raw.units = UNITS;
        // `as` stops at the ends, also for what is not a number.
        look.raw.narrow = ((letter_width * UNITS as f32).round() as u32).clamp(1, 1 << 16);
        look.raw.wide = 2 * look.raw.narrow;
        look.raw.control = look.raw.narrow;
        look
    }

    /// Another size of the screen, and the same letters.
    pub fn size(mut self, width: u32, height: u32) -> Self {
        self.raw.width = width.clamp(1, 65_535);
        self.raw.height = height.max(1);
        self
    }

    pub fn wrap(mut self, wrap: Wrap) -> Self {
        self.raw.wrap = match wrap {
            Wrap::Off => sys::BLK_WRAP_OFF,
            Wrap::Width => sys::BLK_WRAP_ON,
            Wrap::Column(column) => {
                self.raw.wrap_column = column.max(1);
                sys::BLK_WRAP_BOUNDED
            }
        };
        self
    }

    /// Rows that are kept between the cursor and the ends of the screen.
    pub fn rows_around(mut self, rows: u32) -> Self {
        self.raw.rows_around = rows;
        self
    }

    /// Whether the last line can go up to the top of the screen, as in Monaco. Without it, the screen
    /// ends where the text does.
    pub fn scrolls_past_end(mut self, scrolls: bool) -> Self {
        self.past_end = scrolls;
        self
    }

    /// The units of a pixel, which are what [`View::measured`] is asked for.
    pub fn units(&self) -> u32 {
        self.raw.units
    }

    fn settings(&self, is_measured: bool) -> sys::blk_view_settings {
        let mut raw = self.raw;
        let mut flag = |flag: u32, is_on: bool| {
            raw.flags = if is_on { raw.flags | flag } else { raw.flags & !flag };
        };
        flag(sys::BLK_VIEW_MEASURES_LETTERS, is_measured);
        flag(sys::BLK_VIEW_PAST_LAST_LINE, self.past_end);
        raw
    }

    fn is_the_same_font(&self, other: &Look) -> bool {
        let font = |look: &Look| (look.raw.units, look.raw.narrow, look.raw.wide);
        font(self) == font(other)
    }
}

/// Where [`View::reveal`] leaves what it shows.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Reveal {
    /// The screen moves as little as it can.
    #[default]
    Nearest,
    Center,
    /// In the middle, if it was not on the screen.
    CenterIfOutside,
    Top,
    Bottom,
}

/// What is under a point of the screen, for the commands of the mouse
/// ([`Command::at`](crate::Command::at)).
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Hit {
    /// The closest byte of the text.
    pub place: usize,
    pub line: usize,
    /// It is after the last letter of its row.
    pub is_past_row: bool,
    /// It is below the last row.
    pub is_past_end: bool,
    pub(crate) aside: u32,
    pub(crate) visible: u32,
}

/// A place of the text in the screen, in pixels from its top left corner, or in cells. It may be
/// outside of it.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Spot {
    pub x: i64,
    pub y: i64,
    pub height: u32,
}

/// How much there is, and what part of it is on the screen.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Extent {
    pub width: u32,
    /// Until [`Editor::rest`] ends, it is a guess for the lines that nobody saw.
    pub height: u64,
    pub scroll_left: u32,
    pub scroll_top: u64,
    /// Whole rows that fit in the screen.
    pub rows_seen: u32,
}

/// The rows of an editor that are on the screen. It draws nothing: [`frame`](Self::frame) says what
/// goes in each one.
///
/// It keeps its editor alive, and an editor has one at most.
pub struct View {
    raw: *mut sys::blk_view,
    editor: Rc<EditorInner>,
    look: Look,
    is_measured: bool,
    names: Names,
}

impl View {
    /// Where all the letters are as wide as each other, or twice, as in a terminal.
    pub fn new(editor: &Editor, look: Look) -> Result<Self> {
        Self::make(editor, look, None)
    }

    /// With the width of each letter, for any font. `measure` is asked once for each one, which may be
    /// several `char` that are seen as one, and answers how many [units](Look::units) it takes.
    /// While it runs it cannot use this editor nor this view: it would be [`Error::NeedsWidths`].
    ///
    /// ```
    /// use blinky::{Document, Editor, Look, View};
    ///
    /// let editor = Editor::new(&Document::new("iiiWWW")?)?;
    /// let look = Look::pixels(800, 600, 20, 8.0);
    /// let units = look.units();
    /// let width = move |letter: &str, _font| units * if letter == "i" { 4 } else { 12 };
    /// let mut view = View::measured(&editor, look, width)?;
    /// assert_eq!(view.spot(4)?.x, 3 * 4 + 12);
    /// # Ok::<(), blinky::Error>(())
    /// ```
    pub fn measured(
        editor: &Editor,
        look: Look,
        measure: impl FnMut(&str, Font) -> u32 + 'static,
    ) -> Result<Self> {
        Self::make(editor, look, Some(Box::new(measure)))
    }

    fn make(editor: &Editor, look: Look, measure: Option<Measure>) -> Result<Self> {
        let editor = Rc::clone(&editor.inner);
        if !editor.view.get().is_null() {
            return Err(Error::Busy);
        }
        let settings = look.settings(measure.is_some());
        let mut options = sys::blk_view_options::new();
        options.allocator = ALLOCATOR;
        options.editor = editor.raw;
        options.settings = &settings;
        let mut raw = ptr::null_mut();
        // SAFETY: the editor lives longer, because the view keeps it.
        check(unsafe { sys::blk_view_create(&options, &mut raw) })?;
        let is_measured = measure.is_some();
        editor.view.set(raw);
        editor.measure.set(measure);
        let view = View { raw, editor, look, is_measured, names: Names::default() };
        let marks = view.editor.document.inner.marks.get();
        let mut brackets = sys::blk_bracket_looks::new();
        brackets.shows = sys::BLK_BRACKETS_SHOW_ALWAYS;
        brackets.r#match.look = LOOK_BRACKET_MATCH;
        brackets.r#match.paint = sys::BLK_PAINT_BACK;
        brackets.look_first = LOOK_BRACKET_FIRST;
        brackets.looks_count = BRACKET_LEVELS;
        brackets.look_unexpected = LOOK_BRACKET_ALONE;
        // SAFETY: the marks live as long as the document, which the editor keeps.
        unsafe {
            check(sys::blk_view_decorations_set(raw, marks))?;
            check(sys::blk_view_brackets_set(raw, &brackets))?;
        }
        Ok(view)
    }

    /// What is on the screen now. It borrows the view: there is one frame at a time, and it stays as it
    /// is although the text changes.
    pub fn frame(&mut self) -> Result<Frame<'_>> {
        let mut raw = sys::blk_frame::new();
        let mut has_cleared = false;
        loop {
            self.editor.measured(|| {
                raw = sys::blk_frame::new();
                // SAFETY: nobody has the frame before, which borrowed the view.
                unsafe { sys::blk_view_frame(self.raw, &mut raw) }
            })?;
            if raw.widths_left_out == 0 || has_cleared {
                break;
            }
            // There was no room for more: the letters that are not on the screen any more leave
            // theirs.
            // SAFETY: the view is alive, and what the frame has is not read.
            unsafe { sys::blk_view_widths_clear(self.raw) };
            has_cleared = true;
        }
        // SAFETY: the frame is the last one, and valid until the next.
        unsafe {
            self.names.fill(self.editor.document.inner.colours.get(), &raw);
            Ok(Frame::new(raw, self.raw, &self.editor, &self.names))
        }
    }

    pub fn look(&self) -> Look {
        self.look
    }

    /// Another size of the screen, or other letters.
    pub fn set_look(&mut self, look: Look) -> Result<()> {
        let settings = look.settings(self.is_measured);
        if !self.look.is_the_same_font(&look) {
            self.font_changed();
        }
        // SAFETY: the settings are copied.
        self.editor.measured(|| unsafe { sys::blk_view_settings_set(self.raw, &settings) })?;
        self.look = look;
        Ok(())
    }

    /// Asks for the width of each letter again.
    pub fn font_changed(&mut self) {
        // SAFETY: the view is alive.
        unsafe { sys::blk_view_widths_clear(self.raw) };
    }

    // The screen ----------------------------------------------------------------------------------

    pub fn extent(&mut self) -> Result<Extent> {
        let mut info = sys::blk_view_info::new();
        // SAFETY: the view is alive.
        self.editor.measured(|| unsafe { sys::blk_view_info_get(self.raw, &mut info) })?;
        Ok(Extent {
            width: info.width,
            height: info.height,
            scroll_left: info.scroll_left,
            scroll_top: info.scroll_top,
            rows_seen: info.rows_seen,
        })
    }

    /// Moves the screen. Past the end is the end.
    pub fn scroll_to(&mut self, top: u64, left: u32) -> Result<()> {
        // SAFETY: the view is alive.
        self.editor.measured(|| unsafe { sys::blk_view_scroll_set(self.raw, top, u64::from(left)) })
    }

    /// Moves it by so many pixels, or rows in a terminal, as the wheel of a mouse.
    pub fn scroll_by(&mut self, down: i64) -> Result<()> {
        let extent = self.extent()?;
        let last = extent.height.saturating_sub(u64::from(self.look.raw.height));
        let top = extent.scroll_top.saturating_add_signed(down).min(last);
        self.scroll_to(top, extent.scroll_left)
    }

    /// Moves the screen until a part of the text is seen.
    pub fn reveal(&mut self, range: Range<usize>, how: Reveal) -> Result<()> {
        let kind = match how {
            Reveal::Nearest => sys::BLK_REVEAL_NEAREST,
            Reveal::Center => sys::BLK_REVEAL_CENTER,
            Reveal::CenterIfOutside => sys::BLK_REVEAL_CENTER_OUTSIDE,
            Reveal::Top => sys::BLK_REVEAL_TOP,
            Reveal::Bottom => sys::BLK_REVEAL_BOTTOM,
        };
        let (start, end) = (range.start as u64, range.end as u64);
        // SAFETY: the view is alive.
        self.editor.measured(|| unsafe { sys::blk_view_reveal(self.raw, start, end, kind, 0) })
    }

    /// What is under a point, from the top left corner of the text on the screen.
    pub fn hit(&mut self, x: i32, y: i32) -> Result<Hit> {
        let mut hit = sys::blk_view_hit::new();
        // SAFETY: the view is alive.
        self.editor.measured(|| unsafe { sys::blk_view_hit_get(self.raw, x, y, &mut hit) })?;
        Ok(Hit {
            place: hit.place as usize,
            line: hit.line as usize,
            is_past_row: hit.is_past_row != 0,
            is_past_end: hit.is_past_end != 0,
            aside: hit.aside,
            visible: hit.visible,
        })
    }

    /// Where a byte of the text is.
    pub fn spot(&mut self, byte: usize) -> Result<Spot> {
        let extent = self.extent()?;
        let mut found = sys::blk_view_box::new();
        // SAFETY: the view is alive.
        self.editor
            .measured(|| unsafe { sys::blk_view_box_get(self.raw, byte as u64, 0, &mut found) })?;
        Ok(Spot {
            x: i64::from(found.left) - i64::from(extent.scroll_left),
            y: found.top as i64 - extent.scroll_top as i64,
            height: found.height,
        })
    }

    /// For the functions of [`crate::sys`] that this crate does not have. Whoever uses it does not
    /// destroy it, nor leaves in it something that lives longer.
    pub fn as_ptr(&self) -> *mut sys::blk_view {
        self.raw
    }
}

impl Drop for View {
    fn drop(&mut self) {
        self.editor.view.set(ptr::null_mut());
        self.editor.measure.set(None);
        // SAFETY: it is destroyed once, before its editor, and no frame has it.
        unsafe { sys::blk_view_destroy(self.raw) };
    }
}

impl fmt::Debug for View {
    fn fmt(&self, to: &mut fmt::Formatter<'_>) -> fmt::Result {
        to.debug_struct("View").field("look", &self.look).finish_non_exhaustive()
    }
}

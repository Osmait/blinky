//! Reading a text, which is the one of a document or the one of a snapshot.
use crate::error::{check, Result};
use crate::{sys, Error};
use std::ops::Range;
use std::ptr;

/// A place, counted in every way.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Place {
    pub byte: usize,
    /// From zero.
    pub line: usize,
    /// Characters of Unicode before it, each one a `char`.
    pub chars: usize,
    /// Units of UTF-16 before it.
    pub utf16: usize,
}

impl Place {
    pub(crate) fn of(place: sys::blk_place) -> Self {
        Place {
            byte: place.byte as usize,
            line: place.line as usize,
            chars: place.point as usize,
            utf16: place.unit as usize,
        }
    }
}

/// What a column counts.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Encoding {
    Utf8,
    /// The one of Monaco, and the usual one of a language server.
    #[default]
    Utf16,
    Utf32,
}

impl Encoding {
    fn number(self) -> u32 {
        match self {
            Encoding::Utf8 => sys::BLK_ENCODING_UTF8,
            Encoding::Utf16 => sys::BLK_ENCODING_UTF16,
            Encoding::Utf32 => sys::BLK_ENCODING_UTF32,
        }
    }
}

/// A line and a column, both from zero.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Position {
    pub line: usize,
    pub column: usize,
}

/// What a search looks for.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Search {
    pub ignores_case: bool,
    pub whole_words: bool,
}

/// A text of the core for as long as `'a`, in which nobody changes it.
#[derive(Clone, Copy)]
pub(crate) struct Text<'a> {
    raw: *const sys::blk_text,
    lives: std::marker::PhantomData<&'a sys::blk_text>,
}

impl<'a> Text<'a> {
    /// # Safety
    /// It is the text of a document or of a snapshot, and stays valid and the same during `'a`.
    pub(crate) unsafe fn new(raw: *const sys::blk_text) -> Self {
        Text { raw, lives: std::marker::PhantomData }
    }

    pub(crate) fn end(self) -> Place {
        // SAFETY: of all of these, the text is valid, as `new` asks.
        Place::of(unsafe { sys::blk_text_end(self.raw) })
    }

    pub(crate) fn place(self, byte: usize) -> Result<Place> {
        let mut place = sys::blk_place::default();
        // SAFETY: the text is valid.
        check(unsafe { sys::blk_text_place(self.raw, byte as u64, &mut place) })?;
        Ok(Place::of(place))
    }

    pub(crate) fn line(self, line: usize) -> Option<Range<usize>> {
        let (mut start, mut end) = (0, 0);
        // SAFETY: the text is valid.
        let result = unsafe { sys::blk_text_line(self.raw, line as u64, &mut start, &mut end) };
        check(result).ok().map(|()| start as usize..end as usize)
    }

    pub(crate) fn chunk(self, byte: usize) -> &'a [u8] {
        let mut letters = ptr::null();
        let mut bytes = 0;
        // SAFETY: the letters are valid as long as the text.
        unsafe {
            let result = sys::blk_text_chunk(self.raw, byte as u64, &mut letters, &mut bytes);
            if check(result).is_err() || bytes == 0 {
                return &[];
            }
            std::slice::from_raw_parts(letters, bytes as usize)
        }
    }

    pub(crate) fn read(self, range: Range<usize>) -> Result<String> {
        if range.start > range.end {
            return Err(Error::Invalid);
        }
        self.place(range.start)?;
        self.place(range.end)?;
        let mut copied = Vec::with_capacity(range.len());
        while copied.len() < range.len() {
            let chunk = self.chunk(range.start + copied.len());
            if chunk.is_empty() {
                return Err(Error::Invalid);
            }
            let missing = range.len() - copied.len();
            copied.extend_from_slice(&chunk[..chunk.len().min(missing)]);
        }
        String::from_utf8(copied).map_err(|_| Error::Invalid)
    }

    pub(crate) fn position_of(self, byte: usize, encoding: Encoding) -> Result<Position> {
        let mut position = sys::blk_position::default();
        // SAFETY: the text is valid.
        check(unsafe {
            sys::blk_text_position_of(self.raw, byte as u64, encoding.number(), &mut position)
        })?;
        Ok(Position { line: position.line as usize, column: position.column as usize })
    }

    pub(crate) fn byte_of(self, position: Position, encoding: Encoding) -> Result<usize> {
        let position =
            sys::blk_position { line: position.line as u64, column: position.column as u64 };
        let mut byte = 0;
        // SAFETY: the text is valid.
        check(unsafe {
            sys::blk_text_position_find(self.raw, position, encoding.number(), &mut byte)
        })?;
        Ok(byte as usize)
    }

    pub(crate) fn save(self, newline: u32, has_mark: bool) -> Result<Vec<u8>> {
        let mut save = sys::blk_save::new();
        save.newline = newline;
        save.flags = if has_mark { sys::BLK_SAVE_MARK } else { 0 };
        let mut file = Vec::with_capacity(self.end().byte + 4);
        let mut part = [0; 4096];
        loop {
            let mut written = 0;
            // SAFETY: the text is valid, and there is room for what it says.
            check(unsafe {
                let room = part.len() as u64;
                sys::blk_text_save(self.raw, &mut save, part.as_mut_ptr(), room, &mut written)
            })?;
            if written == 0 {
                return Ok(file);
            }
            file.extend_from_slice(&part[..written as usize]);
        }
    }

    pub(crate) fn search(self, pattern: &str, how: Search) -> Result<Vec<Range<usize>>> {
        // As `wordSeparators` of Monaco.
        const SEPARATORS: &str = "`~!@#$%^&*()-=+[{]}\\|;:'\",.<>/?";
        let mut options = sys::blk_search_options::new();
        options.flags = if how.ignores_case { sys::BLK_SEARCH_IGNORES_CASE } else { 0 };
        options.pattern = pattern.as_ptr();
        options.pattern_bytes = pattern.len() as u64;
        if how.whole_words {
            options.separators = SEPARATORS.as_ptr();
            options.separators_bytes = SEPARATORS.len() as u64;
        }
        options.end = self.end().byte as u64;
        let mut search = sys::blk_search::default();
        let mut found = Vec::new();
        // SAFETY: the text, the pattern and the options live until this returns.
        unsafe {
            check(sys::blk_search_open(self.raw, &options, &mut search))?;
            loop {
                let mut place = sys::blk_match::default();
                match sys::blk_search_next(&mut search, 1 << 20, &mut place) {
                    sys::BLK_SEARCH_FOUND => {
                        found.push(place.start as usize..place.end as usize);
                    }
                    sys::BLK_SEARCH_MORE => {}
                    _ => return Ok(found),
                }
            }
        }
    }
}

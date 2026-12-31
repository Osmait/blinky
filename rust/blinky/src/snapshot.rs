use crate::document::RawDocument;
use crate::error::{check, Result};
use crate::sys;
use crate::text::{Encoding, Place, Position, Search, Text};
use std::fmt;
use std::ops::Range;
use std::ptr;
use std::sync::Arc;

/// The text of a document as it was in one moment. Taking one costs the same for any size, because
/// nothing is copied, and any thread reads it while somebody types.
///
/// A document has 16 of them at most. While one is alive, what it has cannot be used again, so it
/// is not something to keep.
pub struct Snapshot {
    raw: *mut sys::blk_snapshot,
    // After the snapshot, in this order, the memory where it is.
    _document: Arc<RawDocument>,
}

// SAFETY: the header says that any thread reads its text and releases it.
unsafe impl Send for Snapshot {}
// SAFETY: its text does not change, and nothing of what it has does either.
unsafe impl Sync for Snapshot {}

impl Snapshot {
    pub(crate) fn take(document: &Arc<RawDocument>) -> Result<Self> {
        let mut raw = ptr::null_mut();
        // SAFETY: this is the thread of the document, which is alive.
        check(unsafe { sys::blk_snapshot_take(document.0, &mut raw) })?;
        Ok(Snapshot { raw, _document: Arc::clone(document) })
    }

    fn read(&self) -> Text<'_> {
        // SAFETY: the text is valid until the snapshot is released, and nobody changes it.
        unsafe { Text::new(sys::blk_snapshot_text(self.raw)) }
    }

    /// All of it, copied.
    pub fn text(&self) -> String {
        self.read().read(0..self.len()).unwrap_or_default()
    }

    /// A part of it, copied. The places are bytes.
    pub fn text_in(&self, range: Range<usize>) -> Result<String> {
        self.read().read(range)
    }

    /// The text where it is, without copying it, in parts of any size. One may end inside of a
    /// letter.
    pub fn chunks(&self) -> impl Iterator<Item = &[u8]> {
        let mut byte = 0;
        std::iter::from_fn(move || {
            let chunk = self.read().chunk(byte);
            byte += chunk.len();
            (!chunk.is_empty()).then_some(chunk)
        })
    }

    /// Bytes.
    pub fn len(&self) -> usize {
        self.read().end().byte
    }

    pub fn is_empty(&self) -> bool {
        self.len() == 0
    }

    pub fn lines_count(&self) -> usize {
        self.read().end().line + 1
    }

    /// The bytes of a line, without its line break.
    pub fn line_range(&self, line: usize) -> Option<Range<usize>> {
        self.read().line(line)
    }

    pub fn place(&self, byte: usize) -> Result<Place> {
        self.read().place(byte)
    }

    pub fn position_of(&self, byte: usize, encoding: Encoding) -> Result<Position> {
        self.read().position_of(byte, encoding)
    }

    /// It always gives a place: the end of the line if the column is too long, and the end of the
    /// text if there is no such line.
    pub fn byte_of(&self, position: Position, encoding: Encoding) -> Result<usize> {
        self.read().byte_of(position, encoding)
    }

    pub fn search(&self, pattern: &str, how: Search) -> Result<Vec<Range<usize>>> {
        self.read().search(pattern, how)
    }

    /// For the functions of [`crate::sys`] that this crate does not have.
    pub fn as_ptr(&self) -> *mut sys::blk_snapshot {
        self.raw
    }
}

impl Drop for Snapshot {
    fn drop(&mut self) {
        // SAFETY: it is released once, from any thread, and its document is still there.
        unsafe { sys::blk_snapshot_release(self.raw) };
    }
}

impl fmt::Debug for Snapshot {
    fn fmt(&self, to: &mut fmt::Formatter<'_>) -> fmt::Result {
        to.debug_struct("Snapshot").field("len", &self.len()).finish_non_exhaustive()
    }
}

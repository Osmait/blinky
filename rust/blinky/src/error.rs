use crate::sys;
use std::ffi::CStr;
use std::fmt;

/// Why something was not done. Unless a function says something else, nothing changed.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
#[non_exhaustive]
pub enum Error {
    /// A limit that was given when the object was made is full, as the one of the cursors.
    LimitReached,
    /// A place outside of the text or inside of a letter, or something else that is a mistake of
    /// the app.
    Invalid,
    /// There would be room without the oldest [`Snapshot`](crate::Snapshot).
    SnapshotHoldsMemory,
    /// The system gave no memory.
    OutOfMemory,
    /// Something else is in the middle, or has the place: an editor has one view at most.
    Busy,
    /// A letter has no width: what measures them is running, or it answered nothing.
    NeedsWidths,
    /// This version does not have it.
    Unsupported,
    /// Another result of the core, by its number.
    Other(i32),
}

impl Error {
    fn of(code: sys::blk_result) -> Self {
        match code {
            sys::BLK_LIMIT_REACHED => Error::LimitReached,
            sys::BLK_INVALID => Error::Invalid,
            sys::BLK_SNAPSHOT_HOLDS_MEMORY => Error::SnapshotHoldsMemory,
            sys::BLK_OUT_OF_MEMORY => Error::OutOfMemory,
            sys::BLK_BUSY => Error::Busy,
            sys::BLK_NEEDS_WIDTHS => Error::NeedsWidths,
            sys::BLK_UNSUPPORTED => Error::Unsupported,
            code => Error::Other(code),
        }
    }
}

impl fmt::Display for Error {
    fn fmt(&self, to: &mut fmt::Formatter<'_>) -> fmt::Result {
        let text = match self {
            Error::LimitReached => "a limit is full",
            Error::Invalid => "a place or a value is not right",
            Error::SnapshotHoldsMemory => "a snapshot holds the memory that it needs",
            Error::OutOfMemory => "there is no memory",
            Error::Busy => "something else is using it",
            Error::NeedsWidths => "a letter has no width",
            Error::Unsupported => "this version does not have it",
            Error::Other(code) => {
                // SAFETY: it answers a text of the library for any number, and it is never NULL.
                let name = unsafe { CStr::from_ptr(sys::blk_result_name(*code)) };
                return write!(to, "{} ({code})", name.to_string_lossy());
            }
        };
        to.write_str(text)
    }
}

impl std::error::Error for Error {}

/// What nearly everything answers.
pub type Result<T, E = Error> = std::result::Result<T, E>;

pub(crate) fn check(code: sys::blk_result) -> Result<()> {
    if code == sys::BLK_OK {
        Ok(())
    } else {
        Err(Error::of(code))
    }
}

/// `false` if there was nothing to do, which is not an error.
pub(crate) fn done(code: sys::blk_result) -> Result<bool> {
    if code == sys::BLK_NOTHING_TO_DO {
        Ok(false)
    } else {
        check(code).map(|()| true)
    }
}

//! The core of a code editor that behaves like Monaco, the one of VS Code: cursors, undo, colours, folds, lines that wrap. It draws nothing and
//! reads no keys. The app says what somebody typed, and gets what goes in each row.
//!
//! ```
//! use blinky::{Do, Document, Editor, Look, View};
//!
//! let document = Document::new("  milk")?;
//! let mut editor = Editor::new(&document)?;
//! let mut view = View::new(&editor, Look::cells(80, 24))?;
//!
//! editor.run(Do::LineEnd)?;
//! editor.type_text("\n")?; // Enter, which keeps the indentation.
//! editor.type_text("eggs")?;
//!
//! let rows: Vec<_> = view.frame()?.rows().map(|row| row.text().to_string()).collect();
//! assert_eq!(rows, ["  milk", "  eggs"]);
//! # Ok::<(), blinky::Error>(())
//! ```
//!
//! With `lang-rust`, or any other language as a feature, [`Piece::colour`] says what each piece of a row is. The
//! [guide](https://osmait.github.io/blinky/) has a whole program.
//!
//! What this crate does not have is in [`sys`], with the pointer that [`Document::as_ptr`] and the ones like it give.
#![doc(test(attr(deny(warnings))))]
#![deny(unsafe_op_in_unsafe_fn)]
#![warn(missing_debug_implementations)]

pub use blinky_sys as sys;

mod command;
#[rustfmt::skip]
mod commands;
mod document;
mod editor;
mod error;
mod failure;
mod frame;
mod language;
mod memory;
mod snapshot;
mod text;
mod view;

pub use command::{Case, Command, Comment, Words};
pub use commands::Do;
pub use document::{Change, Document, Edit, Limits, Mark, MarkId, Newline, StillUsed};
pub use editor::{Copied, Editor, Selection, Settings};
pub use error::{Error, Result};
pub use failure::{on_failure, Failure};
pub use frame::{Cursor, Frame, Letter, Piece, Row};
pub use language::Language;
pub use snapshot::Snapshot;
pub use text::{Encoding, Place, Position, Search};
pub use view::{
    Extent, Font, Hit, Look, Reveal, Spot, View, Wrap, BRACKET_LEVELS, LOOK_BRACKET_MATCH,
};

/// The code of the readme is run too.
#[cfg(doctest)]
#[doc = include_str!("../README.md")]
struct Readme;

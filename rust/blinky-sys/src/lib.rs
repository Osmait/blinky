//! The raw declarations of [Blinky](https://github.com/Osmait/blinky), the core of a code editor, and its library in C, which this crate
//! compiles. The crate `blinky` is over this one and is safe: here everything is as in the headers, whose comments say how long each pointer lives.
//!
//! A tool writes the declarations from the headers, with their names. A struct that starts with `size` is made with `new`, which fills it, and the
//! rest is zero:
//!
//! ```
//! use blinky_sys as sys;
//!
//! let info = sys::blk_document_info::new();
//! assert_eq!(info.size as usize, size_of::<sys::blk_document_info>());
//! assert_eq!(unsafe { sys::blk_version() }, sys::BLK_VERSION);
//! ```
//!
//! A language is the feature `lang-` and its name, as `lang-rust`, and `all-languages` is all of them. The modules are `vim`, `lsp`, `together`
//! and `large`. What nobody asks for is not compiled.
#![no_std]
#![allow(non_camel_case_types)]

extern crate alloc;

/// What the declarations use.
#[doc(hidden)]
pub mod prelude {
    pub use core::ffi::{c_char, c_void};
    pub use core::marker::{PhantomData, PhantomPinned};
    pub use core::mem::{offset_of, size_of, zeroed};

    /// What nobody outside of the library sees: it stays where it is, and in its thread.
    pub type Alone = PhantomData<(*mut u8, PhantomPinned)>;

    /// The name of a struct, its size, and the place of each field.
    pub type Layout = (&'static str, usize, &'static [(&'static str, usize)]);

    /// A struct of the header that starts with its `size`.
    macro_rules! sized {
        ($name:ident) => {
            impl $name {
                /// With its `size`, and the rest zero, which is always the usual thing.
                pub const fn new() -> Self {
                    // SAFETY: it only has numbers, pointers and functions that may not be there.
                    let mut made: Self = unsafe { zeroed() };
                    made.size = size_of::<Self>() as u32;
                    made
                }
            }
            impl Default for $name {
                fn default() -> Self {
                    Self::new()
                }
            }
        };
    }

    /// A struct that never grows.
    macro_rules! plain {
        ($name:ident) => {
            impl Default for $name {
                fn default() -> Self {
                    // SAFETY: it only has numbers, pointers and functions that may not be there.
                    unsafe { zeroed() }
                }
            }
        };
    }
    pub(crate) use {plain, sized};

    #[cfg(any(feature = "vim", feature = "lsp", feature = "together", feature = "large"))]
    pub use crate::core::*;
}

// As the tool writes it, from headers whose comments are for C.
#[allow(clippy::all, clippy::pedantic)]
#[rustfmt::skip]
mod core;
pub use self::core::*;

#[rustfmt::skip]
mod grammars;
pub use grammars::*;

macro_rules! module {
    ($name:ident, $feature:literal) => {
        #[cfg(feature = $feature)]
                                                        #[allow(clippy::all, clippy::pedantic)]
                                                        #[rustfmt::skip]
        pub mod $name;
    };
}
module!(large, "large");
module!(lsp, "lsp");
module!(together, "together");
module!(vim, "vim");

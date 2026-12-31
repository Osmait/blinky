use crate::error::check;
use crate::memory::ALLOCATOR;
use crate::sys;
use std::fmt;
use std::ptr;
use std::sync::OnceLock;

/// All the languages that were compiled. They never change, so there is one for the program, which
/// is made the first time and stays until the end.
struct Languages(*const sys::blk_languages);

// SAFETY: the header says that every thread can use the same one, and nobody changes it.
unsafe impl Send for Languages {}
// SAFETY: the same.
unsafe impl Sync for Languages {}

/// NULL, which is no language at all, if there are none, or no memory for them.
pub(crate) fn all() -> *const sys::blk_languages {
    static ALL: OnceLock<Languages> = OnceLock::new();
    let make = || {
        let grammars = sys::grammars();
        let mut made = ptr::null_mut();
        if !grammars.is_empty() {
            // SAFETY: the grammars are data that never changes, and only used until it returns.
            let result = unsafe {
                let count = grammars.len() as u32;
                sys::blk_languages_create(&ALLOCATOR, grammars.as_ptr(), count, &mut made)
            };
            if check(result).is_err() {
                made = ptr::null_mut();
            }
        }
        Languages(made)
    };
    ALL.get_or_init(make).0
}

/// A language that was compiled, or none of them. Each one is a feature of this crate, `lang-` and
/// its name.
#[derive(Clone, Copy, PartialEq, Eq, Hash)]
pub struct Language(pub(crate) u32);

impl Language {
    /// A text without a language: no colours, and no bracket that brings the other one.
    pub const PLAIN: Language = Language(sys::BLK_LANGUAGE_UNKNOWN);

    /// By its id, as `cpp`, one of its other names, as `C++`, or its type, as `text/css`. `None` if
    /// there is none, or if its feature is not on.
    pub fn find(name: &str) -> Option<Language> {
        let languages = all();
        if languages.is_null() {
            return None;
        }
        let mut found = 0;
        // SAFETY: the languages live until the end, and the name until it returns.
        let result = unsafe {
            sys::blk_language_find(languages, name.as_ptr(), name.len() as u64, &mut found)
        };
        check(result).ok().map(|()| Language(found))
    }

    /// The language of a file, by its name, and then by its first line, as `#!/bin/sh`.
    pub fn of_file(path: &str, text: &str) -> Option<Language> {
        let languages = all();
        if languages.is_null() {
            return None;
        }
        let line = text.lines().next().unwrap_or_default();
        let mut lexer = ptr::null_mut();
        let mut found = 0;
        // SAFETY: the texts live until each call returns, and the lexer is destroyed once.
        let result = unsafe {
            check(sys::blk_lexer_create(&ALLOCATOR, languages, &mut lexer)).ok()?;
            let result = sys::blk_lexer_language_of_file(
                lexer,
                path.as_ptr(),
                path.len() as u64,
                line.as_ptr(),
                line.len() as u64,
                &mut found,
            );
            sys::blk_lexer_destroy(lexer);
            result
        };
        check(result).ok().map(|()| Language(found))
    }

    /// Its id, as `rust`, or `plaintext` if there is none.
    pub fn name(self) -> &'static str {
        let languages = all();
        let mut name = ptr::null();
        let mut bytes = 0;
        if languages.is_null() || self == Language::PLAIN {
            return "plaintext";
        }
        // SAFETY: the name is valid as long as the languages, which live until the end.
        unsafe {
            if check(sys::blk_language_name(languages, self.0, &mut name, &mut bytes)).is_err() {
                return "plaintext";
            }
            std::str::from_utf8(std::slice::from_raw_parts(name, bytes as usize))
                .unwrap_or("plaintext")
        }
    }
}

impl Default for Language {
    fn default() -> Self {
        Language::PLAIN
    }
}

impl fmt::Debug for Language {
    fn fmt(&self, to: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(to, "Language({})", self.name())
    }
}

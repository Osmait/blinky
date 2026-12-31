use crate::commands::Do;
use crate::sys;
use crate::view::Hit;

/// What words are, for [`Do::WordLeft`] and the ones beside it.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Words {
    Start,
    StartFast,
    End,
    Accessible,
    /// Each part of `aWordAsThis`.
    Part,
}

/// What [`Do::Case`] writes.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Case {
    Upper,
    Lower,
    Title,
    Snake,
    Camel,
    Pascal,
    Kebab,
}

/// What [`Do::LineComment`] does.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Comment {
    Toggle,
    Add,
    Remove,
}

/// A command with how it goes: `Command::new(Do::Right).selecting().count(3)`. A [`Do`] alone is one
/// too.
#[derive(Clone, Copy, Debug)]
pub struct Command<'a> {
    pub(crate) raw: sys::blk_editor_command,
    pub(crate) text: &'a str,
    pub(crate) texts: &'a [&'a str],
}

impl From<Do> for Command<'_> {
    fn from(kind: Do) -> Self {
        Command::new(kind)
    }
}

impl<'a> Command<'a> {
    pub fn new(kind: Do) -> Self {
        let mut raw = sys::blk_editor_command::new();
        raw.kind = kind as u32;
        Command { raw, text: "", texts: &[] }
    }

    /// Some of `BLK_HOW_...` of [`crate::sys`], for the ones that have no name here.
    pub fn how(mut self, flags: u32) -> Self {
        self.raw.flags |= flags;
        self
    }

    /// It selects as it moves, as with Shift.
    pub fn selecting(self) -> Self {
        self.how(sys::BLK_HOW_SELECTING)
    }

    /// It comes from the keyboard, so Enter, brackets and quotes do more.
    pub fn from_keyboard(self) -> Self {
        self.how(sys::BLK_HOW_KEYBOARD)
    }

    /// Up and down go by pages.
    pub fn by_pages(self) -> Self {
        self.how(sys::BLK_HOW_PAGED)
    }

    /// Lines go down, or are sorted from the last one to the first one.
    pub fn down(self) -> Self {
        self.how(sys::BLK_HOW_DOWN)
    }

    /// How many letters or lines. One, if nobody says it.
    pub fn count(mut self, count: u32) -> Self {
        self.raw.count = count;
        self
    }

    /// What is written, for [`Do::Type`] and [`Do::Paste`].
    pub fn text(mut self, text: &'a str) -> Self {
        self.text = text;
        self
    }

    /// The text of each cursor, for [`Do::Paste`].
    pub fn texts(mut self, texts: &'a [&'a str]) -> Self {
        self.texts = texts;
        self
    }

    /// A place of the text, for the commands of the mouse.
    pub fn place(mut self, byte: usize) -> Self {
        self.raw.place = byte as u64;
        self
    }

    /// What is under the mouse, for the same commands.
    pub fn at(mut self, hit: &Hit) -> Self {
        self.raw.place = hit.place as u64;
        self.raw.aside = hit.aside;
        self.raw.visible = hit.visible;
        self
    }

    pub fn words(mut self, words: Words) -> Self {
        self.raw.way = match words {
            Words::Start => sys::BLK_WORD_START,
            Words::StartFast => sys::BLK_WORD_START_FAST,
            Words::End => sys::BLK_WORD_END,
            Words::Accessible => sys::BLK_WORD_ACCESSIBLE,
            Words::Part => sys::BLK_WORD_PART,
        };
        self
    }

    pub fn case(mut self, case: Case) -> Self {
        self.raw.way = match case {
            Case::Upper => sys::BLK_CASE_UPPER,
            Case::Lower => sys::BLK_CASE_LOWER,
            Case::Title => sys::BLK_CASE_TITLE,
            Case::Snake => sys::BLK_CASE_SNAKE,
            Case::Camel => sys::BLK_CASE_CAMEL,
            Case::Pascal => sys::BLK_CASE_PASCAL,
            Case::Kebab => sys::BLK_CASE_KEBAB,
        };
        self
    }

    pub fn comment(mut self, comment: Comment) -> Self {
        self.raw.way = match comment {
            Comment::Toggle => sys::BLK_COMMENT_TOGGLE,
            Comment::Add => sys::BLK_COMMENT_ADD,
            Comment::Remove => sys::BLK_COMMENT_REMOVE,
        };
        self
    }
}

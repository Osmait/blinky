# Phase 4: tree-sitter and Monarch

Where the colours of `blinky_treesitter` and the ones of Monarch, which are the ones of Monaco, do not agree about what is a
comment and what is a string: the table that G4.1 of `PLAN.md` asks for. How long tree-sitter takes after a key is not
here yet, because it needs a computer that does nothing else.

`treesitter_bench LANGUAGE 0 FILE 0` compares them letter by letter, without the blanks. Each text is the first MiB of real
code of many projects, one file after another. The queries are the ones of `modules/treesitter/queries`.

| Language | Letters | They differ in | Of them |
| --- | --- | --- | --- |
| JSON | 874,992 | 0 | |
| Go | 801,149 | 0 | |
| Rust | 863,310 | 122 | 0.014% |
| TypeScript | 912,313 | 154 | 0.017% |
| C++ | 781,263 | 1,448 | 0.19% |
| C | 817,540 | 3,571 | 0.44% |
| Python | 729,914 | 8,338 | 1.1% |
| Zig | 751,461 | 11,474 | 1.5% |
| JavaScript | 935,452 | 190,948 | 20% |

Why, from the most to the least:

| Where | tree-sitter | Monarch |
| --- | --- | --- |
| JavaScript: lines of more than 20,000 letters, as a source map in a comment. They are nearly all of the 20% | Has their colours | Leaves them without colours, as Monaco |
| Zig: a name as `@"const"` | The part in quotes is a string | It is a name |
| Python: after an `f'''` of several lines, which the grammar of Monaco does not close well | Right | Takes the code for a string, and the strings for code. In this text, for 190 lines |
| Python: what is inside of `{}` in an `f'...'` | Code | Partly a string |
| Python, Rust: the letter before the quote in `r'...'`, `b"..."` | Part of the string | Code |
| C and C++: the quotes or the `<>` of an `#include` | A string | Code. What is inside is a string for both |
| C and C++: strings and comments in a `#define`, a `#pragma` or an `#error` | Code: its tree has nothing inside of them | Strings and comments |
| C and C++: `'a'` | A character is not a string for its query, but a number | A string |
| JavaScript and TypeScript: the `/` and the flags of a regular expression | Code | A string |
| TypeScript: a `$` in a template without `{` | A string | Code |
| Rust: `' '` and `'\u{301}'` | A string | Code |

So neither of them is always right. In C, a file with many macros keeps better colours with Monarch, and in Python with
long `f'''`, with tree-sitter.

## What this table found

The first time JSON and Zig did not agree either, and it was our fault:

- The colours of a text come in answers of 64 KiB, and a token that ended or went on where one answer ends was lost. Now an
  answer for tokens with `BLK_GIVEN_KEEPS_LINES` changes only the letters of its part.
- The query of Zig did not load, because of a word of Neovim that was left in it. Now a test loads the ten queries.

# 0007: The header is comfortable from other languages

- Status: accepted on December 19, 2026
- Plan: E5, D6, D8, D9, "Rules of the API" in section 4
- Code: `e5/` in the branch `phase-0`

## Context

gpuzi is written in Zig, another app in Rust, and the web needs WASM. The rules of the API were written before anybody used
them. E5 asked whether one header works for all of them before phase 1 makes it public.

## What was done

A header with the shape of the real one, over the text of E2, and the same small program in C, Zig 0.17.1, Rust, and
JavaScript with the WASM module. The program gives its own allocator, reads a snapshot in another thread while it
types (in the same one in JavaScript), draws rows and answers when widths are missing, fills the document, reserves
more, undoes, and destroys everything.

## Results

- **The four programs print the same**, byte by byte.
- The WASM module takes 60 KB and has **no imports**.
- The header compiles as C11 and as C++11 with gcc, and as C11 and C++20 with clang and `-Weverything`.
- The C program passes ASan, UBSan and TSan. Typing calls the allocator 0 times, and in the end nothing is alive.
- The library needs five functions of memory from the platform: `memchr`, `memcmp`, `memcpy`, `memmove` and `memset`.
  gcc also adds `__stack_chk_fail`, because this system turns it on.

| Language | What was written by hand |
| --- | --- |
| C | Nothing |
| Zig | Nothing: it reads the header. Ten lines turn results into errors, so `try` works |
| Rust | 45 lines of declarations, compared with the JSON when it starts. Generating them needs `bindgen` or a script |
| JavaScript | 5 lines that read the JSON, and an allocator inside of the module |

## Decision

The rules of the API stay as they are, with these changes:

1. **Results are `int32_t` and numbers with `#define`.** An `enum` has the size that the compiler wants, and in Rust a
   number that is not in the list is undefined behaviour. `src/base/result.h` uses an `enum` today, and the public
   header needs the other form.
2. **The JSON keeps the fields of a struct apart, and says the type of each one.** In the first version the size of a
   struct and its field `size` had the same key, so one was lost, and JavaScript needed its own list of types.
3. **The allocator receives the size and the alignment also when it releases.** Zig and Rust need both.
4. **The WASM module brings its allocator**, with two functions for the app to get memory for its own data.

What worked and has to stay: the list of missing widths in one batch; a frame that stays the same while the text
changes, which in Rust is a normal borrow of the view; and destroying a document that answers `BLK_BUSY`. In Rust that
last one cannot be a `Drop`, because it can be refused, so a wrapper has to offer a function.

## What it does not say

- The colours and the rows of the example are not the ones of Monarch and of E1. Only the shape of the header is tried.
- The handler of failures is in the header, but no program made the core fail.
- Nothing was tried with the LSP, nor with a job that runs in another thread and publishes.
- The names and the prefix are still to be decided (O2), and they have to be before the first public header.

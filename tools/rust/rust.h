// The headers of Blinky, written again in Rust. It only reads the C that they have, and stops at
// anything else: a declaration that was read wrong would be undefined behaviour in an app.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RUST_TEXT_BYTES_MAX (1U << 21U)
#define RUST_LINE_BYTES_MAX 4096U

/// Ends the program: there is something in a file that this tool does not know.
_Noreturn void rust_stop(const char *reason, const char *detail);

/// A file that is being written.
typedef struct rust_output {
    char text[RUST_TEXT_BYTES_MAX];
    size_t used;
} rust_output;

void rust_add(rust_output *self, const char *text);
void rust_add_bytes(rust_output *self, const char *text, size_t bytes);

/// `const uint8_t **letters` as `letters: *mut *const u8`, also a function or a list. Without a
/// name it is only the type. Up to `bytes` bytes of `text`.
void rust_add_variable(rust_output *self, const char *text, size_t bytes);
/// `(void *context, uint32_t line)` as `(context: *mut c_void, line: u32)`.
void rust_add_arguments(rust_output *self, const char *text, size_t bytes);
/// ` -> i32` before a `;`, or nothing for `void`. `text` is the type and what is after it.
void rust_add_answer(rust_output *self, const char *text, size_t bytes);
/// The name of a field or of an argument, which may be a word of Rust.
void rust_add_name(rust_output *self, const char *name, size_t bytes);
/// What a `#define` has: numbers, names, and what joins them.
void rust_add_number(rust_output *self, const char *name, const char *value);

/// All that a header declares. The commands go in `commands` too, if it is not NULL.
void rust_header(rust_output *self, rust_output *commands, const char *header);
/// After the list of commands, how to have the one of a number.
void rust_commands_end(rust_output *self);
/// The functions of the grammars, each one with its feature.
void rust_grammars(rust_output *self, const char *header);
/// The features of the languages, for the manifest of a crate. In the one of `blinky-sys` each one
/// is alone, and in the other one it asks for the one of the first.
void rust_features(rust_output *self, const char *header, bool is_sys);

// The headers of Blinky as a list of what they declare, for the tools that write it again in
// another language. It only knows the C that they have, and stops at anything else: a declaration
// that was read wrong would be a wrong read of memory in an app.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BIND_NAME_MAX 64U
#define BIND_FIELDS_MAX 48U
#define BIND_COMMENT_MAX 4096U
#define BIND_OUTPUT_MAX (1U << 21U)

/// Ends the program: there is something in a file that this tool does not know.
_Noreturn void bind_stop(const char *reason, const char *detail);

/// A field, an argument, or what a function answers, which has no name.
typedef struct bind_variable {
    char name[BIND_NAME_MAX];
    char base[BIND_NAME_MAX]; // `uint8_t` of `const uint8_t **`. Empty for a function.
    uint32_t pointers;
    uint32_t list; // How many there are, if it is a list. Zero if it is not.
} bind_variable;

typedef enum bind_kind {
    BIND_NUMBER,   // `#define NAME value`
    BIND_STRUCT,   // With `fields`.
    BIND_OPAQUE,   // A struct that only the core knows.
    BIND_ALIAS,    // `typedef int32_t blk_result;`, in `answer`.
    BIND_CALLBACK, // A type of a function of the app.
    BIND_FUNCTION,
} bind_kind;

typedef struct bind_item {
    int64_t number;
    const char *comment; // Lines that end in `\n`, without the bars. It may be empty.
    bind_kind kind;
    uint32_t fields_count;
    uint32_t header; // Which one of the ones that were read, from zero.
    char name[BIND_NAME_MAX];
    bind_variable answer;
    bind_variable fields[BIND_FIELDS_MAX]; // Or arguments.
} bind_item;

/// Adds what a header declares after the items that there are already, whose names it may use, and
/// answers how many there are. The items live until the end of the program.
uint32_t bind_read(const char *header, bind_item *items, uint32_t count, uint32_t items_max);

bool bind_is_same(const char *a, const char *b);
/// By its name, or it ends the program.
const bind_item *bind_item_of(const bind_item *items, uint32_t count, const char *name);

/// Numbers that go together, which an app says by their name.
typedef struct bind_list {
    const char *prefix;
    const char *name;
    const char *comment;
    bool is_flags;
} bind_list;

extern const bind_list bind_lists[];
extern const uint32_t bind_lists_count;
/// The name of a number in a list, or NULL if it is not of that one.
const char *bind_list_name(const bind_list *list, const bind_item *item);

/// A file that is being written.
typedef struct bind_output {
    char text[BIND_OUTPUT_MAX];
    size_t used;
} bind_output;

void bind_add(bind_output *self, const char *text);
void bind_add_bytes(bind_output *self, const char *text, size_t bytes);
void bind_add_number(bind_output *self, int64_t number);

/// `python/src/blinky/raw.py`: everything, for `ctypes`.
void bind_python_raw(bind_output *self, const bind_item *items, uint32_t count);
/// `python/src/blinky/_names.py`: the lists of numbers that an app says by their name.
void bind_python_names(bind_output *self, const bind_item *items, uint32_t count);

/// `Names.kt`: the same lists, as enums.
void bind_kotlin_names(bind_output *self, const bind_item *items, uint32_t count);
/// `Raw.kt`: the numbers and the functions, with addresses.
void bind_kotlin_raw(bind_output *self, const bind_item *items, uint32_t count);
/// `RawStructs.kt`: where each field is, by its place in the table of `raw.c`.
void bind_kotlin_structs(bind_output *self, const bind_item *items, uint32_t count);
/// `kotlin/native/raw.c`: what JNI needs for both.
void bind_kotlin_native(bind_output *self, const bind_item *items, uint32_t count);

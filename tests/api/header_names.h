// What a header says that an app gives and gets: each `blk_piece`, and each struct with a `size`,
// in the fields of the structs and in the calls. A test with a table of them reads the header, so
// what is new there and not in the table makes it fail.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define HEADER_NAME_BYTES 48U
#define HEADER_NAMES_MAX 256U

typedef struct header_name {
    char owner[HEADER_NAME_BYTES]; // The struct, or the function.
    char name[HEADER_NAME_BYTES];  // The field, or the parameter.
    char type[HEADER_NAME_BYTES];
    bool is_answer; // The library writes it: a pointer that is not `const`.
} header_name;

typedef struct header_names {
    header_name all[HEADER_NAMES_MAX];
    uint32_t count;
} header_names;

/// Reads a header of the repository, as `blinky.h`, or ends the test. A header of a module may take
/// the structs of `blinky.h` too.
void header_names_read(header_names *self, const char *header);

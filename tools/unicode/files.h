// The files of Unicode, and the headers that are written with them.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define POINTS 0x110000U
#define SPECIAL_LETTERS_MAX 3U
#define FIELDS_MAX 16U
#define TABLE_SIZE_BYTES_MAX (1U << 20U)

// One value of a property, for the code points from `first` to `last`.
typedef struct record {
    uint32_t first;
    uint32_t last;
    char fields[2][64];
} record;

typedef struct output {
    char text[TABLE_SIZE_BYTES_MAX];
    size_t length;
} output;

typedef void (*record_use)(const record *used);
typedef void (*fields_use)(char *fields[FIELDS_MAX], uint32_t count);

_Noreturn void stop(const char *reason, const char *detail);

/// The first number of the version that every file has.
const char *files_version(void);

/// Calls `use` for each line, with its first two values.
void file_visit(const char *folder, const char *name, record_use use);

/// The same for the comments that say the value of what has no line of its own, which Unicode calls
/// missing. A later one goes over the ones before it.
void missing_visit(const char *folder, const char *name, record_use use);

/// Calls `use` for each line, with everything between its `;`.
void fields_visit(const char *folder, const char *name, fields_use use);

/// Code points apart by spaces, as `0053 0073`. Answers how many.
uint32_t points_parse(const char *text, uint32_t points[SPECIAL_LETTERS_MAX]);

void output_add(output *to, const char *text);

/// Writes a header, or stops if it is only to check and the file is not the same.
void table_finish(const char *path, const output *table, bool is_check);

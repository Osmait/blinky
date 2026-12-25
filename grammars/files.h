// The tables of `files.c`, for `of_file.c`. An app does not include it.
#pragma once

#include <stdint.h>

typedef struct grammar_file {
    const char *text;
    uint32_t text_bytes;
    uint32_t is_name; // Of the whole file, and not how it ends.
    uint32_t grammar;
} grammar_file;

typedef struct grammar_inside {
    uint32_t outer;
    uint32_t inner;
} grammar_inside;

/// The languages that a first line may name.
typedef struct grammar_first_lines {
    uint32_t javascript;
    uint32_t python;
    uint32_t shell;
    uint32_t xml;
    uint32_t makefile;
} grammar_first_lines;

extern const grammar_file bk_grammar_files[];
extern const uint32_t bk_grammar_files_count;
extern const grammar_inside bk_grammar_insides[];
extern const uint32_t bk_grammar_insides_count;
extern const uint32_t bk_grammars_open[];
extern const uint32_t bk_grammars_open_count;
extern const grammar_first_lines bk_grammar_lines;

// What a language says about its text, apart from its colours: where a word is, what Enter does,
// how a line is indented, and which files it has. Each answer is the one of Monaco.
#pragma once

#include "rules/grammar.h"
#include "rules/names.h"
#include "rules/pattern_match.h"

#include <stdbool.h>
#include <stdint.h>

/// Whether one of the patterns of the language, with its number from 1 on, is somewhere in a text.
bool bk_language_matches(
    const bk_language *language, bk_pattern_room *room, uint32_t pattern, bk_name text);

/// A part of a line, in bytes.
typedef struct bk_word {
    uint32_t start;
    uint32_t end;
} bk_word;

/// What is further than so many bytes from a place says nothing about its word, as in Monaco.
#define BK_LANGUAGE_WORD_BYTES 3072U

/// The word around a place of a line, or that ends there. False if there is none. A text without a
/// language, NULL, has the usual words of Monaco.
bool bk_language_word(
    const bk_language *language, bk_pattern_room *room, bk_name line, uint32_t at, bk_word *word);

/// The first word that starts at a place of a line or after it. An empty one is none.
bool bk_language_word_next(
    const bk_language *language, bk_pattern_room *room, bk_name line, uint32_t from, bk_word *word);

/// How many bytes the first word of a text has, wherever it is, or zero if there is none.
uint32_t bk_language_first_word(const bk_language *language, bk_pattern_room *room, bk_name text);

#define BK_LINE_INDENTS_MORE 1U  // The lines after it.
#define BK_LINE_INDENTS_LESS 2U  // This one and the ones after it.
#define BK_LINE_INDENTS_NEXT 4U  // Only the next line.
#define BK_LINE_INDENTS_NEVER 8U // It stays as it is.

/// Whether a line does one of those to the indentation. The others are not looked at.
bool bk_language_indents(
    const bk_language *language, bk_pattern_room *room, bk_name line, uint32_t which);

/// What a line does to the indentation: some of those.
uint32_t bk_language_indent(const bk_language *language, bk_pattern_room *room, bk_name line);

/// How much of the indentation the editor does. Each one does what the ones before it do.
typedef enum bk_indent_level {
    BK_LEVEL_NONE,
    BK_LEVEL_KEEP, // The one of the line above.
    BK_LEVEL_BRACKETS,
    BK_LEVEL_ADVANCED, // The rules of Enter.
    BK_LEVEL_FULL,     // The rules of the indentation.
} bk_indent_level;

/// Around the place where Enter goes.
typedef struct bk_enter_text {
    bk_name previous; // The line above.
    bk_name before;
    bk_name after;
} bk_enter_text;

typedef struct bk_enter {
    bk_indent_action action;
    uint32_t append; // The name of what to write after the indentation.
    uint32_t remove; // Letters of the indentation.
} bk_enter;

/// False if the language says nothing, and then the new line has the indentation of the one above.
bool bk_language_enter(const bk_languages *languages, uint32_t language, bk_pattern_room *room,
    const bk_enter_text *text, bk_indent_level level, bk_enter *enter);

/// The language of a file, by its name and then by its first line. `BK_INDEX_NONE` if nobody knows.
uint32_t bk_languages_of_file(
    const bk_languages *languages, bk_pattern_room *room, bk_name path, bk_name first_line);

typedef enum bk_code_kind {
    BK_CODE_PLAIN,
    BK_CODE_COMMENT,
    BK_CODE_STRING,
    BK_CODE_REGEX,
} bk_code_kind;

/// What a colour is for, as `comment.doc.cpp`. `toStandardTokenType`: the first of `comment`,
/// `string`, `regex` or `regexp` that is a whole word of its name.
bk_code_kind bk_code_kind_of(bk_name type);

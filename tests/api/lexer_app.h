// An app that has its own lexer, and gives what it finds to an editor and to the brackets of a
// document (`blk_code_tokens`). Its lexer is the one of `blk_lexer_line`, so what the commands and
// the brackets do has to be the same as with `blk_document_colours`.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include <stdbool.h>
#include <stdint.h>

#define LEXER_APP_TEXT_MAX 16384U
#define LEXER_APP_INSERTED_MAX 256U

/// The tokens of each line of a text.
typedef struct lexer_app_lines {
    blk_code_token tokens[LEXER_APP_TEXT_MAX];
    uint32_t line_first[LEXER_APP_TEXT_MAX + 2U];
    uint32_t lines_count;
} lexer_app_lines;

typedef struct lexer_app {
    blk_document *document;
    blk_editor *editor;
    blk_document_brackets *brackets; // Or NULL.
    blk_lexer *lexer;
    uint32_t language;
    bool is_lazy; // A line gets its tokens when a command asks for it.
    uint8_t text[LEXER_APP_TEXT_MAX + 8U];
    uint32_t text_bytes;
    uint32_t line_start[LEXER_APP_TEXT_MAX + 2U];
    uint32_t states[LEXER_APP_TEXT_MAX + 2U]; // Before each line.
    bool is_shown[LEXER_APP_TEXT_MAX + 1U];
    uint64_t version;
    bool has_version;
    lexer_app_lines all;
    lexer_app_lines before; // What the brackets have.
    uint64_t before_version;
    lexer_app_lines given;
    blk_code_inserted inserted[LEXER_APP_INSERTED_MAX];
    uint32_t inserted_count;
} lexer_app;

/// The objects are of the caller. The brackets have no colours.
void lexer_app_open(lexer_app *self, const blk_allocator *allocator, const blk_languages *languages,
    uint32_t language);

/// It takes its tokens out of the editor and of the brackets.
void lexer_app_close(lexer_app *self);

/// After any change of the text: gives the tokens of the lines, or of none if it is lazy.
void lexer_app_follow(lexer_app *self);

/// After BLK_NEEDS_TOKENS: gives what the command asked for.
void lexer_app_answer(lexer_app *self);

/// Gives the tokens of every line, also if it is lazy.
void lexer_app_show_all(lexer_app *self);

// A document that several people may share, with an editor over it: one of the desks where they
// sit.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_together.h"

#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>

#define DESK_TEXT_MAX 60000U
#define DESK_SELECTIONS_MAX 64U
#define DESK_NUMBERS 5U // That a command is made of.

typedef struct desk {
    app_memory memory;
    blk_document *document;
    blk_editor *editor;
    blk_together *together; // NULL without the module.
} desk;

/// `person` is zero without the module. Who has a text is the one who starts the session.
void desk_open(desk *self, const char *text, uint64_t person);
/// The same, and the text may not have more bytes than those.
void desk_open_with(desk *self, const char *text, uint64_t person, uint64_t text_bytes_max);
void desk_close(desk *self);

uint32_t desk_text(const desk *self, uint8_t *text);
void desk_text_is(const desk *self, const char *expected);
blk_document_info desk_info(const desk *self);
/// The start of the letter that has that byte.
uint32_t desk_letter_start(const uint8_t *text, uint32_t size, uint32_t at);

/// Some command of an editor, by some numbers at random.
blk_editor_command desk_command(const desk *self, const uint32_t numbers[DESK_NUMBERS]);
blk_result desk_does(const desk *self, uint32_t kind);
/// Types one text as a person does, letter by letter.
void desk_types(const desk *self, const char *text);

/// All that the other one has to send, and all of its steps. False if the editor is in the middle
/// of something, and what came waits.
bool desk_gets(const desk *to, const desk *from);
/// The selections of one are sent to the other one, who has the same text.
void desk_shows(const desk *from, const desk *to);
/// What this one sees of the main selection of the other one.
blk_selection desk_sees(const desk *self);
/// Goes on with what waits.
bool desk_steps(const desk *self, uint32_t work);

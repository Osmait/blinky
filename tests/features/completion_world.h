// An editor over a text, with its proposals, for the tests of what a session of them does.
//
// In the text there are comments, from `#` to the end of the line, and strings between `"`, of one
// line. `completion_world_tokens` says so, as `oracle/completion-own.test.js` does to Monaco.
#pragma once

#include "edit/editor.h"
#include "edit/tokens.h"
#include "features/completion.h"
#include "features/completion_accept.h"
#include "features/completion_list.h"
#include "features/completion_picks.h"
#include "features/completion_session.h"
#include "rules/names.h"
#include "text/app.h"
#include "text/document.h"

#include <stdbool.h>
#include <stdint.h>

#define COMPLETION_WORLD_LINES 512U
#define COMPLETION_WORLD_TOKENS 8192U
#define COMPLETION_WORLD_TEXT 65536U

typedef struct completion_world {
    bk_document *document;
    void *place;
    uint64_t bytes;
    bk_completion_picks picks;
    bk_editor editor;
    bk_completion completion;
    app_memory memory;
    uint32_t line_first[COMPLETION_WORLD_LINES + 1U];
    bk_token tokens[COMPLETION_WORLD_TOKENS];
} completion_world;

extern const bk_completion_limits completion_world_limits;

void completion_world_open(
    completion_world *self, const char *text, const bk_completion_limits *limits);
void completion_world_close(completion_world *self);

/// The tokens of the text as it is now.
void completion_world_tokens(completion_world *self);

/// Puts one cursor there, in lines and bytes from zero, and tells the proposals.
void completion_world_select(completion_world *self, uint32_t line, uint32_t column);

/// Runs a command and tells the proposals.
void completion_world_do(completion_world *self, bk_do command, bk_completion_event event);

/// Types a text, letter by letter as a person does.
void completion_world_type(completion_world *self, const char *text);

bk_name completion_world_name(const char *text);

/// The letters that open the proposals of each of `count` sources.
void completion_world_sources(completion_world *self, uint32_t count, const char *const *letters);

/// After the delay. Answers whether proposals were asked.
bool completion_world_tick(completion_world *self);

/// The answer to a request, in parts: it starts, each source gives its labels, separated by a
/// blank, or one proposal, and then it is shown.
void completion_world_start(completion_world *self);
void completion_world_give(
    completion_world *self, uint32_t source, bool is_incomplete, const char *labels);
void completion_world_propose(completion_world *self, const bk_completion_proposal *proposal);
void completion_world_show(completion_world *self);

/// All of it, with these labels from source 0.
void completion_world_answer(completion_world *self, const char *labels);

/// Accepts the one that is selected.
bk_completion_accepted completion_world_accept(completion_world *self);

/// Stops unless the text is that one, or the labels that are seen are those, with `*` before the
/// one that is selected.
void completion_world_text(const completion_world *self, const char *wanted);
void completion_world_seen(const completion_world *self, const char *wanted);

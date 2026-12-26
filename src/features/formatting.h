// When a formatter is asked, and whether its answer is still good: `FormatOnType`, `FormatOnPaste`
// and the command to format of Monaco. One for each editor. It keeps no text.
#pragma once

#include "base/units.h"
#include "features/trigger_letters.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum bk_formatting_cause {
    BK_FORMATTING_CAUSE_NONE, // Nobody is asked.
    BK_FORMATTING_CAUSE_TYPED,
    BK_FORMATTING_CAUSE_PASTED,
    BK_FORMATTING_CAUSE_ASKED,
} bk_formatting_cause;

typedef struct bk_formatting_request {
    uint32_t number; // It only goes up. The answer says it.
    bk_formatting_cause cause;
    uint32_t letter; // The one that was typed: a code point.
    bk_byte start;   // What to format. After a letter, where the cursor is.
    bk_byte end;
    bk_line line;    // Of `end`.
    bk_byte changed; // The first place that changed since, after `line`: UINT32_MAX without one.
} bk_formatting_request;

typedef struct bk_formatting {
    bk_trigger_letters letters; // `autoFormatTriggerCharacters`
    bk_formatting_request request;
    bool is_on_type;  // `formatOnType`
    bool is_on_paste; // `formatOnPaste`
} bk_formatting;

/// What a command did to the editor, after it.
typedef struct bk_formatting_change {
    uint32_t typed_last; // The last letter that the keyboard typed, or zero.
    bool is_paste;
    bool has_moved;     // A cursor is at another place.
    bool is_one_cursor; // Without more of them.
    bool has_selection; // The main one.
    bk_byte start;      // What a paste wrote.
    bk_byte end;
    bk_byte place; // Of the main cursor.
    bk_line line;
} bk_formatting_change;

/// The letters of the formatter. What was asked is dropped, as another one may have other letters.
/// False, and nothing changes, if there are too many.
bool bk_formatting_letters_set(bk_formatting *self, bk_name letters);

/// The text changed, before `bk_formatting_did`: at `start`, in `line`, or after it.
void bk_formatting_edited(bk_formatting *self, bk_line line, bk_byte start);

void bk_formatting_did(bk_formatting *self, const bk_formatting_change *change);

/// By hand.
void bk_formatting_ask(bk_formatting *self, bk_byte start, bk_byte end, bk_line line);

void bk_formatting_cancel(bk_formatting *self);

/// Whether the answer to a request can still be used, if its edits go up to `end`. It is not asked
/// again.
bool bk_formatting_answer(bk_formatting *self, uint32_t request, uint64_t end);

// When the signatures of a function are asked, seen and closed while its arguments are written:
// `ParameterHintsModel` of Monaco. One for each editor.
//
// It keeps no text: the app has the signatures, and here is only how many there are and which one
// is seen. Nobody is asked from here and there is no clock: while `is_waiting`, the app calls
// `bk_signatures_tick` after its delay, that starts again each time that `turn` changes.
#pragma once

#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

/// Of each of both lists. The language servers that we know have four at the most.
#define BK_SIGNATURES_LETTERS_MAX 64U

/// `SignatureHelpTriggerKind`, with its numbers.
typedef enum bk_signatures_cause {
    BK_SIGNATURES_CAUSE_NONE,
    BK_SIGNATURES_CAUSE_INVOKED,
    BK_SIGNATURES_CAUSE_LETTER,
    BK_SIGNATURES_CAUSE_CHANGE, // The text or the cursor, while they are seen or on their way.
} bk_signatures_cause;

typedef enum bk_signatures_mode {
    BK_SIGNATURES_IDLE,
    BK_SIGNATURES_ASKED,
    BK_SIGNATURES_OPEN,
} bk_signatures_mode;

typedef struct bk_signatures_letters {
    uint32_t points[BK_SIGNATURES_LETTERS_MAX];
    uint32_t count;
} bk_signatures_letters;

/// What the app is asked. It is the `SignatureHelpContext` of Monaco.
typedef struct bk_signatures_request {
    uint32_t number; // It only goes up. The answer says it.
    bk_signatures_cause cause;
    uint32_t letter; // With BK_SIGNATURES_CAUSE_LETTER: a code point.
    bool is_again;   // They were seen, or on their way.
} bk_signatures_request;

/// The ones that are seen. They stay while the next ones are on their way.
typedef struct bk_signatures_seen {
    uint32_t request; // The one that they answered, or zero if there are none.
    uint32_t count;
    uint32_t active; // As the app gave it: it may be past the last one.
} bk_signatures_seen;

typedef struct bk_signatures {
    bk_signatures_letters letters; // `triggerCharacters`
    bk_signatures_letters again;   // and `retriggerCharacters`.
    bk_signatures_request request;
    bk_signatures_seen seen;
    bk_signatures_mode mode;
    bk_signatures_cause next_cause; // Of the request that waits for its delay.
    uint32_t next_letter;
    uint32_t turn; // It changes each time that the delay starts again.
    bool is_waiting;
    bool is_automatic; // `parameterHints.enabled`: a letter asks for them.
    bool is_cycling;   // `parameterHints.cycle`: after the last one, the first one.
} bk_signatures;

/// What a command did to the editor.
typedef struct bk_signatures_change {
    bool has_text;       // The text is another one.
    bool has_moved;      // A cursor is at another place.
    bool is_mouse;       // Because of the mouse.
    uint32_t typed_last; // The last letter of what was typed with the keyboard, or zero.
} bk_signatures_change;

/// With the options of Monaco, and no letters.
bk_signatures bk_signatures_create(void);

/// `parameterHints`. Without `is_automatic` they are closed, and only opened by hand.
void bk_signatures_options_set(bk_signatures *self, bool is_automatic, bool is_cycling);

/// The letters of the sources. The ones that open them also ask again. They are closed, as another
/// source knows other ones. False, and nothing changes, if there are too many.
bool bk_signatures_letters_set(bk_signatures *self, bk_name letters, bk_name again);

void bk_signatures_did(bk_signatures *self, const bk_signatures_change *change);

/// The delay passed. Nothing happens if nobody waits for it.
void bk_signatures_tick(bk_signatures *self);

/// By hand, without a delay.
void bk_signatures_ask(bk_signatures *self);

void bk_signatures_cancel(bk_signatures *self);

/// Whether what the app is asked is still of use. After a key it is not, and the next one comes
/// after the delay.
bool bk_signatures_is_asked(const bk_signatures *self);

/// The answer to a request. None closes them. False if nobody waits for it any more.
bool bk_signatures_answer(bk_signatures *self, uint32_t request, uint32_t count, uint32_t active);

/// The next one, or the one before. Without `is_cycling`, after the last one they are closed. While
/// others are on their way nothing happens, as in Monaco.
void bk_signatures_next(bk_signatures *self);
void bk_signatures_previous(bk_signatures *self);

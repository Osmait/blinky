// The last answers about brackets that nothing opens, kept while the text changes. Reading all the
// text for each pair that closes costs the square of the text when a command closes one in each
// line. So an edit that cannot change the answers only moves them:
//
// - What went had no brackets.
// - What was written since the last question, looked at when somebody asks or when an edit goes
//   somewhere else, closes all the brackets that it opens, each with its own.
//
// Any other edit forgets them, and the next question reads the text. It only serves a text without
// colours whose brackets are signs: there, a bracket is one for the letters of its own alone.
#pragma once

#include "rules/grammar.h"
#include "text/document.h"
#include "text/followers.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_BRACKETS_KEPT_MAX 4U        // Kinds that open: `(`, `[`, `{`, and another one.
#define BK_BRACKETS_KEPT_BYTES 256U    // What is written in one place before it is looked at.
#define BK_BRACKETS_KEPT_CHANGES 1024U // Without a question between them.

/// Where the last closing bracket is that nothing opens and that could close one kind, so that a
/// command with many cursors reads the text once. It is good while neither the text nor its tokens
/// change. Zero before the first question.
typedef struct bk_brackets_last {
    uint64_t start;
    uint32_t kind;
    bool is_known;
    bool is_there;
} bk_brackets_last;

/// Some bytes of the text of now.
typedef struct bk_kept_range {
    uint64_t start;
    uint64_t end;
} bk_kept_range;

typedef struct bk_brackets_kept {
    bk_follower_own own; // In the document, while `document` is not NULL.
    bk_document *document;
    const bk_languages *languages;
    uint32_t language; // `BK_INDEX_NONE` for one that is not served.
    uint32_t line_bytes_max;
    bk_brackets_last last[BK_BRACKETS_KEPT_MAX];
    uint32_t count;
    uint32_t next;         // The one that goes when there is no room.
    uint32_t changes;      // Since the last question.
    uint32_t depth;        // Of the stack, at most, when the text was read.
    uint32_t depth_more;   // At most, of what was written since then.
    bk_kept_range written; // Where all of that is.
    bk_kept_range fresh;   // What nobody looked at yet. Empty for none.
} bk_brackets_kept;

/// From now on it hears the changes of a document, until `bk_brackets_kept_leave`. It has to stay
/// where it is. It may be called again.
void bk_brackets_kept_follow(bk_brackets_kept *kept, bk_document *document);
void bk_brackets_kept_leave(bk_brackets_kept *kept);

/// The language of the text, with nothing kept.
void bk_brackets_kept_language(
    bk_brackets_kept *kept, const bk_languages *languages, uint32_t language);

/// The answer about a kind, or one that is not known.
bk_brackets_last bk_brackets_kept_find(
    bk_brackets_kept *kept, const bk_reader *reader, uint32_t kind);

/// Keeps what somebody read in the text of now. `depth` is how deep its stack was.
void bk_brackets_kept_add(bk_brackets_kept *kept, const bk_brackets_last *last, uint32_t depth);

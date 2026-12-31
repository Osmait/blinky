// Finer colours for small files, with tree-sitter. It is a library of its own, and an app that does
// not link it pays nothing. Everything here may still change: it needs `BLK_UNSTABLE`.
//
// tree-sitter asks for memory when it wants. Here it only gets the block of its document, and when
// that is full its colours are lost and the text never is. The colours go to a `blk_given`, over
// the ones of the core.
//
// The thread of the writer, the one that changes the document, calls everything of a
// `blk_ts_parse` but `blk_ts_parse_run`, which is for any thread. Each function says whether
// another thread may be inside of `blk_ts_parse_run` with the same `blk_ts_parse` meanwhile.
#ifndef BLINKY_TREESITTER_H
#define BLINKY_TREESITTER_H

#include "blinky.h"

#ifdef BLK_UNSTABLE

#ifdef __cplusplus
extern "C" {
#endif

// The grammars. Each one is a library too, so an app has only the ones that it links.
typedef struct blk_ts_grammar blk_ts_grammar;
// From any thread, also while others run.
const blk_ts_grammar *blk_ts_grammar_c(void);
const blk_ts_grammar *blk_ts_grammar_cpp(void);
const blk_ts_grammar *blk_ts_grammar_go(void);
const blk_ts_grammar *blk_ts_grammar_javascript(void);
const blk_ts_grammar *blk_ts_grammar_json(void);
const blk_ts_grammar *blk_ts_grammar_python(void);
const blk_ts_grammar *blk_ts_grammar_rust(void);
const blk_ts_grammar *blk_ts_grammar_tsx(void);
const blk_ts_grammar *blk_ts_grammar_typescript(void);
const blk_ts_grammar *blk_ts_grammar_zig(void);

// The number of the app for a name of the query, such as `function.method`, or BLK_PIECE_NO_TYPE.
// Then it is asked again for `function`, and without any the letters have what is around them.
typedef uint32_t (*blk_ts_value)(void *context, const char *name, uint32_t name_bytes);

typedef struct blk_ts_language_options {
    uint32_t size;        // sizeof(blk_ts_language_options)
    uint32_t query_bytes; // Of `query`.
    const blk_ts_grammar *grammar;
    // Of colours. Of two patterns for the same letters, the last one counts. A condition over a
    // capture that repeats, as `(comment)+ @doc`, has to hold for each one of its nodes. After an
    // edit it is looked at again in all the lines of each match that has the edit, or that is
    // beside it. What the edit left out of a match may keep its colour until its own line changes.
    // A pattern has 100,000 steps for each node. If it needs more, as over a very long comment,
    // neither `#match?` nor `#not-match?` holds.
    const char *query;
    blk_ts_value value_of; // Only while it is created.
    void *context;
} blk_ts_language_options;

// A grammar with its query. Nobody changes it, so every document of the language shares it.
typedef struct blk_ts_language blk_ts_language;

// **Allocates**, once, 9 MiB. BLK_INVALID if the query is wrong, and `*error_byte` says where.
// BLK_UNSUPPORTED if it asks for something that this does not know. BLK_LIMIT_REACHED if it does
// not fit. Any thread, also while others run with other languages.
blk_result blk_ts_language_create(const blk_allocator *allocator,
    const blk_ts_language_options *options, blk_ts_language **language, uint32_t *error_byte);

// After every parse that uses it is destroyed, so nobody runs with it. Before, it stops the
// program.
void blk_ts_language_destroy(blk_ts_language *language);

// None of these may be zero.
typedef struct blk_ts_parse_options {
    uint32_t size; // sizeof(blk_ts_parse_options)
    // For tree-sitter, from 1 KiB to 4 GiB less 65 bytes. With 64 MiB, files of some 2 MiB fit.
    uint32_t block_bytes;
    uint32_t stack_bytes; // That it may use of the thread: 256 KiB is good. It needs 32 KiB more.
    uint32_t tokens_max;  // In one answer.
    // For the largest text: 200 for each KiB. Real code takes 9 to 26 of them, and a text that
    // needs more than there are has no colours at all. With 100 or less, one that is wrong and
    // never ends is taken as too long, also after it is corrected. A text never has more than 500
    // and 500 for each KiB.
    uint64_t steps_max;
} blk_ts_parse_options;

// What tree-sitter knows of one document.
typedef struct blk_ts_parse blk_ts_parse;

// **Allocates**, once, `block_bytes`, 12 bytes for each one of `tokens_max`, and 53 KiB more. The
// language lives longer. Any thread, also while others run with the same language.
blk_result blk_ts_parse_create(const blk_allocator *allocator, const blk_ts_language *language,
    const blk_ts_parse_options *options, blk_ts_parse **parse);

// While nobody runs. It releases the snapshot that it may have.
void blk_ts_parse_destroy(blk_ts_parse *parse);

// Writes down what the last command, undo or redo changed. `before` is the text that there was: a
// snapshot taken before. The thread of the writer, also while another one runs. It does not call
// tree-sitter, so it may go inside of a key. If the app forgets one, the next text is parsed from
// zero.
void blk_ts_parse_edited(blk_ts_parse *parse, blk_document *document, const blk_text *before);

// For `blk_ts_parse_begin`: the app wants it, also if the text did not fit before. It starts again
// also when nothing changed, so it is for when somebody asks, and not for a loop that goes on until
// there is nothing to do.
#define BLK_TS_ASKED 1U

// Starts with the text of now. The thread of the writer, also while another one runs. BLK_BUSY if
// the last one did not end. Without BLK_TS_ASKED in `flags`, BLK_NOTHING_TO_DO if nothing changed
// since then, and BLK_LIMIT_REACHED if the text did not fit because of its size and it is not much
// smaller.
blk_result blk_ts_parse_begin(blk_ts_parse *parse, blk_document *document, uint32_t flags);

#define BLK_TS_MORE 0U   // Call it again.
#define BLK_TS_ANSWER 1U // There is something for `blk_ts_parse_publish`. Then it goes on.
#define BLK_TS_END 2U    // Everything is painted.
#define BLK_TS_FULL 3U   // It did not fit. The colours of before stay, and follow the text.

// Goes on, for so many steps at most. Each one takes microseconds, and up to some milliseconds in a
// text with tens of thousands of open brackets. But two of them have no pause inside, and take up
// to some 20 ms for each MiB of the text: the one that ends its tree after each key, which compares
// it with the one before (from 2 to 12 ms in 1 MiB of ordinary code), and the one that reads a very
// long token, as a comment that nobody closed. So it is for another thread, or for small files.
// Any thread, one at a time, also while the writer calls the functions that say so. Before the
// first `blk_ts_parse_begin` it is BLK_TS_END. Zero steps do nothing: it says BLK_TS_MORE if there
// is something left, or else what it would say without them.
uint32_t blk_ts_parse_run(blk_ts_parse *parse, uint32_t steps);

// Gives an answer to the tokens of the document, moved through what was written meanwhile. `given`
// was created with BLK_GIVEN_KEEPS_LINES: an answer has a part of the text, and without the flag a
// comment of several lines loses its colour in the others after a key, without any error. The
// thread of the writer, also while another one runs: BLK_NOTHING_TO_DO if there is no answer. If
// there is one, as `blk_given_set`: with BLK_INVALID too much was written since the text was taken,
// its other parts are not painted, and the next `blk_ts_parse_begin` starts from zero.
blk_result blk_ts_parse_publish(blk_ts_parse *parse, blk_given *given, uint32_t *left_out);

typedef struct blk_ts_parse_info {
    uint32_t size; // sizeof(blk_ts_parse_info)
    uint32_t block_bytes_used;
    uint32_t block_bytes_peak;
    uint32_t has_tree; // 1 or 0.
} blk_ts_parse_info;

// While nobody runs.
blk_result blk_ts_parse_info_get(const blk_ts_parse *parse, blk_ts_parse_info *info);

#ifdef __cplusplus
}
#endif

#endif // BLK_UNSTABLE
#endif // BLINKY_TREESITTER_H

// What any difference of two texts has to be, whatever they are.
#pragma once

#include "base/arena.h"
#include "features/diff.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// A difference with its memory, for many pairs of texts.
typedef struct diff_room {
    void *memory;
    uint64_t size_bytes;
    bk_arena arena;
    bk_diff diff;
} diff_room;

diff_room diff_room_open(const bk_diff_limits *limits);
void diff_room_close(diff_room *room);

/// Two texts, and what changed between them. They end in zero, and have none inside.
typedef struct diff_pair {
    const char *texts[BK_DIFF_SIDES];
    bk_reader readers[BK_DIFF_SIDES];
    bk_diff_options options;
} diff_pair;

/// Runs it with so much work in each call, and checks that the answer can be true: with what
/// changed, the first text is the second one, everything is in order, and no letter is cut.
bk_diff_result diff_run(diff_room *room, const diff_pair *pair, uint32_t work);

/// Only the checks, for an answer that somebody else made.
void diff_check(const diff_pair *pair, const bk_diff_result *result);

/// Two texts of a test, in documents of their own.
typedef struct diff_texts {
    app_memory *memory;
    bk_document *documents[BK_DIFF_SIDES];
    diff_pair pair;
} diff_texts;

diff_texts diff_texts_open(const char *original, const char *modified);
void diff_texts_close(diff_texts *texts);

/// Ends the test if an answer is not the one that is written: `0-1:0-2{0-1:0-3 1-1:4-5}` is a
/// change of lines with two parts, in bytes, and `=0-3:4-7{...}` a move with its changes.
#define DIFF_CHECK(result, written)                                                                \
    diff_written_check((result), (written), __FILE__, (uint32_t)__LINE__)
void diff_written_check(
    const bk_diff_result *result, const char *written, const char *file, uint32_t line);

/// Ends the test if two answers are not the same. The first one is in another memory.
void diff_same_check(const bk_diff_result *first, const bk_diff_result *second);

/// An answer that is not in the memory of the room, to run another one there.
typedef struct diff_copied {
    void *memory; // Of `diff_copy_close`.
    bk_diff_result result;
} diff_copied;

diff_copied diff_copy(const bk_diff_result *result);
void diff_copy_close(diff_copied *copy);

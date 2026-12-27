// Whether a line keeps its colours when some bytes are taken out of it, without reading it again:
// only from a place before them, up to where the line with them and the line without them go on in
// the same way. A command that cuts a line for each cursor does not read all of it each time.
#pragma once

#include "blinky.h"

#include "rules/lexer.h"
#include "rules/lexer_line.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_LEXER_MARKS_MAX 512U
#define BK_LEXER_NEAR_MAX 40U

/// Places of a line, from its start to its end, and the ones around a cut.
typedef struct bk_lexer_marks {
    bk_lexer_place items[BK_LEXER_MARKS_MAX];
    bk_lexer_place near[2][BK_LEXER_NEAR_MAX]; // With the bytes, and without them.
    uint32_t count;
    uint64_t steps_spare; // At least so many are left at the end of the line.
} bk_lexer_marks;

/// A line that is cut again and again, and the state before it. The tokens are only room.
typedef struct bk_lexer_line_cut {
    uint8_t *text;
    uint32_t size_bytes;
    uint32_t state;
    blk_token *tokens;
    uint32_t tokens_max;
} bk_lexer_line_cut;

/// Reads a whole line. False if it has no colours, and then it has no marks.
bool bk_lexer_marks_open(bk_lexer *lexer, const bk_lexer_line_cut *line, bk_lexer_marks *marks);

/// Takes the bytes from `start` to `end` out of the text of a line, and moves its marks. True if
/// each letter that is left is code, a comment, a text or a pattern as it was before, in the same
/// language, and the state after the line is the same. False if it is not so, or if to know it is
/// more work: the marks are of no use then. The marks are of no use either after the lexer forgets
/// states.
bool bk_lexer_line_keeps(
    bk_lexer *lexer, bk_lexer_line_cut *line, bk_lexer_marks *marks, uint32_t start, uint32_t end);

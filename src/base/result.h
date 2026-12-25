// The answer of every function that can fail.
#pragma once

/// Zero is success and errors are negative. A value is never used again for another meaning.
/// Ignoring one does not compile.
typedef enum bk_result {
    BK_OK = 0,
    /// A limit given when the object was created is full. Nothing changed.
    BK_LIMIT_REACHED = -1,
    /// A place outside of the text or inside a letter, or text that is not UTF-8.
    BK_INVALID = -2,
    /// There would be room without the oldest snapshot.
    BK_SNAPSHOT_HOLDS_MEMORY = -3,
    BK_NOTHING_TO_DO = -4,
    /// The allocator of the app gave nothing.
    BK_OUT_OF_MEMORY = -5,
    /// Something that depends on the object is still alive.
    BK_BUSY = -6,
    /// A command needs tokens of the text that are not ready. Nothing changed (D15).
    BK_NEEDS_TOKENS = -7,
    /// Something that this version does not have. Nothing changed.
    BK_UNSUPPORTED = -8,
    /// A command that goes by the rows of a view needs the width of some letters, which the app
    /// has. Nothing changed (D8).
    BK_NEEDS_WIDTHS = -9,
} bk_result;

/// Which limit refused a command, as BLK_FULL_ of the app.
typedef enum bk_limit {
    BK_LIMIT_NONE,
    BK_LIMIT_FIXED, // Nobody can make it larger.
    BK_LIMIT_TEXT,
    BK_LIMIT_UNDO_STEPS,
    BK_LIMIT_ANCHORS,
    BK_LIMIT_EDITS,
    BK_LIMIT_EDITS_TEXT,
    BK_LIMIT_LINE,
    BK_LIMIT_SORT_LINES,
    BK_LIMIT_FIND,
    BK_LIMIT_SNIPPET_MARKERS,
    BK_LIMIT_SNIPPET_TEXT,
    BK_LIMIT_SNIPPET_EDITS,
    BK_LIMIT_OTHER_EDITS,
    BK_LIMIT_AUTHOR,
} bk_limit;

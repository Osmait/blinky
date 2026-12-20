// The answer of every function that can fail.
#pragma once

/// Zero is success and errors are negative. A value is never used again for another meaning.
/// Ignoring one does not compile.
typedef enum ed_result {
    ED_OK = 0,
    /// A limit given when the object was created is full. Nothing changed.
    ED_LIMIT_REACHED = -1,
    /// A place outside of the text or inside a letter, or text that is not UTF-8.
    ED_INVALID = -2,
    /// There would be room without the oldest snapshot.
    ED_SNAPSHOT_HOLDS_MEMORY = -3,
    ED_NOTHING_TO_DO = -4,
    /// The allocator of the app gave nothing.
    ED_OUT_OF_MEMORY = -5,
    /// Something that depends on the object is still alive.
    ED_BUSY = -6,
} ed_result;

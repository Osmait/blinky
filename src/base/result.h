// The answer of every function that can fail.
#pragma once

/// Zero is success and errors are negative. A value is never used again for another meaning.
/// Ignoring one does not compile.
typedef enum blk_result {
    BLK_OK = 0,
    /// A limit given when the object was created is full. Nothing changed.
    BLK_LIMIT_REACHED = -1,
    /// A place outside of the text or inside a letter, or text that is not UTF-8.
    BLK_INVALID = -2,
    /// There would be room without the oldest snapshot.
    BLK_SNAPSHOT_HOLDS_MEMORY = -3,
    BLK_NOTHING_TO_DO = -4,
    /// The allocator of the app gave nothing.
    BLK_OUT_OF_MEMORY = -5,
    /// Something that depends on the object is still alive.
    BLK_BUSY = -6,
} blk_result;

// The answer of every function that can fail.
#pragma once

/// Zero is success and errors are negative. A value is never used again for another meaning.
/// Ignoring one does not compile.
typedef enum ed_result {
    ED_OK = 0,
    /// A limit given when the object was created is full. Nothing changed.
    ED_LIMIT_REACHED = -1,
} ed_result;

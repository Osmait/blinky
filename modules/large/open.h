// The memory of a large file: one block with all of it but its document, which asks for its own.
#pragma once

#include "large/structs.h"

/// `options` was checked. The limits are apart, because the tests have pages of some bytes.
blk_result bk_large_open(
    const blk_large_options *options, const bk_large_limits *limits, blk_large **large);

// Reading the file through the function of the app, a page at a time, and what is learnt of each
// page the first time that it is read.
#pragma once

#include "large/count.h"
#include "large/structs.h"

#include <stdint.h>

/// How many bytes the rooms for a page have: the one for its bytes, and the one for its text.
uint32_t bk_large_raw_max(uint32_t page_bytes);
uint32_t bk_large_text_max(uint32_t page_bytes);

/// What has to be read of a page to count it.
bk_large_question bk_large_question_of(const blk_large *large, uint32_t index);

/// Writes in the table what was counted. BLK_NOTHING_TO_DO if the page is another one since the
/// question.
blk_result bk_large_learn(blk_large *large, uint32_t index, const bk_large_counted *counted);

/// Reads the bytes of a page that nobody edited, and learns it if it was not known. They are in
/// `large->raw` until the next read. BLK_LARGE_CHANGED if they are not the ones of before.
blk_result bk_large_page_read(blk_large *large, uint32_t index, blk_piece *raw);

/// The text of a page, with `\n` in each line break. It is good until the next read.
blk_result bk_large_page_text(blk_large *large, uint32_t index, blk_piece *text);

/// The first page is read before any other thing: it says whether there is a mark, and how new
/// lines are written.
blk_result bk_large_head(blk_large *large);

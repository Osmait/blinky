// What changes between the types of the app and the ones of the core.
#pragma once

#include "blinky.h"

#include "base/result.h"
#include "base/tree_nodes.h"
#include "rules/grammar.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// The numbers are the same, and this is checked when it compiles.
blk_result bk_api_result(bk_result result);

/// The same object, as each side calls it.
bk_document *bk_api_document(blk_document *document);
const bk_document *bk_api_document_const(const blk_document *document);
const bk_reader *bk_api_reader(const blk_text *text);

/// A text of the app: whole letters, and not too long to count.
bool bk_api_text_is_good(const uint8_t *text, uint64_t text_bytes);

/// The same, with only `\n`, as a document has inside: the places of its letters are counted.
bool bk_api_text_is_inside(const uint8_t *text, uint64_t text_bytes);

/// A part of a document: it does not start or end inside of a letter.
bool bk_api_range_is_good(const bk_document *document, uint64_t start, uint64_t end);

/// The edits of an app: BLK_UNSUPPORTED if one has a flag that is not of `flags`, and BLK_INVALID
/// if a place or a text is not good. It does not see if two of them overlap.
blk_result bk_api_edits_check(
    const bk_document *document, const blk_edit *edits, uint32_t count, uint32_t flags);

/// The language of a text, as an app gives it to everything that takes one: `*inside` is
/// `BK_INDEX_NONE` without `languages`, or with `BLK_LANGUAGE_UNKNOWN`. False if it is not one of
/// them.
bool bk_api_language(const blk_languages *languages, uint32_t language, uint32_t *inside);

/// The languages that an app gives, or the ones of who has none.
const bk_languages *bk_api_languages(const blk_languages *languages);

blk_place bk_api_place(const bk_tree_sums *sums);

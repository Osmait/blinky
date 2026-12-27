// The document that has a part of the file: some pages that follow one another. Each change of it
// is one edit of an ordinary document, so everything that follows the document follows it too.
#pragma once

#include "large/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// How much text a document with this window needs, with what is deleted and kept until later.
uint64_t bk_large_document_bytes(const bk_large_limits *limits);
uint32_t bk_large_shown_max(const bk_large_limits *limits);
/// How many pages there may be just after an edit, before `bk_large_window_trim`.
uint32_t bk_large_shown_room(const bk_large_limits *limits);
/// How much text an edit may leave in the window.
uint64_t bk_large_window_most(const bk_large_limits *limits);

/// Where in the document the text of a page starts. `slot` may be the count, for its end.
uint32_t bk_large_window_start(const blk_large *large, uint32_t slot);

/// Which page shown has a place, and where it starts. At the end of the text it is the last one.
uint32_t bk_large_window_slot(const blk_large *large, uint64_t place, uint32_t *start);

/// The slot of a page, or the count if it is not shown.
uint32_t bk_large_window_find(const blk_large *large, uint32_t index);

/// Changes the document, and nothing else knows it yet.
blk_result bk_large_window_edit(blk_large *large, uint32_t start, uint32_t end, blk_piece text);
/// The same for any command. If the snapshot of the module is what holds the memory that it needs,
/// it takes another one, unless there is a change that nobody has followed.
blk_result bk_large_window_command(blk_large *large, const blk_command *command);

/// The text of the document is looked at now, and the next edits are compared with it.
void bk_large_window_seen(blk_large *large);
/// Whether nobody has changed it since then.
bool bk_large_window_is_seen(const blk_large *large);

/// **Reads.** The page is in the document, alone if it was not there.
blk_result bk_large_window_show(blk_large *large, uint32_t index);

/// The text of a page that is edited or shown, without reading: it is in the document or in the
/// room of edited text. It is good until the next read.
blk_piece bk_large_window_text(blk_large *large, uint32_t index);

/// Nothing is shown, and the document is empty.
blk_result bk_large_window_empty(blk_large *large);
/// After that, all the pages with some text from one to another one, as they were. If it cannot be,
/// the next time goes on.
blk_result bk_large_window_again(blk_large *large, uint32_t first, uint32_t last);

/// The pages without text go out, and one stays at least. The document does not change.
void bk_large_window_purge(blk_large *large);

/// Only the pages from one to another stay, and `first` has to be there.
blk_result bk_large_window_only(blk_large *large, uint32_t first, uint32_t last);

/// If the window is too long after an edit, pages out of the ones from `first` to `last` leave it
/// until it is not: the ones after them, which moves no place, and then the ones before them if
/// `may_move`. If the document cannot take that now, the window stays long until the next edit.
void bk_large_window_trim(blk_large *large, uint32_t first, uint32_t last, bool may_move);

/// **Reads.** The pages from one to another are in the document, and alone if there would be no
/// room for so many bytes more. The ones between them that have no text may not be there.
blk_result bk_large_window_reach(
    blk_large *large, uint32_t first, uint32_t last, uint32_t more_bytes);

/// **Reads.** Pages enter and leave until there is enough text around a part of the document, and
/// one more if there is room. BLK_NOTHING_TO_DO if there was nothing to move. `*moved` is how many
/// bytes that part moved forward.
blk_result bk_large_window_widen(blk_large *large, uint64_t start, uint64_t end, int64_t *moved);

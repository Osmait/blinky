#include "features/hint_labels.h"

#include "base/assert.h"
#include "base/utf8.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LETTER_LONG_BYTES 4U // It has two units of UTF-16. The others have one.

// The hints of one line that were seen, and the one that is on its way.
typedef struct labels_line {
    uint64_t units; // With what was cut, as Monaco counts them.
    uint32_t line;
    uint32_t hint;
    uint64_t hint_units;
    bool is_hint_done;
} labels_line;

// The part that is the first of a hint.
static bool label_is_first(const blk_hint_label *labels, uint32_t index) {
    BK_ASSERT(labels != NULL);
    if (index == 0) return true;
    const blk_hint_label *before = &labels[index - 1U];
    BK_ASSERT(before->line <= labels[index].line);
    return before->line != labels[index].line || before->hint != labels[index].hint;
}

bool bk_hint_labels_are_good(const blk_hint_label *labels, uint32_t count) {
    BK_ASSERT(labels != NULL || count == 0);
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_hint_label *label = &labels[index];
        if (label->text.text == NULL && label->text.text_bytes > 0) return false;
        if (label->text.text_bytes > UINT16_MAX) return false;
        if (index == 0) continue;
        const blk_hint_label *before = label - 1;
        if (before->line > label->line) return false;
        if (before->line == label->line && before->hint > label->hint) return false;
    }
    return true;
}

static uint32_t units_count(blk_piece text) {
    BK_ASSERT(text.text_bytes <= UINT16_MAX);
    if (text.text_bytes == 0) return 0;
    const uint32_t units = bk_utf8_count(text.text, (uint32_t)text.text_bytes).units;
    BK_ASSERT(units <= text.text_bytes);
    return units;
}

// The bytes of the letters that fit. Half of a letter is not seen.
static uint32_t bytes_fitting(blk_piece text, uint64_t units) {
    BK_ASSERT(text.text_bytes <= UINT16_MAX);
    const uint32_t bytes = (uint32_t)text.text_bytes;
    uint32_t at = 0;
    while (at < bytes) {
        const uint32_t size = bk_utf8_letter_bytes(&text.text[at], bytes - at);
        const uint32_t more = size == LETTER_LONG_BYTES ? 2U : 1U;
        if (more > units) break;
        units -= more;
        at += size;
    }
    BK_ASSERT(at <= bytes);
    return at;
}

// Only so many units of it are seen, and the last one says that there are more.
static void label_cut(blk_hint_label *label, uint64_t units) {
    label->shown = BLK_HINT_LABEL_CUT;
    label->shown_bytes = bytes_fitting(label->text, units);
    const blk_piece part = {.text = label->text.text, .text_bytes = label->shown_bytes};
    label->shown_units = units_count(part) + 1U;
    BK_ASSERT(label->shown_units <= units + 1U);
    BK_ASSERT(label->shown_bytes <= label->text.text_bytes);
}

static void label_fit(labels_line *line, blk_hint_label *label, uint32_t units_max) {
    BK_ASSERT(line->line == label->line);
    BK_ASSERT(!line->is_hint_done);
    const uint32_t units = units_count(label->text);
    line->units += units;
    label->shown = BLK_HINT_LABEL_WHOLE;
    label->shown_bytes = (uint32_t)label->text.text_bytes;
    label->shown_units = units;
    if (units_max > 0 && line->units > units_max) {
        const uint64_t over = line->units - units_max;
        label_cut(label, over < units ? units - over : 0);
    }
    if (label->room != BLK_HINT_ROOM_ANY && line->hint_units + label->shown_units > label->room) {
        const uint64_t left = label->room > line->hint_units ? label->room - line->hint_units : 0;
        // Without room there is still the letter that says that something is there.
        label_cut(label, left == 0 ? 0 : left - 1U);
    }
    line->hint_units += label->shown_units;
    line->is_hint_done = label->shown == BLK_HINT_LABEL_CUT;
}

void bk_hint_labels_fit(blk_hint_label *labels, uint32_t count, uint32_t units_max) {
    BK_ASSERT(bk_hint_labels_are_good(labels, count));
    labels_line line = {0};
    for (uint32_t index = 0; index < count; index += 1) {
        blk_hint_label *label = &labels[index];
        if (index == 0 || label->line != line.line) {
            line = (labels_line){.line = label->line};
        }
        if (label_is_first(labels, index)) {
            line.hint = label->hint;
            line.hint_units = 0;
            line.is_hint_done = units_max > 0 && line.units > units_max;
        }
        const bool was_done = line.is_hint_done;
        label->shown = BLK_HINT_LABEL_HIDDEN;
        label->shown_bytes = 0;
        label->shown_units = 0;
        label->pad = 0;
        if (!was_done) label_fit(&line, label, units_max);
        const bool is_last = index + 1U == count || label_is_first(labels, index + 1U);
        if (!is_last || line.hint_units == 0 || label->room == BLK_HINT_ROOM_ANY) continue;
        if (line.hint_units < label->room) label->pad = label->room - (uint32_t)line.hint_units;
    }
    BK_ASSERT(count == 0 || labels[count - 1U].shown <= BLK_HINT_LABEL_CUT);
}

void bk_hint_labels_keep(
    blk_hint_label *now, uint32_t now_count, const uint32_t *had, uint32_t had_count) {
    BK_ASSERT(now != NULL || now_count == 0);
    BK_ASSERT(had != NULL || had_count == 0);
    // An app may give the room of the label of before, which may be any. Nothing was shown with it.
    const uint32_t most = BLK_HINT_ROOM_ANY - 1U;
    uint32_t hint = 0;
    uint32_t last = 0;
    for (uint32_t index = 0; index < now_count; index += 1) {
        if (label_is_first(now, index)) {
            hint += index == 0 ? 0 : 1U;
            last = index;
        }
        const uint32_t room = hint < had_count ? had[hint] : 0;
        now[index].room = room < most ? room : most;
    }
    if (now_count == 0) return;
    uint64_t room = now[last].room;
    for (uint32_t index = hint + 1U; index < had_count; index += 1) room += had[index];
    for (uint32_t index = last; index < now_count; index += 1) {
        now[index].room = room < most ? (uint32_t)room : most;
    }
    BK_ASSERT(now[last].room != BLK_HINT_ROOM_ANY);
}

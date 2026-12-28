#define BLK_UNSTABLE
#include "large/model.h"

#include "base/fold.h"
#include "base/utf8.h"
#include "blinky.h"
#include "blinky_large.h"
#include "large/source.h"
#include "large/store.h"
#include "large/structs.h"
#include "large/window.h"
#include "large/world.h"
#include "odd.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define PIECES 9U
#define STEPS 48U
#define TEXT_GROWS_MAX 24000U // An edit does not make the text longer than this.

// How all the lines of the file end, and then they do whatever is done to it.
typedef enum model_lines {
    LINES_ANY,
    LINES_BREAK,
    LINES_PAIR,
} model_lines;

typedef struct model {
    world world;
    blk_large_find *find;
    const uint8_t *actions;
    uint32_t action_count;
    uint32_t at;
    // The file as it would be saved, without its mark, and its text.
    uint8_t saved[WORLD_TEXT_MAX];
    uint32_t saved_bytes;
    uint8_t text[WORLD_TEXT_MAX];
    uint32_t text_bytes;
    // The texts of before each edit, for undo.
    uint8_t steps[STEPS][WORLD_TEXT_MAX];
    uint32_t steps_bytes[STEPS];
    uint32_t steps_count;
    uint64_t edits_saved; // When the file was the one of `world` for the last time.
    bool is_half_undone;  // A step had no room to go on, so its redo goes further than its undo.
    model_lines lines;
    bool is_shown;        // Something was, so an empty document is an empty file.
    blk_snapshot *held;   // Of the app, or NULL.
    uint32_t allocations; // Only what creates something may do more.
} model;

static uint32_t next_byte(model *self) {
    if (self->at >= self->action_count) return 0;
    const uint32_t byte = self->actions[self->at];
    self->at += 1;
    return byte;
}

static uint32_t next_number(model *self, uint32_t end) {
    const uint32_t high = next_byte(self);
    return ((high << 8U) | next_byte(self)) % end;
}

// Bytes that are no letter alone, but never the start of one: a page that is cut there would have
// one U+FFFD for each half.
static void file_write(model *self, uint32_t pieces_max) {
    static const char *const pieces[PIECES] = {"word ", "\n", "\xC3\xB1", "\xF0\x9F\x98\x80",
        "a longer piece of a line", "\r\n", "\r", "\x80", "\xFF"};
    // Some files are clean, others have `\r\n` in all of their lines, and others have anything.
    static const uint32_t kinds[4][2] = {{0, 5}, {0, 9}, {0, 7}, {0, 5}};
    const uint32_t kind = next_byte(self) % 4U;
    const uint32_t count = next_number(self, pieces_max);
    uint32_t bytes = 0;
    if (next_byte(self) % 8U == 1) {
        memcpy(self->world.file, "\xEF\xBB\xBF", 3);
        bytes = 3;
    }
    for (uint32_t index = 0; index < count; index += 1) {
        const char *piece = pieces[(index * 7U + next_byte(self)) % kinds[kind][1]];
        if (kind == 3 && piece[0] == '\n') piece = "\r\n";
        const uint32_t size = (uint32_t)strlen(piece);
        memcpy(&self->world.file[bytes], piece, size);
        bytes += size;
    }
    self->world.file_bytes = bytes;
}

static bool lines_are(const uint8_t *bytes, uint32_t count, model_lines lines) {
    for (uint32_t index = 0; index < count; index += 1) {
        const bool is_after = index > 0 && bytes[index - 1U] == '\r';
        const bool is_before = index + 1U < count && bytes[index + 1U] == '\n';
        if (lines == LINES_BREAK && bytes[index] == '\r') return false;
        if (lines == LINES_PAIR && bytes[index] == '\n' && !is_after) return false;
        if (lines == LINES_PAIR && bytes[index] == '\r' && !is_before) return false;
    }
    return true;
}

// What the first page has says how the lines of the file end, so with `\r\n` it has one there.
static model_lines lines_of(const world *own, uint32_t page_bytes) {
    if (lines_are(own->file, own->file_bytes, LINES_BREAK)) return LINES_BREAK;
    const uint32_t count = own->file_bytes < page_bytes ? own->file_bytes : page_bytes;
    const bool has_one = memchr(own->file, '\n', count) != NULL;
    const bool are_pairs = lines_are(own->file, own->file_bytes, LINES_PAIR);
    return has_one && are_pairs ? LINES_PAIR : LINES_ANY;
}

static uint32_t breaks_of(const uint8_t *text, uint32_t bytes) {
    uint32_t breaks = 0;
    for (uint32_t index = 0; index < bytes; index += 1) breaks += text[index] == '\n' ? 1U : 0U;
    return breaks;
}

static void model_check(const model *self) {
    static uint8_t shown[WORLD_TEXT_MAX];
    static uint8_t before[WORLD_TEXT_MAX];
    const blk_large_info info = world_info(&self->world);
    if (info.window_end == 0) return; // Nothing was read yet.
    TEST_CHECK(info.bytes == self->saved_bytes);
    TEST_CHECK(info.window_start <= info.window_end && info.window_end <= info.bytes);
    // The document has the text of those bytes and no other.
    const uint32_t start = world_text(self->saved, (uint32_t)info.window_start, before);
    const uint32_t bytes = world_document(&self->world, shown);
    TEST_CHECK(start + bytes <= self->text_bytes);
    TEST_CHECK(memcmp(shown, &self->text[start], bytes) == 0);
    TEST_CHECK(world_text(self->saved, (uint32_t)info.window_end, before) == start + bytes);
    if (info.counted_bytes == info.bytes) {
        TEST_CHECK(info.lines == breaks_of(self->text, self->text_bytes) + 1U);
    }
}

// An app with a snapshot lets it go if that is what has no room, and calls again. Without one it is
// never the answer: there is nothing that the app could do.
static blk_result let_go(model *self, blk_result result) {
    if (result != BLK_SNAPSHOT_HOLDS_MEMORY) return result;
    TEST_CHECK(self->held != NULL);
    blk_snapshot_release(self->held);
    self->held = NULL;
    return BLK_LARGE_WAITS;
}

static void act_hold(model *self) {
    if (self->held != NULL) {
        blk_snapshot_release(self->held);
        self->held = NULL;
        return;
    }
    TEST_CHECK(blk_snapshot_take(blk_large_document(self->world.large), &self->held) == BLK_OK);
}

// An app has what it read until the function ends. Here it forgets it for a while, and then no
// more.
static void rounds_check(model *self, uint32_t *rounds) {
    *rounds += 1;
    if (*rounds > 500) self->world.waits_every = 0;
    TEST_CHECK(*rounds < 20000);
}

// Whether a byte of the file and a place of the document are the same place.
static void model_place_check(model *self, uint64_t place) {
    static uint8_t before[WORLD_TEXT_MAX];
    blk_large_place_info info = {.size = sizeof(info)};
    const blk_result result = let_go(self, blk_large_place(self->world.large, place, &info));
    if (result == BLK_LARGE_WAITS) return;
    if (result == BLK_INVALID) return; // Inside of a letter.
    TEST_CHECK(result == BLK_OK);
    const uint32_t start = world_text(
        self->saved, (uint32_t)world_info(&self->world).window_start, before);
    const uint32_t text_at = world_text(self->saved, (uint32_t)info.byte, before);
    TEST_CHECK(text_at == start + place);
    const uint32_t line = breaks_of(self->text, text_at);
    const uint32_t first = info.is_line_known != 0 ? 0 : breaks_of(self->text, start);
    TEST_CHECK(info.line == line - first);
}

// The file as it would be saved, by parts of any size.
static void model_save(model *self) {
    static uint8_t saved[WORLD_TEXT_MAX];
    // Each call finds its page again, so a long file goes by longer parts.
    const uint32_t part = 1U + next_number(self, 300) + (self->text_bytes / 16U);
    const uint32_t waits = self->world.waits;
    self->world.waits = 0;
    uint32_t bytes = 0;
    uint32_t rounds = 0;
    while (true) {
        uint64_t copied = 0;
        const blk_result result = let_go(
            self, blk_large_copy(self->world.large, bytes, &saved[bytes], part, &copied));
        rounds += 1;
        TEST_CHECK(rounds < 200000);
        if (result == BLK_LARGE_WAITS) continue;
        TEST_CHECK(result == BLK_OK);
        TEST_CHECK(copied <= part);
        if (copied == 0) break;
        bytes += (uint32_t)copied;
        TEST_CHECK(bytes + part <= WORLD_TEXT_MAX);
    }
    self->world.waits = waits;
    TEST_CHECK(bytes == world_info(&self->world).bytes);
    self->saved_bytes = bytes;
    memcpy(self->saved, saved, bytes);
    if (self->lines != LINES_ANY) TEST_CHECK(lines_are(saved, bytes, self->lines));
}

// The text is the one that it has to be, whatever its bytes are.
static void model_saved_check(model *self) {
    static uint8_t text[WORLD_TEXT_MAX];
    model_save(self);
    TEST_CHECK(world_text(self->saved, self->saved_bytes, text) == self->text_bytes);
    TEST_CHECK(memcmp(text, self->text, self->text_bytes) == 0);
}

static uint64_t document_end(const model *self) {
    return blk_text_end(blk_document_text(blk_large_document(self->world.large))).byte;
}

static void act_show(model *self) {
    static uint8_t before[WORLD_TEXT_MAX];
    const uint32_t byte = next_number(self, self->saved_bytes + 2U);
    uint64_t place = 0;
    const blk_result result = let_go(self, blk_large_show(self->world.large, byte, &place));
    if (result == BLK_LARGE_WAITS) return;
    if (byte > self->saved_bytes) {
        TEST_CHECK(result == BLK_INVALID);
        return;
    }
    TEST_CHECK(result == BLK_OK);
    self->is_shown = true;
    TEST_CHECK(place <= document_end(self));
    // The text before that byte ends there, or some bytes later if it is inside of a letter.
    const uint32_t start = world_text(
        self->saved, (uint32_t)world_info(&self->world).window_start, before);
    const uint32_t text_at = world_text(self->saved, byte, before);
    TEST_CHECK(start + place <= text_at);
    TEST_CHECK(text_at - (start + place) <= 9U);
    model_place_check(self, place);
}

static void act_show_line(model *self) {
    static uint8_t before[WORLD_TEXT_MAX];
    const uint32_t lines = breaks_of(self->text, self->text_bytes) + 1U;
    const uint32_t line = next_number(self, lines + 2U);
    uint64_t place = 0;
    const blk_result result = let_go(self, blk_large_show_line(self->world.large, line, &place));
    if (result == BLK_LARGE_WAITS || result == BLK_LARGE_NOT_COUNTED) return;
    if (line >= lines) {
        TEST_CHECK(result == BLK_INVALID);
        return;
    }
    TEST_CHECK(result == BLK_OK);
    self->is_shown = true;
    const uint32_t start = world_text(
        self->saved, (uint32_t)world_info(&self->world).window_start, before);
    TEST_CHECK(breaks_of(self->text, start + (uint32_t)place) == line);
    TEST_CHECK(start + place == 0 || self->text[start + place - 1U] == '\n');
}

// What is on the screen stays, and there is text around it.
static void act_slide(model *self) {
    static uint8_t before[WORLD_TEXT_MAX];
    const uint64_t end = document_end(self);
    const uint64_t place = next_number(self, (uint32_t)end + 1U);
    blk_document *document = blk_large_document(self->world.large);
    blk_anchor anchor;
    if (blk_anchor_add(document, place, BLK_SIDE_AFTER, &anchor) != BLK_OK) return;
    uint64_t after = place;
    uint64_t after_end = place;
    const uint32_t start = world_text(
        self->saved, (uint32_t)world_info(&self->world).window_start, before);
    blk_result result = BLK_OK;
    uint32_t rounds = 0;
    while (result == BLK_OK) {
        result = let_go(self, blk_large_slide(self->world.large, &after, &after_end));
        TEST_CHECK(after == after_end);
        rounds += 1;
        TEST_CHECK(rounds < 1000);
    }
    // What follows the text by itself goes to the same place, but at the end of the document.
    uint64_t followed = 0;
    TEST_CHECK(blk_anchor_place(document, anchor, &followed) == BLK_OK);
    TEST_CHECK(place == end || followed == after);
    TEST_CHECK(blk_anchor_remove(document, anchor) == BLK_OK);
    if (result == BLK_INVALID) {
        TEST_CHECK(!self->is_shown);
        return;
    }
    const blk_large_info info = world_info(&self->world);
    const uint32_t start_after = world_text(self->saved, (uint32_t)info.window_start, before);
    TEST_CHECK(start + place == start_after + after);
    if (result == BLK_LARGE_WAITS) return;
    TEST_CHECK(result == BLK_NOTHING_TO_DO);
    TEST_CHECK(after >= 8 || info.window_start == 0);
    TEST_CHECK(document_end(self) - after >= 8 || info.window_end == info.bytes);
}

static void act_count(model *self) {
    blk_large *large = self->world.large;
    if (next_byte(self) % 2U == 0) {
        const blk_result result = blk_large_count_run(large, 1U + (next_byte(self) % 8U));
        TEST_CHECK(result == BLK_OK || result == BLK_NOTHING_TO_DO || result == BLK_LARGE_WAITS);
        return;
    }
    // Two questions before any answer, and the answers in the other order.
    blk_large_page pages[2] = {{.size = sizeof(pages[0])}, {.size = sizeof(pages[0])}};
    if (blk_large_ask(large, (uint64_t)next_byte(self) << 32U, &pages[0]) != BLK_OK) return;
    const bool has_two = blk_large_ask(large, pages[0].next, &pages[1]) == BLK_OK;
    for (uint32_t index = has_two ? 2U : 1U; index > 0; index -= 1) {
        const blk_large_page *page = &pages[index - 1U];
        blk_large_counts counts = {.size = sizeof(counts)};
        const uint8_t *bytes = &self->world.file[page->read_from];
        TEST_CHECK(blk_large_count(page, bytes, &counts) == BLK_OK);
        TEST_CHECK(blk_large_counted(large, &counts) == BLK_OK);
        TEST_CHECK(blk_large_counted(large, &counts) == BLK_NOTHING_TO_DO);
    }
}

static uint64_t letter_of(const model *self, uint64_t byte) {
    const blk_text *text = blk_document_text(blk_large_document(self->world.large));
    blk_place place = {.byte = 0};
    uint64_t at = byte;
    while (blk_text_place(text, at, &place) != BLK_OK) at -= 1;
    return at;
}

static void bytes_add(uint8_t *to, uint32_t *bytes, const uint8_t *more, uint32_t more_bytes) {
    memcpy(&to[*bytes], more, more_bytes);
    *bytes += more_bytes;
}

static uint32_t new_text(model *self, uint8_t *text) {
    static const char *const pieces[] = {
        "x", "y", " ", "\n", "\xC3\xB1", "\n\n", "a text of several words", "\xF0\x9F\x98\x80"};
    uint32_t count = next_byte(self) % 4U;
    if (next_byte(self) % 16U == 0) count = 40;
    uint32_t bytes = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const char *piece = odd_word(pieces, 8, next_byte(self));
        bytes_add(text, &bytes, (const uint8_t *)piece, (uint32_t)strlen(piece));
    }
    return bytes;
}

static void step_push(model *self) {
    if (self->steps_count == STEPS) {
        memmove(self->steps[0], self->steps[1], (STEPS - 1U) * sizeof(self->steps[0]));
        memmove(&self->steps_bytes[0], &self->steps_bytes[1],
            (STEPS - 1U) * sizeof(self->steps_bytes[0]));
        self->steps_count -= 1;
    }
    memcpy(self->steps[self->steps_count], self->text, self->text_bytes);
    self->steps_bytes[self->steps_count] = self->text_bytes;
    self->steps_count += 1;
}

// Several edits in one command, from the last one to the first one in the model.
static uint32_t edits_write(model *self, blk_edit *edits, uint8_t (*texts)[1024], uint32_t start) {
    const uint32_t count = 1U + (next_byte(self) % 3U);
    uint64_t end = 0;
    uint32_t written = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const uint64_t left = document_end(self) - end;
        const uint64_t from = letter_of(self, end + next_number(self, (uint32_t)left + 1U));
        if (from < end) break;
        const uint32_t many = next_byte(self) % 8U == 0 ? 400U : 12U;
        uint64_t to = from + (next_byte(self) % 2U == 0 ? 0 : next_number(self, many));
        if (to > document_end(self)) to = document_end(self);
        to = letter_of(self, to);
        if (to < from) to = from;
        edits[index] = (blk_edit){.start = from, .end = to, .text = texts[index]};
        edits[index].text_bytes = new_text(self, texts[index]);
        end = to;
        written += 1;
    }
    for (uint32_t index = written; index > 0; index -= 1) {
        static uint8_t inside[WORLD_TEXT_MAX]; // What a document has of it: no `\r`.
        const blk_edit *edit = &edits[index - 1U];
        const uint32_t from = start + (uint32_t)edit->start;
        const uint32_t to = start + (uint32_t)edit->end;
        const uint32_t bytes = world_text(edit->text, (uint32_t)edit->text_bytes, inside);
        memmove(&self->text[from + bytes], &self->text[to], self->text_bytes - to);
        memcpy(&self->text[from], inside, bytes);
        self->text_bytes = self->text_bytes - (to - from) + bytes;
    }
    return written;
}

// The document before an edit.
typedef struct edit_before {
    uint8_t shown[WORLD_TEXT_MAX];
    uint32_t shown_bytes;
    uint32_t start; // Of the document in the text.
    uint64_t edits;
    uint32_t touched; // The text from its first change to its last one, after it. Zero: not known.
} edit_before;

static edit_before before_edit;

static bool edit_starts(model *self) {
    static uint8_t before[WORLD_TEXT_MAX];
    if (!self->is_shown) return false;
    if (self->text_bytes > TEXT_GROWS_MAX) return false;
    before_edit.start = world_text(
        self->saved, (uint32_t)world_info(&self->world).window_start, before);
    before_edit.shown_bytes = world_document(&self->world, before_edit.shown);
    before_edit.edits = world_info(&self->world).edits;
    before_edit.touched = 0;
    step_push(self);
    return true;
}

// An edit is refused only if something is full, and not because of what the window has around it.
static void edit_limit_check(const model *self) {
    const blk_large *large = self->world.large;
    const uint32_t page_bytes = large->limits.page_bytes;
    if (before_edit.touched == 0) return;
    // What it touches, and the rest of the pages at both sides of it.
    const uint32_t most = before_edit.touched + (2U * bk_large_raw_max(page_bytes));
    const uint32_t shown = before_edit.shown_bytes + before_edit.touched;
    const uint32_t pieces = large->shown_count + (most / page_bytes) + 1U;
    const bool is_long = most > 2U * large->limits.window_bytes;
    const bool has_blocks = large->store.free_count >=
                            (shown / BK_LARGE_BLOCK_BYTES) + (2U * pieces);
    const bool has_pages = large->pages.count_max - large->pages.count >= pieces;
    TEST_CHECK(is_long || !has_blocks || !has_pages);
}

static void edit_forget(model *self) {
    self->steps_count -= 1;
    self->text_bytes = self->steps_bytes[self->steps_count];
    memcpy(self->text, self->steps[self->steps_count], self->text_bytes);
}

// What the app does with the document. False if it does not fit, and then it is longer than what a
// window may have.
static bool edit_document(model *self, const blk_command *command) {
    blk_document *document = blk_large_document(self->world.large);
    uint64_t bytes = before_edit.shown_bytes;
    for (uint64_t index = 0; index < command->count; index += 1) {
        bytes += command->edits[index].text_bytes;
    }
    blk_result result = blk_document_edit(document, command, NULL);
    if (result == BLK_SNAPSHOT_HOLDS_MEMORY && self->held != NULL) {
        (void)let_go(self, result);
        TEST_CHECK(blk_large_edited(self->world.large, 0) == BLK_NOTHING_TO_DO);
        result = blk_document_edit(document, command, NULL);
    }
    if (result == BLK_OK) return true;
    TEST_CHECK(result == BLK_LIMIT_REACHED || result == BLK_SNAPSHOT_HOLDS_MEMORY);
    TEST_CHECK(bytes > bk_large_window_most(&self->world.large->limits));
    edit_forget(self);
    return false;
}

// The app closes the file, but something else has a snapshot of its document. What was edited and
// nobody said yet is not lost.
static void destroy_busy(model *self) {
    if (self->held == NULL || next_byte(self) % 2U == 0) return;
    const uint32_t reads = self->world.reads;
    TEST_CHECK(blk_large_find_destroy(self->find) == BLK_OK);
    TEST_CHECK(blk_large_destroy(self->world.large) == BLK_BUSY);
    TEST_CHECK(self->world.reads == reads);
    TEST_CHECK(self->world.memory.allocations == self->allocations);
    TEST_CHECK(blk_large_find_create(self->world.large, &self->find) == BLK_OK);
    self->allocations = self->world.memory.allocations;
}

static void edit_ends(model *self) {
    static uint8_t shown[WORLD_TEXT_MAX];
    destroy_busy(self);
    const uint32_t flags = next_byte(self) % 4U == 0 ? BLK_LARGE_CONTINUES : 0U;
    blk_result result = BLK_LARGE_WAITS;
    uint32_t rounds = 0;
    // Putting it back may have to read, and without a room for both texts too.
    while (result == BLK_LARGE_WAITS) {
        result = let_go(self, blk_large_edited(self->world.large, flags));
        rounds_check(self, &rounds);
    }
    const bool is_edited = world_info(&self->world).edits > before_edit.edits;
    TEST_CHECK(is_edited || result != BLK_OK);
    if (is_edited) {
        // Or it was written down before, and then there is nothing else to do.
        TEST_CHECK(result == BLK_OK || result == BLK_NOTHING_TO_DO);
    } else {
        // It is as it was before the command.
        const bool is_same = result == BLK_NOTHING_TO_DO;
        if (result == BLK_LIMIT_REACHED) edit_limit_check(self);
        TEST_CHECK(is_same || result == BLK_LARGE_NOT_UTF8 || result == BLK_LIMIT_REACHED);
        TEST_CHECK(world_document(&self->world, shown) == before_edit.shown_bytes);
        TEST_CHECK(memcmp(before_edit.shown, shown, before_edit.shown_bytes) == 0);
        edit_forget(self);
        TEST_CHECK(world_info(&self->world).edits == before_edit.edits);
    }
    model_saved_check(self);
}

static void act_edit(model *self) {
    static uint8_t texts[3][1024];
    if (!edit_starts(self)) return;
    const bool may_have_two = self->world.more == 0;
    const uint32_t commands = may_have_two && next_byte(self) % 8U == 0 ? 2U : 1U;
    for (uint32_t index = 0; index < commands; index += 1) {
        blk_edit edits[3];
        const uint32_t count = edits_write(self, edits, texts, before_edit.start);
        if (commands == 1) {
            before_edit.touched = (uint32_t)(edits[count - 1U].end - edits[0].start) + 1U;
            for (uint32_t own = 0; own < count; own += 1) {
                before_edit.touched += (uint32_t)edits[own].text_bytes;
            }
        }
        const blk_command command = {.size = sizeof(command),
            .flags = next_byte(self) % 2U == 0 ? BLK_COMMAND_FORGETS : 0U,
            .edits = edits,
            .count = count};
        if (!edit_document(self, &command)) return;
    }
    edit_ends(self);
}

// All of a step, also if it waits in the middle.
static bool undo_all(model *self, uint32_t is_redo) {
    blk_large_undone undone = {.size = sizeof(undone)};
    uint32_t rounds = 0;
    self->world.waits = 0;
    while (true) {
        const blk_result result = let_go(self, blk_large_undo(self->world.large, is_redo, &undone));
        rounds += 1;
        TEST_CHECK(rounds < 1000);
        if (result == BLK_LARGE_WAITS) continue;
        if (result == BLK_NOTHING_TO_DO || result == BLK_LIMIT_REACHED) return false;
        if (result == BLK_LARGE_NOT_UTF8) return false; // The file grew there with something wrong.
        TEST_CHECK(result == BLK_OK);
        TEST_CHECK(undone.start <= undone.end && undone.end <= document_end(self));
        if (undone.is_more == 0) return true;
    }
}

static bool file_has_mark(const model *self) {
    static const uint8_t mark[] = {0xEF, 0xBB, 0xBF};
    return self->world.file_bytes >= 3 && memcmp(self->world.file, mark, sizeof(mark)) == 0;
}

// Another file has all of it, and it is read from there.
static void act_save(model *self) {
    static uint8_t file[WORLD_FILE_MAX];
    const blk_large_info info = world_info(&self->world);
    if (info.edits == self->edits_saved) return;
    model_saved_check(self);
    const uint32_t mark_bytes = world_info(&self->world).has_mark != 0 ? 3U : 0U;
    if (self->saved_bytes + mark_bytes > WORLD_FILE_MAX) return;
    memcpy(file, "\xEF\xBB\xBF", mark_bytes);
    memcpy(&file[mark_bytes], self->saved, self->saved_bytes);
    self->world.file_bytes = self->saved_bytes + mark_bytes;
    memcpy(self->world.file, file, self->world.file_bytes);
    TEST_CHECK(blk_large_saved(self->world.large, info.edits + 1U) == BLK_LARGE_CHANGED);
    TEST_CHECK(blk_large_saved(self->world.large, info.edits) == BLK_OK);
    self->edits_saved = info.edits;
    model_saved_check(self);
}

// What was there, and what comes now after it.
static void grown(model *self, const uint8_t *more, uint32_t more_bytes, bool was_saved) {
    // If the end of the file was edited or deleted, a `\r` that is the last byte now was not just
    // before the new ones, and it keeps its line. In a file as it is they are one line break.
    const bool may_keep = !was_saved && self->saved_bytes > 0 &&
                          self->saved[self->saved_bytes - 1U] == '\r' && more[0] == '\n';
    if (!may_keep && next_byte(self) % 2U == 0) {
        // Nobody reads it, and what comes next finds the pages as growing left them.
        bytes_add(self->saved, &self->saved_bytes, more, more_bytes);
        return;
    }
    static uint8_t joined[WORLD_TEXT_MAX];
    uint32_t joined_bytes = self->saved_bytes;
    memcpy(joined, self->saved, joined_bytes);
    model_save(self);
    if (may_keep && self->saved_bytes == joined_bytes + more_bytes + 1U) {
        bytes_add(joined, &joined_bytes, (const uint8_t *)"\n", 1);
    }
    bytes_add(joined, &joined_bytes, more, more_bytes);
    TEST_CHECK(self->saved_bytes == joined_bytes);
    TEST_CHECK(memcmp(self->saved, joined, joined_bytes) == 0);
}

static void grow(model *self) {
    static const char *const pieces[] = {"x and more\n", "x\xC3\xB1\r\n", "\nx", "xy\x80z\r"};
    uint32_t kind = next_byte(self) % 4U;
    // One that joins what there was before is another text for the undo of the model.
    if (self->lines == LINES_PAIR) kind = 1;
    if (self->lines == LINES_BREAK) kind = kind == 1 ? 2U : 0U;
    if (kind == 2 && self->steps_count > 0) kind = 0;
    if (!self->is_shown || self->text_bytes > TEXT_GROWS_MAX) return;
    uint8_t more[1024];
    uint32_t more_bytes = 0;
    const uint32_t count = 1U + (next_byte(self) % 40U);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint8_t *piece = (const uint8_t *)pieces[kind];
        bytes_add(more, &more_bytes, piece, (uint32_t)strlen(pieces[kind]));
    }
    const bool was_saved = world_info(&self->world).edits == self->edits_saved;
    bytes_add(self->world.file, &self->world.file_bytes, more, more_bytes);
    const uint32_t can_redo = world_info(&self->world).can_redo;
    blk_result result = BLK_LARGE_WAITS;
    while (result == BLK_LARGE_WAITS) {
        result = let_go(self, blk_large_file_set(self->world.large, self->world.file_bytes, 0));
        if (result == BLK_OK) break;
        // Nothing has changed.
        TEST_CHECK(world_info(&self->world).can_redo == can_redo);
        model_check(self);
    }
    if (result != BLK_OK) {
        const bk_large_pages *pages = &self->world.large->pages;
        const uint32_t page_bytes = self->world.large->limits.page_bytes;
        TEST_CHECK(result == BLK_LIMIT_REACHED);
        TEST_CHECK(more_bytes > (pages->count_max - pages->count) * page_bytes);
        self->world.file_bytes -= more_bytes;
        model_saved_check(self);
        return;
    }
    grown(self, more, more_bytes, was_saved);
    self->text_bytes = world_text(self->saved, self->saved_bytes, self->text);
    if (was_saved) self->edits_saved = world_info(&self->world).edits;
    uint8_t text[WORLD_FILE_MAX];
    const uint32_t text_bytes = world_text(more, more_bytes, text);
    for (uint32_t step = 0; step < self->steps_count; step += 1) {
        bytes_add(self->steps[step], &self->steps_bytes[step], text, text_bytes);
    }
}

// Takes a step out, and sometimes puts it back, also after the file got something.
static void act_undo(model *self) {
    static uint8_t after[WORLD_TEXT_MAX];
    static uint8_t text[WORLD_TEXT_MAX];
    uint32_t after_bytes = self->text_bytes;
    memcpy(after, self->text, after_bytes);
    const bool is_undone = undo_all(self, 0);
    model_save(self);
    if (!is_undone) {
        // Without room it may stop in the middle of a step, and what it did is of the text.
        self->text_bytes = world_text(self->saved, self->saved_bytes, self->text);
        self->is_half_undone = true;
        return;
    }
    const uint32_t bytes = world_text(self->saved, self->saved_bytes, text);
    // One step of undo may be several edits, so it is one of the texts of before.
    bool is_found = false;
    while (self->steps_count > 0 && !is_found) {
        self->steps_count -= 1;
        const uint32_t step = self->steps_count;
        is_found = self->steps_bytes[step] == bytes && memcmp(self->steps[step], text, bytes) == 0;
    }
    TEST_CHECK(is_found);
    self->text_bytes = bytes;
    memcpy(self->text, text, bytes);
    const bool was_half_undone = self->is_half_undone;
    self->is_half_undone = false;
    if (was_half_undone || next_byte(self) % 2U != 0) return;
    step_push(self);
    if (next_byte(self) % 4U == 0) {
        const uint32_t before = self->text_bytes;
        grow(self);
        bytes_add(after, &after_bytes, &self->text[before], self->text_bytes - before);
    }
    if (undo_all(self, 1)) {
        self->text_bytes = after_bytes;
        memcpy(self->text, after, after_bytes);
        model_saved_check(self);
        return;
    }
    // Undo left some pages cut in two, and with the room nearly full they need a bit more of it.
    self->is_half_undone = true;
    model_save(self);
    self->text_bytes = world_text(self->saved, self->saved_bytes, self->text);
}

static void act_grow(model *self) {
    grow(self);
    if (next_byte(self) % 4U == 0) act_undo(self);
}

// Somebody else wrote it. Without edits it is that one, and with them only the pages that had none.
// With edits, the pages of the file that are left start at any byte of the new one, also inside of
// a letter. Then the document has it as two that are wrong, and what is saved has it whole. So the
// model goes on with a file without such letters, and with others it looks at the bytes and ends.
static bool file_is_plain(model *self) {
    const bool is_plain = next_byte(self) % 2U == 0;
    bool has_letters = false;
    for (uint32_t index = 0; index < self->world.file_bytes; index += 1) {
        if (self->world.file[index] < 0x80U) continue;
        if (is_plain) self->world.file[index] = 'a';
        has_letters = true;
    }
    return is_plain || !has_letters;
}

static void act_replace(model *self) {
    if (next_byte(self) % 4U != 0) return;
    const bool was_saved = world_info(&self->world).edits == self->edits_saved;
    if (self->world.pages > 0 || next_byte(self) % 2U == 0) {
        self->world.file_bytes = next_number(self, self->world.file_bytes + 1U);
    } else {
        file_write(self, 1400);
    }
    self->lines = LINES_ANY;
    const bool goes_on = was_saved || file_is_plain(self);
    const blk_result result = blk_large_file_set(
        self->world.large, self->world.file_bytes, BLK_LARGE_IS_REPLACED);
    TEST_CHECK(result == BLK_OK);
    self->is_shown = false;
    self->steps_count = 0;
    TEST_CHECK(document_end(self) == 0 && world_info(&self->world).can_undo == 0);
    model_save(self);
    self->text_bytes = world_text(self->saved, self->saved_bytes, self->text);
    if (!was_saved) {
        self->edits_saved = UINT64_MAX;
        if (!goes_on) self->at = self->action_count;
        return;
    }
    self->edits_saved = world_info(&self->world).edits;
    const uint32_t mark_bytes = file_has_mark(self) ? 3U : 0U;
    TEST_CHECK(self->saved_bytes == self->world.file_bytes - mark_bytes);
    TEST_CHECK(memcmp(self->saved, &self->world.file[mark_bytes], self->saved_bytes) == 0);
}

// Whether there is a match at a place, by the slow way: letter by letter.
static uint32_t match_at(
    const model *self, uint32_t start, const uint8_t *pattern, bool ignores_case, bool is_word) {
    const uint32_t bytes = (uint32_t)strlen((const char *)pattern);
    uint32_t at = start;
    uint32_t done = 0;
    while (done < bytes) {
        if (at >= self->text_bytes) return 0;
        const uint32_t letter = bk_utf8_letter_bytes(&self->text[at], self->text_bytes - at);
        const uint32_t point = bk_utf8_point(&self->text[at]);
        const uint32_t wanted = bk_utf8_point(&pattern[done]);
        if (point != wanted && (!ignores_case || bk_fold(point) != bk_fold(wanted))) return 0;
        at += letter;
        done += bk_utf8_point_bytes(wanted);
    }
    if (is_word) {
        // The patterns of this model have no separator and no line break. A blank ends a word.
        const bool is_start = start == 0 || strchr(" \t\n", self->text[start - 1U]) != NULL;
        const bool is_end = at == self->text_bytes || strchr(" \t\n", self->text[at]) != NULL;
        if (!is_start || !is_end) return 0;
    }
    return at - start;
}

static bool is_letter(const model *self, uint32_t at) {
    return at == self->text_bytes || (self->text[at] & 0xC0U) != 0x80U;
}

#define PATTERNS 8U
static const char *const patterns[PATTERNS] = {
    "x", "word", "\xC3\xB1", "LINE", "\nx", "\n\n", "\xC3\x91x", "a longer piece of a lineword "};

typedef struct wanted {
    blk_large_find_options options;
    const uint8_t *pattern;
    bool ignores_case;
    bool is_word;
} wanted;

static wanted wanted_next(model *self) {
    const uint32_t kind = next_byte(self) % PATTERNS;
    wanted now = {.pattern = (const uint8_t *)patterns[kind]};
    now.ignores_case = next_byte(self) % 2U == 0;
    now.is_word = kind < 4 && next_byte(self) % 4U == 0;
    now.options = (blk_large_find_options){.size = sizeof(now.options),
        .flags = now.ignores_case ? BLK_LARGE_FIND_IGNORES_CASE : 0U,
        .pattern = now.pattern,
        .pattern_bytes = strlen(patterns[kind]),
        .separators = now.is_word ? (const uint8_t *)"" : NULL,
        .pages = 1U + (next_byte(self) % 4U)};
    return now;
}

// Whether a page may be cut in some more when it is edited. It may get as much as its own size, and
// also one that gets shorter is cut if it was too long.
static bool has_pages(const model *self) {
    const bk_large_pages *pages = &self->world.large->pages;
    return pages->count_max - pages->count >= 8U;
}

// What deletes or replaces in all of the file stopped, as something is full. Saving makes room for
// it to go on with the same struct, and that may be another step of undo.
static bool goes_on_after_saving(model *self, uint64_t edits_before) {
    if (next_byte(self) % 4U == 0) return false;
    // Without a change there is no text of before.
    if (world_info(&self->world).edits == edits_before) self->steps_count -= 1;
    model_save(self);
    self->text_bytes = world_text(self->saved, self->saved_bytes, self->text);
    if (self->saved_bytes + 3U > WORLD_FILE_MAX) return false;
    act_save(self);
    step_push(self);
    return true;
}

static uint32_t text_at_byte(const model *self, uint64_t byte) {
    static uint8_t before[WORLD_TEXT_MAX];
    return world_text(self->saved, (uint32_t)byte, before);
}

static void act_find(model *self) {
    wanted now = wanted_next(self);
    const bool is_back = next_byte(self) % 2U == 0;
    if (is_back) now.options.flags |= BLK_LARGE_FIND_BACK;
    uint64_t from = next_number(self, self->saved_bytes + 1U);
    // The start of a letter, as what is inside of one is not the same for the text of its half.
    while (from > 0 && ((self->saved[from] & 0xC0U) == 0x80U || self->saved[from] == '\n')) {
        from -= 1;
    }
    now.options.from = from;
    const uint32_t start = text_at_byte(self, from);
    blk_large_found found = {.size = sizeof(found)};
    const uint32_t waits_every = self->world.waits_every;
    blk_result result = BLK_LARGE_WAITS;
    uint32_t rounds = 0;
    while (result == BLK_LARGE_WAITS || (result == BLK_OK && found.text_bytes == 0)) {
        result = blk_large_find_next(self->find, &now.options, &found);
        if (result == BLK_OK || result == BLK_LARGE_WAITS) now.options.from = found.next;
        rounds_check(self, &rounds);
    }
    self->world.waits_every = waits_every;
    // The first one, or the last one before.
    uint32_t place = start;
    uint32_t bytes = 0;
    while (bytes == 0 && (is_back ? place > 0 : place < self->text_bytes)) {
        if (is_back) place -= 1;
        if (is_letter(self, place)) {
            bytes = match_at(self, place, now.pattern, now.ignores_case, now.is_word);
        }
        if (bytes == 0 && !is_back) place += 1;
    }
    if (bytes == 0) {
        TEST_CHECK(result == BLK_NOTHING_TO_DO && found.text_bytes == 0);
        return;
    }
    TEST_CHECK(result == BLK_OK);
    TEST_CHECK(found.text_bytes == bytes);
    TEST_CHECK(text_at_byte(self, found.start) == place);
    TEST_CHECK(text_at_byte(self, found.end) == place + bytes);
    TEST_CHECK(found.next == (is_back ? found.start : found.end));
}

// Which places of the text are in a page that cannot be edited is not known here, so with something
// that is not UTF-8 only what was not skipped is compared.
typedef struct replacing {
    uint8_t text[WORLD_TEXT_MAX];
    uint32_t bytes;
    uint64_t count;
} replacing;

// The text with all of them replaced, by the slow way.
static void replace_slowly(
    const model *self, const wanted *now, const char *other, replacing *slow) {
    const uint32_t other_bytes = (uint32_t)strlen(other);
    slow->bytes = 0;
    slow->count = 0;
    uint32_t at = 0;
    while (at < self->text_bytes) {
        const uint32_t size = is_letter(self, at) ? match_at(self, at, now->pattern,
                                                        now->ignores_case, now->is_word)
                                                  : 0U;
        if (size == 0) {
            slow->text[slow->bytes] = self->text[at];
            slow->bytes += 1;
            at += 1;
            continue;
        }
        bytes_add(slow->text, &slow->bytes, (const uint8_t *)other, other_bytes);
        at += size;
        slow->count += 1;
    }
}

// Until nothing is left, or until something is full and nobody saves.
static blk_result replace_all(
    model *self, const wanted *now, const char *other, blk_large_replaced *replaced) {
    const uint32_t other_bytes = (uint32_t)strlen(other);
    uint32_t rounds = 0;
    while (true) {
        const uint64_t edits = world_info(&self->world).edits;
        const blk_large_replaced before = *replaced;
        blk_result result = BLK_OK;
        while (result == BLK_OK || result == BLK_LARGE_WAITS) {
            result = let_go(self, blk_large_replace(self->find, &now->options,
                                      (const uint8_t *)other, other_bytes, replaced));
            rounds_check(self, &rounds);
        }
        // Everything was saved just before, so there is room for one more at least, if one fits in
        // a step: it is a record for each page that it has, which may have one byte of it, and its
        // text takes half of the room.
        const bk_large_limits *limits = &self->world.large->limits;
        const uint32_t one = (uint32_t)now->options.pattern_bytes + other_bytes + 8U;
        const bool fits = has_pages(self) && limits->records_max > now->options.pattern_bytes &&
                          one < limits->undo_text_max / 2U;
        const bool is_saved = edits == self->edits_saved;
        TEST_CHECK(result == BLK_NOTHING_TO_DO || result == BLK_LIMIT_REACHED);
        // With a shorter text in its place the next byte may be the same one.
        const bool has_more = replaced->next > before.next || replaced->count > before.count;
        TEST_CHECK(!is_saved || !fits || has_more || result == BLK_NOTHING_TO_DO);
        if (result == BLK_NOTHING_TO_DO || !goes_on_after_saving(self, edits)) {
            if (world_info(&self->world).edits == edits) self->steps_count -= 1;
            return result;
        }
    }
}

static void act_replace_all(model *self) {
    static replacing slow;
    static const char *const others[] = {"", "x", "Word", "\n", "two\nlines", "\xC3\xB1"};
    const wanted now = wanted_next(self);
    const char *other = others[next_byte(self) % 6U];
    if (self->text_bytes > TEXT_GROWS_MAX / 4U) return;
    blk_large_replaced replaced = {.size = sizeof(replaced)};
    step_push(self);
    replace_slowly(self, &now, other, &slow);
    const uint32_t waits_every = self->world.waits_every;
    const blk_result result = replace_all(self, &now, other, &replaced);
    self->world.waits_every = waits_every;
    self->is_shown = self->is_shown || replaced.has_changed != 0;
    model_save(self);
    if (result == BLK_NOTHING_TO_DO) {
        TEST_CHECK(replaced.next == self->saved_bytes);
        // A word that is next to one that was replaced may be another word now.
        if (!now.is_word) TEST_CHECK(replaced.count + replaced.skipped == slow.count);
        if (!now.is_word && replaced.skipped == 0) {
            memcpy(self->text, slow.text, slow.bytes);
            self->text_bytes = slow.bytes;
            model_saved_check(self);
        }
    }
    self->text_bytes = world_text(self->saved, self->saved_bytes, self->text);
}

static blk_result erase_all(model *self, blk_large_erased *erased) {
    uint32_t rounds = 0;
    while (true) {
        const uint64_t edits = world_info(&self->world).edits;
        const uint64_t end = erased->end;
        blk_result result = BLK_OK;
        while (result == BLK_OK || result == BLK_LARGE_WAITS) {
            result = let_go(self, blk_large_erase(self->world.large, erased));
            rounds_check(self, &rounds);
        }
        const bool is_saved = edits == self->edits_saved;
        const bool is_full = is_saved && result == BLK_LIMIT_REACHED && has_pages(self);
        TEST_CHECK(!is_full || erased->end < end);
        if (result != BLK_LIMIT_REACHED || !goes_on_after_saving(self, edits)) {
            if (world_info(&self->world).edits == edits) self->steps_count -= 1;
            return result;
        }
    }
}

// Deletes from a byte to another one, which may be in the middle of a letter.
static void erase_range(model *self, uint32_t start, uint32_t end) {
    while (start > 0 && ((self->saved[start] & 0xC0U) == 0x80U || self->saved[start] == '\n')) {
        start -= 1;
    }
    while (end > start && end < self->saved_bytes &&
           ((self->saved[end] & 0xC0U) == 0x80U || self->saved[end] == '\n')) {
        end -= 1;
    }
    const uint32_t from = text_at_byte(self, start);
    const uint32_t to = text_at_byte(self, end);
    const uint32_t waits_every = self->world.waits_every;
    blk_large_erased erased = {.size = sizeof(erased), .start = start, .end = end};
    static uint8_t after[WORLD_TEXT_MAX];
    uint32_t after_bytes = 0;
    bytes_add(after, &after_bytes, self->text, from);
    bytes_add(after, &after_bytes, &self->text[to], self->text_bytes - to);
    step_push(self);
    const blk_result result = erase_all(self, &erased);
    self->world.waits_every = waits_every;
    self->is_shown = self->is_shown || erased.has_changed != 0;
    if (result != BLK_NOTHING_TO_DO) {
        TEST_CHECK(result == BLK_LIMIT_REACHED || result == BLK_LARGE_NOT_UTF8);
        // Something at an end that cannot be edited is seen before anything is done.
        TEST_CHECK(result == BLK_LIMIT_REACHED || erased.has_changed == 0);
        model_save(self);
        self->text_bytes = world_text(self->saved, self->saved_bytes, self->text);
        return;
    }
    memcpy(self->text, after, after_bytes);
    self->text_bytes = after_bytes;
    model_saved_check(self);
    TEST_CHECK(erased.start == erased.end);
    TEST_CHECK(text_at_byte(self, erased.start) == from);
}

// The screen has all of the document, as with one very long line, so the window gets full.
static void act_slide_all(model *self) {
    blk_result result = BLK_OK;
    for (uint32_t round = 0; result == BLK_OK; round += 1) {
        uint64_t start = 0;
        uint64_t end = document_end(self);
        result = let_go(self, blk_large_slide(self->world.large, &start, &end));
        TEST_CHECK(round < 1000);
    }
    TEST_CHECK(result == BLK_NOTHING_TO_DO || result == BLK_LARGE_WAITS || !self->is_shown);
    if (next_byte(self) % 2U == 0) act_edit(self);
}

static void act_erase(model *self) {
    if (next_byte(self) % 2U != 0) return;
    uint32_t start = next_number(self, self->saved_bytes + 1U);
    uint32_t end = next_byte(self) % 4U == 0 ? self->saved_bytes : start + next_number(self, 1200);
    if (next_byte(self) % 16U == 0) start = 0;
    if (end > self->saved_bytes) end = self->saved_bytes;
    erase_range(self, start, end);
}

// A text of several pages at the end of the file.
static void log_paste(model *self) {
    static uint8_t text[1024];
    uint64_t place = 0;
    if (blk_large_show(self->world.large, self->saved_bytes, &place) != BLK_OK) return;
    self->is_shown = true;
    if (!edit_starts(self)) return;
    uint32_t bytes = 0;
    const uint32_t count = 1U + (next_byte(self) % 60U);
    const bool has_words = next_byte(self) % 2U == 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const char *piece = has_words && index % 4U != 0 ? "word " : "ab\n";
        bytes_add(text, &bytes, (const uint8_t *)piece, (uint32_t)strlen(piece));
    }
    const blk_edit edit = {.start = place, .end = place, .text = text, .text_bytes = bytes};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    if (!edit_document(self, &command)) return;
    bytes_add(self->text, &self->text_bytes, text, bytes);
    before_edit.touched = bytes + 1U;
    edit_ends(self);
}

// What people do with a log: they write at its end or delete it, save, look at another place, and
// it grows. A random order of all the actions seldom does it.
static void act_log(model *self) {
    const uint32_t steps = 2U + (next_byte(self) % 8U);
    for (uint32_t step = 0; step < steps; step += 1) {
        switch (next_byte(self) % 6U) {
        case 0:
            log_paste(self);
            break;
        case 1:
            act_save(self);
            break;
        case 2: {
            uint64_t place = 0;
            const blk_result result = let_go(self, blk_large_show(self->world.large, 0, &place));
            TEST_CHECK(result == BLK_OK || result == BLK_LARGE_WAITS);
            self->is_shown = self->is_shown || result == BLK_OK;
            break;
        }
        case 3: {
            const uint32_t bytes = next_number(self, 200);
            const uint32_t start = bytes < self->saved_bytes ? self->saved_bytes - bytes : 0U;
            erase_range(self, start, self->saved_bytes);
            break;
        }
        case 4:
            act_grow(self);
            break;
        default:
            act_undo(self);
            break;
        }
        model_check(self);
    }
}

static void model_act(model *self) {
    switch (next_byte(self) % 32U) {
    case 0:
    case 1:
        act_show(self);
        break;
    case 2:
        act_show_line(self);
        break;
    case 3:
    case 4:
        act_slide(self);
        break;
    case 5:
        act_count(self);
        break;
    case 6:
        self->world.waits = next_byte(self) % 4U;
        break;
    case 7:
    case 8:
    case 9:
    case 10:
    case 11:
        act_edit(self);
        break;
    case 12:
    case 13:
        act_undo(self);
        break;
    case 14:
        act_save(self);
        break;
    case 15:
        act_grow(self);
        break;
    case 16:
        act_replace(self);
        break;
    case 17:
    case 18:
        act_find(self);
        break;
    case 19:
        act_replace_all(self);
        break;
    case 20:
    case 21:
        act_erase(self);
        break;
    case 22:
    case 23:
    case 24:
        act_log(self);
        break;
    case 25:
    case 26:
        act_slide_all(self);
        break;
    case 27:
        act_hold(self);
        break;
    default: {
        const uint64_t end = document_end(self);
        if (world_info(&self->world).window_end == 0) return;
        model_place_check(self, next_number(self, (uint32_t)end + 1U));
        break;
    }
    }
}

void large_model_run(const uint8_t *actions, uint32_t action_count) {
    static model self;
    self = (model){.actions = actions, .action_count = action_count};
    file_write(&self, 700);
    const bool has_mark = file_has_mark(&self);
    self.saved_bytes = self.world.file_bytes - (has_mark ? 3U : 0U);
    memcpy(self.saved, &self.world.file[has_mark ? 3 : 0], self.saved_bytes);
    self.text_bytes = world_text(self.saved, self.saved_bytes, self.text);
    if (next_byte(&self) % 4U == 0) self.world.blocks = 48;
    if (next_byte(&self) % 4U == 0) self.world.records = 1U + (next_byte(&self) % 16U);
    if (next_byte(&self) % 4U == 0) self.world.undo_text = 64U + (next_byte(&self) * 4U);
    if (next_byte(&self) % 4U == 0) self.world.more = 2048U << (next_byte(&self) % 3U);
    const uint32_t page_bytes = 16U << (next_byte(&self) % 4U);
    if (next_byte(&self) % 4U != 0) self.lines = lines_of(&self.world, page_bytes);
    if (next_byte(&self) % 4U == 0) {
        self.world.pages = (self.world.file_bytes / page_bytes) + 2U + (next_byte(&self) % 64U);
    }
    const uint32_t window_pages = 4U + (next_byte(&self) % 8U);
    // A small file has not as many pages as a window may have.
    if (next_byte(&self) % 4U != 0)
        self.world.shown = (next_byte(&self) % 65U) + (4U * window_pages);
    world_open(&self.world, page_bytes, page_bytes * window_pages);
    TEST_CHECK(blk_large_find_create(self.world.large, &self.find) == BLK_OK);
    self.world.waits_every = next_byte(&self) % 16U;
    if (self.world.waits_every == 1) self.world.waits_every = 0;
    self.allocations = self.world.memory.allocations;
    while (self.at < self.action_count) {
        model_act(&self);
        model_check(&self);
    }
    TEST_CHECK(self.world.memory.allocations == self.allocations);
    if (self.held != NULL) blk_snapshot_release(self.held);
    TEST_CHECK(blk_large_destroy(self.world.large) == BLK_BUSY);
    TEST_CHECK(blk_large_find_destroy(self.find) == BLK_OK);
    world_close(&self.world);
}

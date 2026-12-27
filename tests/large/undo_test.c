// Undo and redo of a file that changed in between: it was saved, or it grew.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_large.h"
#include "large/world.h"
#include "test.h"

#include <stdint.h>
#include <string.h>

static world self;
static uint8_t copied[WORLD_FILE_MAX];

static void add(const char *text) {
    memcpy(&self.file[self.file_bytes], text, strlen(text));
    self.file_bytes += (uint32_t)strlen(text);
}

// Pages of 16 bytes and a window of 64.
static void open_with(const char *text) {
    self = (world){.file_bytes = 0};
    add(text);
    world_open(&self, 16, 64);
}

static uint64_t show(uint64_t byte) {
    uint64_t place = 0;
    TEST_CHECK(blk_large_show(self.large, byte, &place) == BLK_OK);
    return place;
}

static void put(uint64_t start, uint64_t end, const char *text) {
    const blk_edit edit = {
        .start = start, .end = end, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(blk_large_document(self.large), &command, NULL) == BLK_OK);
    TEST_CHECK(blk_large_edited(self.large, 0) == BLK_OK);
}

static void erase(uint64_t start, uint64_t end) {
    blk_large_erased erased = {.size = sizeof(erased), .start = start, .end = end};
    blk_result result = BLK_OK;
    while (result == BLK_OK) result = blk_large_erase(self.large, &erased);
    TEST_CHECK(result == BLK_NOTHING_TO_DO);
}

static uint32_t copy(void) {
    uint64_t bytes = 0;
    TEST_CHECK(blk_large_copy(self.large, 0, copied, sizeof(copied), &bytes) == BLK_OK);
    TEST_CHECK(bytes == world_info(&self).bytes);
    return (uint32_t)bytes;
}

static void copy_is(const char *text) {
    TEST_CHECK(copy() == strlen(text));
    TEST_CHECK(memcmp(copied, text, strlen(text)) == 0);
}

static void save(void) {
    const uint64_t edits = world_info(&self).edits;
    self.file_bytes = copy();
    memcpy(self.file, copied, self.file_bytes);
    TEST_CHECK(blk_large_saved(self.large, edits) == BLK_OK);
}

static void grow(const char *text) {
    add(text);
    TEST_CHECK(blk_large_file_set(self.large, self.file_bytes, 0) == BLK_OK);
}

static void undo(uint32_t is_redo) {
    blk_large_undone undone = {.size = sizeof(undone), .is_more = 1};
    while (undone.is_more != 0) {
        TEST_CHECK(blk_large_undo(self.large, is_redo, &undone) == BLK_OK);
    }
}

// What is pasted takes several pages, which are one for undo. A place in the last ones is found by
// the text of the ones before them, that has no `\r`.
static void a_place_after_lines_that_end_with_a_return(void) {
#define LINES "one\r\ntwo\r\n3\r\nfour\r\n5\r\n"
#define MANY LINES LINES LINES LINES LINES
#define TEXT "one\ntwo\n3\nfour\n5\n"
#define PASTED TEXT TEXT TEXT TEXT TEXT
    static const char all[] = MANY MANY MANY;
    const uint32_t bytes = sizeof(all) - 1U;
    // It is shorter than the window, so it is deleted as text and not by whole pages.
    for (uint32_t start = bytes - 60U; start < bytes; start += 1) {
        if (all[start - 1U] != '\n') continue;
        open_with(MANY MANY);
        const uint64_t end = show(self.file_bytes);
        put(end, end, PASTED);
        copy_is(all);
        save();
        (void)show(0);
        erase(start, bytes);
        // Nobody reads anything between growing and undoing.
        grow("more\r\n");
        undo(0);
        copy_is(MANY MANY MANY "more\r\n");
        undo(1);
        TEST_CHECK(copy() == start + 6U);
        undo(0);
        undo(0);
        copy_is(MANY MANY "more\r\n");
        world_close(&self);
    }
}

// What the file got after an undo is not what the redo takes out.
static void what_a_file_got_stays_after_a_redo(void) {
#define FIRST "0123456789abcde\n"
#define SEVERAL FIRST MANY
    static const char *const files[] = {
        SEVERAL, SEVERAL "0123456", SEVERAL FIRST, SEVERAL "01\r", SEVERAL "012\x80"};
    for (uint32_t kind = 0; kind < sizeof(files) / sizeof(files[0]); kind += 1) {
        // Some eight pages, so what is deleted is longer than the window and goes by whole ones.
        open_with(files[kind]);
        (void)show(0);
        const uint32_t bytes = self.file_bytes;
        erase(16, bytes);
        undo(0);
        grow("new\n");
        grow("and more\n");
        undo(1);
        copy_is(FIRST "new\nand more\n");
        undo(0);
        TEST_CHECK(copy() == self.file_bytes);
        TEST_CHECK(memcmp(copied, self.file, self.file_bytes) == 0);
        (void)show(self.file_bytes);
        undo(1);
        TEST_CHECK(copy() == 16 + 13);
        world_close(&self);
    }
}

// Except the end of what the file had cut in two.
static void what_ends_a_letter_goes_with_it(void) {
    static const char *const starts[] = {"\xC3", "\r"};
    static const char *const ends[] = {"\xB1", "\n"};
    for (uint32_t kind = 0; kind < 2; kind += 1) {
        open_with(SEVERAL);
        add(starts[kind]);
        TEST_CHECK(blk_large_file_set(self.large, self.file_bytes, 0) == BLK_OK);
        (void)show(0);
        erase(16, self.file_bytes);
        undo(0);
        grow(ends[kind]);
        grow("new\n");
        const uint32_t bytes = self.file_bytes;
        TEST_CHECK(copy() == bytes && memcmp(copied, self.file, bytes) == 0);
        while (blk_large_count_run(self.large, 8) == BLK_OK) {
        }
        TEST_CHECK(world_info(&self).lines == 28U + kind);
        undo(1);
        copy_is(FIRST "new\n");
        undo(0);
        TEST_CHECK(copy() == bytes && memcmp(copied, self.file, bytes) == 0);
        world_close(&self);
    }
}

// One step that has all the records that there are, and then another one.
static void a_step_takes_the_place_of_a_full_one(void) {
    self = (world){.records = 4};
    add(FIRST FIRST FIRST FIRST FIRST FIRST FIRST FIRST);
    world_open(&self, 16, 64);
    blk_large_find *find = NULL;
    TEST_CHECK(blk_large_find_create(self.large, &find) == BLK_OK);
    const blk_large_find_options options = {
        .size = sizeof(options), .pattern = (const uint8_t *)"5", .pattern_bytes = 1};
    blk_large_replaced replaced = {.size = sizeof(replaced)};
    blk_result result = BLK_OK;
    while (result == BLK_OK) {
        result = blk_large_replace(find, &options, (const uint8_t *)"x", 1, &replaced);
    }
    TEST_CHECK(result == BLK_LIMIT_REACHED && replaced.count == 4);
    TEST_CHECK(blk_large_find_destroy(find) == BLK_OK);
    const uint32_t bytes = copy();
    uint8_t before[WORLD_FILE_MAX];
    memcpy(before, copied, bytes);
    erase(0, 96);
    TEST_CHECK(copy() == 32);
    undo(0);
    TEST_CHECK(copy() == bytes && memcmp(copied, before, bytes) == 0);
    // There is no room to undo what was replaced too.
    TEST_CHECK(world_info(&self).can_undo == 0);
    world_close(&self);
}

// What is deleted just before what was deleted goes in the same step, but not in a full one.
static void a_full_step_is_not_joined(void) {
    self = (world){.records = 4};
    add(FIRST FIRST FIRST FIRST);
    world_open(&self, 16, 64);
    const uint64_t end = show(41);
    for (uint64_t left = 0; left < 4; left += 1) put(end - left - 1U, end - left, "");
    // Two parts, and the first one is just before the letters that went.
    erase(20, 37);
    TEST_CHECK(copy() == 64 - 4 - 17);
    undo(0);
    copy_is(FIRST FIRST "012349abcde\n" FIRST);
    world_close(&self);
}

// A step that is full takes no more, but after saving the same struct goes on in another one. With
// few records, and with little text: neither one takes all that a page has.
static void after_saving_a_full_step_another_one_starts(void) {
    const world kinds[] = {{.records = 3}, {.undo_text = 20}};
    for (uint32_t kind = 0; kind < 2; kind += 1) {
        self = kinds[kind];
        for (uint32_t line = 0; line < 20; line += 1) add("x1x2x3x4x5x6x7\n");
        const uint32_t bytes = self.file_bytes;
        world_open(&self, 64, 256);
        blk_large_find *find = NULL;
        TEST_CHECK(blk_large_find_create(self.large, &find) == BLK_OK);
        const blk_large_find_options options = {
            .size = sizeof(options), .pattern = (const uint8_t *)"x", .pattern_bytes = 1};
        blk_large_replaced replaced = {.size = sizeof(replaced)};
        blk_result result = BLK_LIMIT_REACHED;
        while (result != BLK_NOTHING_TO_DO) {
            const uint64_t count = replaced.count;
            result = BLK_OK;
            while (result == BLK_OK) {
                result = blk_large_replace(find, &options, (const uint8_t *)"yz", 2, &replaced);
            }
            TEST_CHECK(replaced.count > count);
            save();
        }
        TEST_CHECK(replaced.count == 140 && copy() == bytes + 140U);
        TEST_CHECK(memchr(copied, 'x', bytes) == NULL);
        TEST_CHECK(blk_large_find_destroy(find) == BLK_OK);
        world_close(&self);
    }
}

static void after_saving_deleting_goes_on(void) {
    const world kinds[] = {{.records = 1}, {.undo_text = 20}};
    for (uint32_t kind = 0; kind < 2; kind += 1) {
        self = kinds[kind];
        add(FIRST MANY);
        const uint32_t bytes = self.file_bytes;
        world_open(&self, 64, 256);
        blk_large_erased erased = {.size = sizeof(erased), .start = 5, .end = bytes - 3U};
        blk_result result = BLK_LIMIT_REACHED;
        while (result != BLK_NOTHING_TO_DO) {
            const uint64_t end = erased.end;
            result = BLK_OK;
            while (result == BLK_OK) result = blk_large_erase(self.large, &erased);
            TEST_CHECK(erased.end < end);
            save();
        }
        copy_is("012345\r\n"); // The last three bytes have a digit.
        world_close(&self);
    }
    // The page has lines of two kinds, and once it is edited all of them are of one, so what is
    // before the start of the deletion takes more bytes than before.
    self = (world){.undo_text = 20};
    add("a\nb\nc\r\nd\r\ne\r\n0123456789012345678901234567890123456789end");
    world_open(&self, 64, 256);
    blk_large_erased erased = {.size = sizeof(erased), .start = 13, .end = self.file_bytes - 3U};
    blk_result result = BLK_LIMIT_REACHED;
    while (result == BLK_LIMIT_REACHED) {
        result = blk_large_erase(self.large, &erased);
        if (result == BLK_OK) result = BLK_LIMIT_REACHED;
        save();
    }
    copy_is("a\r\nb\r\nc\r\nd\r\ne\r\nend");
    world_close(&self);
}

// A file that cannot grow now

// Something was written at the end and undone, so its pages have nothing and only redo needs them.
// The page before them has lines of two kinds, so it is read again when the file grows. There is
// room for `pages` in all.
static void open_undone(uint32_t pages, const char *written) {
    self = (world){.pages = pages};
    add("0123456789abcde\n01234\n6789abcd\r\n0123456789abc");
    TEST_CHECK(self.file_bytes == 45);
    world_open(&self, 16, 64);
    const uint64_t end = show(44) + 1U;
    put(end, end, written);
    undo(0);
    (void)show(20);
    TEST_CHECK(copy() == self.file_bytes && world_info(&self).can_redo == 1);
}

static void a_file_that_waits_to_grow_keeps_redo(void) {
    open_undone(0, "\nwhat was written, of several pages, and undone\n");
    add("23 and more\n");
    self.waits = 1;
    TEST_CHECK(blk_large_file_set(self.large, self.file_bytes, 0) == BLK_LARGE_WAITS);
    TEST_CHECK(self.waits == 0);
    TEST_CHECK(world_info(&self).can_redo == 1 && world_info(&self).bytes == 45);
    undo(1);
    TEST_CHECK(copy() == 45U + 48U);
    TEST_CHECK(memcmp(&copied[45], "\nwhat was written", 17) == 0);
    undo(0);
    (void)show(20);
    self.waits = 1;
    TEST_CHECK(blk_large_file_set(self.large, self.file_bytes, 0) == BLK_LARGE_WAITS);
    TEST_CHECK(blk_large_file_set(self.large, self.file_bytes, 0) == BLK_OK);
    TEST_CHECK(copy() == self.file_bytes);
    TEST_CHECK(memcmp(copied, self.file, self.file_bytes) == 0);
    world_close(&self);
}

static void a_file_that_is_too_long_keeps_redo(void) {
    open_undone(8, "\nwhat was written, of several pages, and undone\n");
    TEST_CHECK(blk_large_file_set(self.large, 400, 0) == BLK_LIMIT_REACHED);
    TEST_CHECK(world_info(&self).can_redo == 1 && world_info(&self).bytes == 45);
    undo(1);
    TEST_CHECK(copy() == 45U + 48U);
    world_close(&self);
}

// Three pages is all that it may have, and the last one has room for three bytes.
static void the_last_page_gets_what_fits_in_it(void) {
    self = (world){.pages = 3};
    add("0123456789\n0123456789\n0123456789\n012345678901");
    world_open(&self, 16, 64);
    (void)show(0);
    grow("ab\n");
    copy_is("0123456789\n0123456789\n0123456789\n012345678901ab\n");
    TEST_CHECK(blk_large_file_set(self.large, 49, 0) == BLK_LIMIT_REACHED);
    copy_is("0123456789\n0123456789\n0123456789\n012345678901ab\n");
    world_close(&self);
}

// Destroying it when it is in use
// --------------------------------------------------------------------

typedef struct busy_edit {
    uint32_t start;
    uint32_t end;
    uint32_t written;
    blk_result answer;
} busy_edit;

// The app edits, and before it says so it asks to destroy the file, which a snapshot of its
// document does not let.
static void destroy_busy(const busy_edit *edits, uint32_t count) {
    static uint8_t text[512];
    static uint8_t before[WORLD_TEXT_MAX];
    static uint8_t after[WORLD_TEXT_MAX];
    memset(text, 'P', sizeof(text));
    self = (world){.file_bytes = 0};
    for (uint32_t line = 0; line < 60; line += 1) add("0123456789abcde\n");
    const uint32_t bytes = self.file_bytes;
    world_open(&self, 16, 128);
    (void)show(400);
    const uint32_t shown = world_document(&self, before);
    blk_document *document = blk_large_document(self.large);
    blk_snapshot *snapshot = NULL;
    TEST_CHECK(blk_snapshot_take(document, &snapshot) == BLK_OK);
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_edit edit = {.start = edits[index].start,
            .end = edits[index].end,
            .text = text,
            .text_bytes = edits[index].written};
        const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
        TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_OK);
    }
    const uint32_t edited = world_document(&self, after);
    const uint32_t reads = self.reads;
    TEST_CHECK(blk_large_destroy(self.large) == BLK_BUSY);
    TEST_CHECK(blk_large_destroy(self.large) == BLK_BUSY);
    TEST_CHECK(self.reads == reads);
    const blk_result answer = edits[count - 1U].answer;
    TEST_CHECK(blk_large_edited(self.large, 0) == answer);
    static uint8_t now[WORLD_TEXT_MAX];
    if (answer == BLK_NOTHING_TO_DO) {
        TEST_CHECK(world_document(&self, now) == edited);
        TEST_CHECK(memcmp(now, after, edited) == 0);
        TEST_CHECK(copy() == bytes + edited - shown);
        undo(0);
    }
    TEST_CHECK(blk_large_edited(self.large, 0) == BLK_NOTHING_TO_DO);
    TEST_CHECK(copy() == bytes);
    TEST_CHECK(memcmp(copied, self.file, bytes) == 0);
    TEST_CHECK(world_document(&self, now) > 0);
    blk_snapshot_release(snapshot);
    world_close(&self);
}

static void what_was_edited_stays_if_it_is_not_destroyed(void) {
    const busy_edit letters = {.start = 20, .end = 30, .answer = BLK_NOTHING_TO_DO};
    destroy_busy(&letters, 1);
    const busy_edit first = {.start = 0, .end = 3, .answer = BLK_NOTHING_TO_DO};
    destroy_busy(&first, 1);
    const busy_edit two[] = {{.start = 20, .end = 30, .answer = BLK_NOTHING_TO_DO},
        {.start = 10, .end = 12, .written = 5, .answer = BLK_NOTHING_TO_DO}};
    destroy_busy(two, 2);
    // More than what a window may have: who edited has to know that it was put back.
    const busy_edit longer = {.start = 20, .end = 30, .written = 400, .answer = BLK_LIMIT_REACHED};
    destroy_busy(&longer, 1);
}

// How the lines end -------------------------------------------------------------------------------

// The first page has no line break for a while, and the file is still one with `\r\n`.
static void a_file_without_breaks_for_a_while_keeps_them(void) {
    open_with("one\r\ntwo\r\n"); // All in one page.
    (void)show(0);
    erase(0, self.file_bytes);
    save();
    TEST_CHECK(self.file_bytes == 0);
    grow("more");
    (void)show(0);
    TEST_CHECK(world_info(&self).newline == BLK_NEWLINE_CRLF);
    put(4, 4, "\nand\n");
    copy_is("more\r\nand\r\n");
    undo(0);
    undo(0);
    copy_is("one\r\ntwo\r\nmore");
    world_close(&self);
}

// Undo gives each page the lines that it had, also if they are not the ones of the file.
static void an_empty_page_gets_its_own_lines_back(void) {
#define PAIRS_ONCE "0123456789abcd\r\n"
#define BREAKS_ONCE "0123456789abcde\n"
    static const char file[] = PAIRS_ONCE PAIRS_ONCE BREAKS_ONCE PAIRS_ONCE;
    for (uint32_t is_saved = 0; is_saved < 2; is_saved += 1) {
        open_with(file);
        (void)show(0);
        erase(32, 48);
        copy_is(PAIRS_ONCE PAIRS_ONCE PAIRS_ONCE);
        if (is_saved != 0) save();
        undo(0);
        copy_is(file);
        undo(1);
        copy_is(PAIRS_ONCE PAIRS_ONCE PAIRS_ONCE);
        undo(0);
        copy_is(file);
        world_close(&self);
    }
}

// All of it was deleted by whole pages, and the page that is left in their place has nothing.
static void a_text_in_an_empty_file_has_its_lines(void) {
    open_with(MANY);
    (void)show(0);
    erase(0, self.file_bytes);
    TEST_CHECK(world_info(&self).bytes == 0);
    (void)show(0);
    put(0, 0, "one\ntwo\n");
    copy_is("one\r\ntwo\r\n");
    world_close(&self);
}

// A document whose memory is full of what a snapshot still has ------------------------------------

#define LINES_COUNT 512U
#define LINE_BYTES 32U
#define PASTE_BYTES 1000U

static blk_result edit(uint64_t start, uint64_t end, const uint8_t *text, uint64_t text_bytes) {
    const blk_edit one = {.start = start, .end = end, .text = text, .text_bytes = text_bytes};
    const blk_command command = {
        .size = sizeof(command), .flags = BLK_COMMAND_FORGETS, .edits = &one, .count = 1};
    return blk_document_edit(blk_large_document(self.large), &command, NULL);
}

// Lines that are all different, and all with the same letters at their end. Pages of 64 bytes and a
// window of 1,024, and a document with little room.
static void open_small(uint32_t undo_text) {
    self = (world){.undo_text = undo_text, .more = 1U << 14U};
    for (uint32_t index = 0; index < LINES_COUNT; index += 1) {
        uint8_t *line = &self.file[(size_t)index * LINE_BYTES];
        memset(line, 'a', LINE_BYTES);
        for (uint32_t digit = 0; digit < 9; digit += 1) {
            line[digit] = (uint8_t)('0' + ((index >> digit) & 1U));
        }
        memset(&line[LINE_BYTES - 9U], 'x', 8);
        line[LINE_BYTES - 1U] = '\n';
    }
    self.file_bytes = LINES_COUNT * LINE_BYTES;
    world_open(&self, 64, 1024);
}

// Undo has no room for it, so it goes away as another edit.
static blk_result paste_and_delete(uint64_t place, uint32_t bytes) {
    static uint8_t paste[PASTE_BYTES];
    memset(paste, 'P', sizeof(paste));
    TEST_CHECK(bytes <= PASTE_BYTES);
    blk_result result = edit(place, place, paste, bytes);
    if (result == BLK_OK) result = blk_large_edited(self.large, 0);
    if (result == BLK_OK) result = edit(place, place + bytes, NULL, 0);
    if (result == BLK_OK) result = blk_large_edited(self.large, 0);
    return result;
}

// The app takes a snapshot, and then somebody pastes and deletes until there is no room for so many
// bytes more. Large pastes first, or the document would have no room for deleting either.
static blk_snapshot *fill(uint32_t bytes) {
    blk_snapshot *snapshot = NULL;
    uint64_t place = 0;
    TEST_CHECK(blk_large_show(self.large, 4096, &place) == BLK_OK);
    TEST_CHECK(blk_snapshot_take(blk_large_document(self.large), &snapshot) == BLK_OK);
    for (uint32_t size = PASTE_BYTES; size >= bytes; size = size > 2U * bytes ? size / 2U : bytes) {
        blk_result result = BLK_OK;
        while (result == BLK_OK) result = paste_and_delete(place, size);
        TEST_CHECK(result == BLK_SNAPSHOT_HOLDS_MEMORY);
        if (size == bytes) break;
    }
    return snapshot;
}

// One step of undo gives that text back.
static void undo_is(const uint8_t *before, uint32_t bytes) {
    blk_large_undone undone = {.size = sizeof(undone), .is_more = 1};
    while (undone.is_more != 0) {
        TEST_CHECK(blk_large_undo(self.large, 0, &undone) == BLK_OK);
    }
    TEST_CHECK(copy() == bytes);
    TEST_CHECK(memcmp(copied, before, bytes) == 0);
}

// What does not fit in its step of undo is put back, and that has no room either. The app lets its
// snapshot go and asks again.
static void deleting_again_deletes_no_more(void) {
    uint32_t held = 0;
    for (uint32_t bytes = 20; bytes <= 60; bytes += 1) {
        open_small(140); // A page of 64 bytes in each step, and not two.
        blk_snapshot *snapshot = fill(bytes);
        // All of it is in the window already.
        const uint32_t end = (uint32_t)world_info(&self).window_end - 20U;
        const uint32_t first = end - 150U;
        TEST_CHECK(first >= world_info(&self).window_start);
        blk_large_erased erased = {.size = sizeof(erased), .start = first, .end = end};
        blk_result result = BLK_OK;
        while (result == BLK_OK) {
            result = blk_large_erase(self.large, &erased);
            if (result != BLK_SNAPSHOT_HOLDS_MEMORY || snapshot == NULL) continue;
            held += erased.has_changed;
            blk_snapshot_release(snapshot);
            snapshot = NULL;
            result = BLK_OK;
        }
        TEST_CHECK(result == BLK_LIMIT_REACHED);
        const uint32_t start = (uint32_t)erased.end;
        const uint32_t left = copy();
        TEST_CHECK(start > first && start < end);
        TEST_CHECK(left == self.file_bytes - (end - start));
        TEST_CHECK(memcmp(copied, self.file, start) == 0);
        TEST_CHECK(memcmp(&copied[start], &self.file[end], left - start) == 0);
        if (snapshot != NULL) blk_snapshot_release(snapshot);
        undo_is(self.file, self.file_bytes);
        world_close(&self);
    }
    TEST_CHECK(held > 0);
}

// The same when it replaces: what it says that it did is what it did.
static void replacing_again_counts_all(void) {
    uint32_t held = 0;
    for (uint32_t bytes = 5; bytes <= 30; bytes += 1) {
        open_small(60); // The two lines of a page in each step, and not four.
        blk_large_find *find = NULL;
        TEST_CHECK(blk_large_find_create(self.large, &find) == BLK_OK);
        blk_snapshot *snapshot = fill(bytes);
        const blk_large_find_options options = {
            .size = sizeof(options), .pattern = (const uint8_t *)"xxxxxxxx", .pattern_bytes = 8};
        blk_large_replaced replaced = {
            .size = sizeof(replaced), .next = world_info(&self).window_start};
        blk_result result = BLK_OK;
        while (result == BLK_OK) {
            result = blk_large_replace(find, &options, (const uint8_t *)"yy", 2, &replaced);
            if (result != BLK_SNAPSHOT_HOLDS_MEMORY || snapshot == NULL) continue;
            held += replaced.has_changed;
            blk_snapshot_release(snapshot);
            snapshot = NULL;
            result = BLK_OK;
        }
        TEST_CHECK(result == BLK_LIMIT_REACHED);
        const uint32_t left = copy();
        TEST_CHECK(replaced.count == 2);
        TEST_CHECK(left == self.file_bytes - (6U * replaced.count));
        if (snapshot != NULL) blk_snapshot_release(snapshot);
        TEST_CHECK(blk_large_find_destroy(find) == BLK_OK);
        undo_is(self.file, self.file_bytes);
        world_close(&self);
    }
    TEST_CHECK(held > 0);
}

// With no room for more pages redo goes away, but only when the file is taken as it is now: the app
// may be asked to wait before that, and then nothing has changed.
static void redo_stays_while_growing_waits(void) {
    uint32_t taken = 0;
    uint32_t forgotten = 0;
    for (uint32_t cut = 1; cut < 100; cut += 7) {
        for (uint32_t more = 1; more < 12; more += 1) {
            self = (world){.pages = ((sizeof(SEVERAL) - 1U) / 16U) + more};
            add(SEVERAL);
            world_open(&self, 16, 64);
            (void)show(0);
            const uint32_t bytes = self.file_bytes;
            erase(cut, bytes);
            undo(0);
            (void)show(bytes);
            add(FIRST FIRST "x\n");
            self.waits = 1;
            const blk_result result = blk_large_file_set(self.large, self.file_bytes, 0);
            TEST_CHECK(result == BLK_OK || world_info(&self).can_redo != 0);
            if (result == BLK_LARGE_WAITS) {
                TEST_CHECK(world_info(&self).bytes == bytes);
                copy_is(SEVERAL);
                TEST_CHECK(blk_large_file_set(self.large, self.file_bytes, 0) == BLK_OK);
                copy_is(SEVERAL FIRST FIRST "x\n");
                taken += 1;
                forgotten += world_info(&self).can_redo == 0 ? 1U : 0U;
            }
            world_close(&self);
        }
    }
    TEST_CHECK(taken > forgotten);
    TEST_CHECK(forgotten > 0);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_place_after_lines_that_end_with_a_return),
        TEST_CASE(what_a_file_got_stays_after_a_redo),
        TEST_CASE(redo_stays_while_growing_waits),
        TEST_CASE(what_ends_a_letter_goes_with_it),
        TEST_CASE(a_step_takes_the_place_of_a_full_one),
        TEST_CASE(a_full_step_is_not_joined),
        TEST_CASE(after_saving_a_full_step_another_one_starts),
        TEST_CASE(after_saving_deleting_goes_on),
        TEST_CASE(a_file_that_waits_to_grow_keeps_redo),
        TEST_CASE(a_file_that_is_too_long_keeps_redo),
        TEST_CASE(the_last_page_gets_what_fits_in_it),
        TEST_CASE(what_was_edited_stays_if_it_is_not_destroyed),
        TEST_CASE(a_file_without_breaks_for_a_while_keeps_them),
        TEST_CASE(an_empty_page_gets_its_own_lines_back),
        TEST_CASE(a_text_in_an_empty_file_has_its_lines),
        TEST_CASE(replacing_again_counts_all),
        TEST_CASE(deleting_again_deletes_no_more),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

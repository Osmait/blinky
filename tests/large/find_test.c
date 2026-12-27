// Finding and replacing in the whole file, with pages of 16 bytes.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_large.h"
#include "large/structs.h"
#include "large/window.h"
#include "large/world.h"
#include "test.h"

#include <stdint.h>
#include <string.h>

static world self;
static blk_large_find *find;

static void open_with(const char *text) {
    self = (world){.reads = 0};
    self.file_bytes = (uint32_t)strlen(text);
    memcpy(self.file, text, self.file_bytes);
    world_open(&self, 16, 64);
    TEST_CHECK(blk_large_find_create(self.large, &find) == BLK_OK);
}

static void close_all(void) {
    TEST_CHECK(blk_large_find_destroy(find) == BLK_OK);
    world_close(&self);
}

static blk_large_find_options options_of(const char *pattern, uint32_t flags, uint64_t from) {
    return (blk_large_find_options){.size = sizeof(blk_large_find_options),
        .flags = flags,
        .pattern = (const uint8_t *)pattern,
        .pattern_bytes = strlen(pattern),
        .from = from,
        .pages = 100};
}

static uint64_t found_at(const char *pattern, uint32_t flags, uint64_t from) {
    const blk_large_find_options options = options_of(pattern, flags, from);
    blk_large_found found = {.size = sizeof(found)};
    const blk_result result = blk_large_find_next(find, &options, &found);
    if (result == BLK_NOTHING_TO_DO) return UINT64_MAX;
    TEST_CHECK(result == BLK_OK);
    TEST_CHECK(found.text_bytes > 0);
    return found.start;
}

static void saved_is(const char *text) {
    uint8_t saved[512];
    uint64_t copied = 0;
    TEST_CHECK(blk_large_copy(self.large, 0, saved, sizeof(saved), &copied) == BLK_OK);
    TEST_CHECK(copied == strlen(text));
    TEST_CHECK(memcmp(saved, text, (size_t)copied) == 0);
}

static void a_match_in_the_cut_of_two_pages(void) {
    open_with("0123456789 the needle is here, and another NEEDLE at the end of all");
    TEST_CHECK(found_at("needle", 0, 0) == 15);
    TEST_CHECK(found_at("needle", 0, 15) == 15);
    TEST_CHECK(found_at("needle", 0, 16) == UINT64_MAX);
    TEST_CHECK(found_at("needle", BLK_LARGE_FIND_IGNORES_CASE, 16) == 43);
    const uint32_t back = BLK_LARGE_FIND_BACK | BLK_LARGE_FIND_IGNORES_CASE;
    TEST_CHECK(found_at("needle", back, 67) == 43);
    TEST_CHECK(found_at("needle", back, 43) == 15);
    TEST_CHECK(found_at("needle", back, 15) == UINT64_MAX);
    // One that is longer than several pages.
    TEST_CHECK(found_at("the needle is here, and another NEEDLE at", 0, 0) == 11);
    TEST_CHECK(world_info(&self).window_end == 0); // The window did not move.
    close_all();
}

// Each one is found, also over another one, and with letters of several bytes.
static void backwards_one_over_another(void) {
    open_with("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    for (uint64_t from = self.file_bytes; from > 0; from -= 1) {
        const uint64_t last = from < self.file_bytes - 4U ? from - 1U : self.file_bytes - 5U;
        TEST_CHECK(found_at("aaaaa", BLK_LARGE_FIND_BACK, from) == last);
    }
    close_all();
    open_with("\xC3\xB1\xC3\xB1\xC3\xB1\xC3\xB1\xC3\xB1\xC3\xB1\xC3\xB1\xC3\xB1\xC3\xB1\xC3\xB1.");
    for (uint64_t from = 18; from > 0; from -= 2) {
        TEST_CHECK(found_at("\xC3\xB1\xC3\xB1", BLK_LARGE_FIND_BACK, from) == from - 2U);
    }
    close_all();
}

static void only_some_pages_in_each_call(void) {
    open_with("................................................................needle");
    blk_large_find_options options = options_of("needle", 0, 0);
    options.pages = 1;
    blk_large_found found = {.size = sizeof(found)};
    uint32_t calls = 0;
    while (found.text_bytes == 0) {
        TEST_CHECK(blk_large_find_next(find, &options, &found) == BLK_OK);
        TEST_CHECK(found.next > options.from);
        options.from = found.next;
        calls += 1;
    }
    TEST_CHECK(calls == 5 && found.start == 64 && found.end == 70);
    // Each page was read once, and the first one twice: it says how the file is.
    TEST_CHECK(self.reads <= 6);
    close_all();
}

static void line_breaks_and_words(void) {
    open_with("one two\r\ntwo-three\r\nthree two\r\n");
    TEST_CHECK(found_at("two\ntwo", 0, 0) == 4);
    blk_large_find_options options = options_of("two", 0, 5);
    options.separators = (const uint8_t *)"";
    blk_large_found found = {.size = sizeof(found)};
    TEST_CHECK(blk_large_find_next(find, &options, &found) == BLK_OK);
    TEST_CHECK(found.start == 26 && found.end == 29);
    options.separators = (const uint8_t *)"-";
    options.separators_bytes = 1;
    TEST_CHECK(blk_large_find_next(find, &options, &found) == BLK_OK);
    TEST_CHECK(found.start == 9);
    close_all();
}

static blk_result replace(
    const char *pattern, uint32_t flags, const char *text, blk_large_replaced *replaced) {
    const blk_large_find_options options = options_of(pattern, flags, 0);
    blk_result result = BLK_OK;
    while (result == BLK_OK) {
        result = blk_large_replace(find, &options, (const uint8_t *)text, strlen(text), replaced);
    }
    return result;
}

static void all_of_them_are_one_step(void) {
    static const char before[] = "cat\r\nCat and cat, a catcat\r\nand then the last cat\r\n";
    open_with(before);
    blk_large_replaced replaced = {.size = sizeof(replaced)};
    TEST_CHECK(replace("cat", BLK_LARGE_FIND_IGNORES_CASE, "cat", &replaced) == BLK_NOTHING_TO_DO);
    TEST_CHECK(replaced.count == 6 && replaced.has_changed == 1 && replaced.skipped == 0);
    saved_is("cat\r\ncat and cat, a catcat\r\nand then the last cat\r\n");
    // The same again changes nothing, and there is no step of undo for it.
    replaced = (blk_large_replaced){.size = sizeof(replaced)};
    TEST_CHECK(replace("cat", 0, "cat", &replaced) == BLK_NOTHING_TO_DO);
    TEST_CHECK(replaced.count == 6 && replaced.has_changed == 0);
    replaced = (blk_large_replaced){.size = sizeof(replaced)};
    TEST_CHECK(replace("cat", 0, "a\ndog", &replaced) == BLK_NOTHING_TO_DO);
    TEST_CHECK(replaced.count == 6 && replaced.next == world_info(&self).bytes);
    saved_is("a\r\ndog\r\na\r\ndog and a\r\ndog, a a\r\ndoga\r\ndog\r\n"
             "and then the last a\r\ndog\r\n");
    blk_large_undone undone = {.size = sizeof(undone)};
    TEST_CHECK(blk_large_undo(self.large, 0, &undone) == BLK_OK && undone.is_more == 0);
    TEST_CHECK(blk_large_undo(self.large, 0, &undone) == BLK_OK && undone.is_more == 0);
    TEST_CHECK(blk_large_undo(self.large, 0, &undone) == BLK_NOTHING_TO_DO);
    saved_is(before);
    close_all();
}

static void what_cannot_be_edited_is_skipped(void) {
    open_with("x 0123456789abcdx\xFF 0123456789abc x 0123456789abcdefx");
    blk_large_replaced replaced = {.size = sizeof(replaced)};
    TEST_CHECK(replace("x", 0, "y", &replaced) == BLK_NOTHING_TO_DO);
    TEST_CHECK(replaced.count == 3 && replaced.skipped == 1);
    saved_is("y 0123456789abcdx\xFF 0123456789abc y 0123456789abcdefy");
    close_all();
}

static void it_stops_when_there_is_no_room(void) {
    self = (world){.blocks = 4};
    for (uint32_t at = 0; at < 1000; at += 1) self.file[at] = at % 20U == 0 ? 'x' : '.';
    self.file_bytes = 1000;
    world_open(&self, 16, 64);
    TEST_CHECK(blk_large_find_create(self.large, &find) == BLK_OK);
    blk_large_replaced replaced = {.size = sizeof(replaced)};
    uint64_t count = 0;
    uint32_t times = 0;
    // Saving is what makes room, and the app goes on from where it was.
    while (replace("x", 0, "y", &replaced) == BLK_LIMIT_REACHED) {
        TEST_CHECK(replaced.count > count);
        count = replaced.count;
        uint8_t saved[1000];
        uint64_t copied = 0;
        TEST_CHECK(blk_large_copy(self.large, 0, saved, sizeof(saved), &copied) == BLK_OK);
        TEST_CHECK(copied == 1000);
        memcpy(self.file, saved, sizeof(saved));
        TEST_CHECK(blk_large_saved(self.large, world_info(&self).edits) == BLK_OK);
        times += 1;
        TEST_CHECK(times < 100);
    }
    TEST_CHECK(times > 1 && replaced.count == 50);
    TEST_CHECK(found_at("x", 0, 0) == UINT64_MAX);
    close_all();
}

// More pages in a row are left without any text than what the window may have, and one line break
// has them inside.
static void a_match_over_many_empty_pages(void) {
    enum { EMPTY = 400, START = 16 };
    static const char start[] = "0123456789 first";
    static const char end[] = "\nlast one";
    self = (world){.blocks = 1024, .records = 1024, .undo_text = 1U << 14U};
    memcpy(self.file, start, START);
    memset(&self.file[START], 'a', (size_t)EMPTY * 16U);
    memcpy(&self.file[START + (EMPTY * 16)], end, strlen(end));
    self.file_bytes = START + (EMPTY * 16U) + (uint32_t)strlen(end);
    world_open(&self, 16, 64);
    const bk_large_limits *limits = &self.large->limits;
    TEST_CHECK(bk_large_shown_max(limits) < EMPTY);
    TEST_CHECK(blk_large_find_create(self.large, &find) == BLK_OK);
    blk_large_replaced replaced = {.size = sizeof(replaced)};
    blk_result result = BLK_OK;
    while (result == BLK_OK) result = replace("aaaaaaaaaaaaaaaa", 0, "", &replaced);
    TEST_CHECK(result == BLK_NOTHING_TO_DO && replaced.count == EMPTY);
    saved_is("0123456789 first\nlast one");
    replaced = (blk_large_replaced){.size = sizeof(replaced)};
    result = BLK_OK;
    while (result == BLK_OK) result = replace("first\nlast", 0, "any", &replaced);
    TEST_CHECK(result == BLK_NOTHING_TO_DO && replaced.count == 1);
    saved_is("0123456789 any one");
    blk_large_undone undone = {.size = sizeof(undone), .is_more = 1};
    while (undone.is_more != 0) TEST_CHECK(blk_large_undo(self.large, 0, &undone) == BLK_OK);
    saved_is("0123456789 first\nlast one");
    close_all();
}

static void what_an_app_does_wrong(void) {
    open_with("a text");
    blk_large_found found = {.size = sizeof(found)};
    blk_large_find_options options = options_of("", 0, 0);
    TEST_CHECK(blk_large_find_next(find, &options, &found) == BLK_INVALID);
    options = options_of("\xFF", 0, 0);
    TEST_CHECK(blk_large_find_next(find, &options, &found) == BLK_INVALID);
    options = options_of("a", 4, 0);
    TEST_CHECK(blk_large_find_next(find, &options, &found) == BLK_UNSUPPORTED);
    options = options_of("a", 0, 7);
    TEST_CHECK(blk_large_find_next(find, &options, &found) == BLK_INVALID);
    options = options_of("a", 0, 0);
    options.pattern_bytes = 4097;
    TEST_CHECK(blk_large_find_next(find, &options, &found) == BLK_LIMIT_REACHED);
    options = options_of("a", 0, 0);
    blk_large_replaced replaced = {.size = sizeof(replaced)};
    const uint8_t *text = (const uint8_t *)"\r\n";
    TEST_CHECK(blk_large_replace(find, &options, text, 2, &replaced) == BLK_INVALID);
    options.flags = BLK_LARGE_FIND_BACK;
    TEST_CHECK(blk_large_replace(find, &options, text, 0, &replaced) == BLK_INVALID);
    TEST_CHECK(blk_large_destroy(self.large) == BLK_BUSY);
    TEST_CHECK(blk_large_find_destroy(NULL) == BLK_OK);
    // Without memory for one or for the other, nothing stays.
    const uint32_t alive = self.memory.alive;
    for (uint32_t fails = 1; fails <= 2; fails += 1) {
        blk_large_find *other = NULL;
        self.memory.fails_at = self.memory.allocations + fails;
        TEST_CHECK(blk_large_find_create(self.large, &other) == BLK_OUT_OF_MEMORY);
        TEST_CHECK(self.memory.alive == alive);
    }
    close_all();
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_match_in_the_cut_of_two_pages),
        TEST_CASE(backwards_one_over_another),
        TEST_CASE(only_some_pages_in_each_call),
        TEST_CASE(line_breaks_and_words),
        TEST_CASE(all_of_them_are_one_step),
        TEST_CASE(what_cannot_be_edited_is_skipped),
        TEST_CASE(it_stops_when_there_is_no_room),
        TEST_CASE(a_match_over_many_empty_pages),
        TEST_CASE(what_an_app_does_wrong),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

// The module as an app sees it, with a file that makes its bytes when they are asked: a line of 100
// bytes has its number at the start.
#define BLK_UNSTABLE
#include "blinky_large.h"

#include "blinky.h"
#include "test.h"
#include "text/app.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LINE_BYTES 100U
#define TERA ((uint64_t)1 << 40U)

typedef struct made_file {
    uint64_t bytes;
    uint64_t
        pasted_at; // What was pasted and saved: lines of one letter, before a line of the file.
    uint64_t pasted_bytes;
} made_file;

static void line_make(uint64_t line, uint8_t *to) {
    char number[24];
    (void)snprintf(number, sizeof(number), "%020llu ", (unsigned long long)line);
    memset(to, '.', LINE_BYTES);
    memcpy(to, number, 21);
    to[LINE_BYTES - 1U] = '\n';
}

static void line_paste(uint8_t *to) {
    memset(to, 'p', LINE_BYTES);
    to[LINE_BYTES - 1U] = '\n';
}

static blk_result made_read(
    void *context, uint64_t byte, uint8_t *buffer, uint64_t bytes, uint64_t *read_bytes) {
    const made_file *file = context;
    const uint64_t left = byte < file->bytes ? file->bytes - byte : 0;
    const uint64_t count = bytes < left ? bytes : left;
    uint64_t at = 0;
    while (at < count) {
        uint8_t line[LINE_BYTES];
        const uint64_t place = byte + at;
        const uint64_t inside = place % LINE_BYTES;
        if (place - file->pasted_at < file->pasted_bytes) {
            line_paste(line);
        } else {
            const uint64_t before = place < file->pasted_at ? 0 : file->pasted_bytes;
            line_make((place - before) / LINE_BYTES, line);
        }
        const uint64_t rest = LINE_BYTES - inside < count - at ? LINE_BYTES - inside : count - at;
        memcpy(&buffer[at], &line[inside], (size_t)rest);
        at += rest;
    }
    *read_bytes = count;
    return BLK_OK;
}

static blk_large *made_open(app_memory *memory, made_file *file, uint64_t bytes) {
    *file = (made_file){.bytes = bytes};
    const blk_large_options options = {
        .size = sizeof(options),
        .allocator = app_allocator(memory),
        .read = made_read,
        .read_context = file,
        .file_bytes = bytes,
        .file_bytes_max = bytes,
        .anchors_max = 64,
    };
    blk_large *large = NULL;
    TEST_CHECK(blk_large_create(&options, &large) == BLK_OK);
    return large;
}

static uint64_t number_at(blk_large *large, uint64_t place) {
    char number[24] = "";
    uint64_t copied = 0;
    const blk_text *text = blk_document_text(blk_large_document(large));
    TEST_CHECK(blk_text_read(text, place, (uint8_t *)number, 20, &copied) == BLK_OK);
    TEST_CHECK(copied == 20);
    return strtoull(number, NULL, 10);
}

static void places_over_32_bits(void) {
    app_memory memory = {.allocations = 0};
    made_file file;
    blk_large *large = made_open(&memory, &file, TERA);
    const uint64_t lines[] = {0, 1, 42949672, 42949673, 42949674, 5000000000U, 10995116276U};
    for (uint32_t index = 0; index < sizeof(lines) / sizeof(lines[0]); index += 1) {
        uint64_t place = 0;
        TEST_CHECK(blk_large_show(large, lines[index] * LINE_BYTES, &place) == BLK_OK);
        TEST_CHECK(number_at(large, place) == lines[index]);
        blk_large_place_info info = {.size = sizeof(info)};
        TEST_CHECK(blk_large_place(large, place, &info) == BLK_OK);
        TEST_CHECK(info.byte == lines[index] * LINE_BYTES);
    }
    uint64_t place = 0;
    TEST_CHECK(blk_large_show(large, TERA, &place) == BLK_OK);
    TEST_CHECK(blk_large_show(large, TERA + 1U, &place) == BLK_INVALID);
    TEST_CHECK(blk_large_show_line(large, 5000000000U, &place) == BLK_LARGE_NOT_COUNTED);
    TEST_CHECK(blk_large_destroy(large) == BLK_OK);
    TEST_CHECK(memory.alive == 0);
}

static void copy_is(blk_large *large, uint64_t byte, const char *expected) {
    char copy[64];
    uint64_t copied = 0;
    const uint64_t bytes = strlen(expected);
    TEST_CHECK(blk_large_copy(large, byte, (uint8_t *)copy, bytes, &copied) == BLK_OK);
    TEST_CHECK(copied == bytes);
    TEST_CHECK(memcmp(copy, expected, (size_t)bytes) == 0);
}

static void an_edit_over_32_bits(void) {
    app_memory memory = {.allocations = 0};
    made_file file;
    blk_large *large = made_open(&memory, &file, TERA);
    const uint64_t byte = 5000000000U * LINE_BYTES;
    uint64_t place = 0;
    TEST_CHECK(blk_large_show(large, byte, &place) == BLK_OK);
    const blk_edit edit = {
        .start = place, .end = place + 20U, .text = (const uint8_t *)"other", .text_bytes = 5};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(blk_large_document(large), &command, NULL) == BLK_OK);
    TEST_CHECK(blk_large_edited(large, 0) == BLK_OK);
    copy_is(large, byte, "other ...");
    // What comes after it is 15 bytes before.
    copy_is(large, byte + LINE_BYTES - 15U, "00000000005000000001 ");
    copy_is(large, TERA - 40U - 15U, "........................................");
    // From far away, undo goes there.
    TEST_CHECK(blk_large_show(large, 0, &place) == BLK_OK);
    blk_large_undone undone = {.size = sizeof(undone)};
    TEST_CHECK(blk_large_undo(large, 0, &undone) == BLK_OK);
    TEST_CHECK(number_at(large, undone.start) == 5000000000U);
    copy_is(large, byte, "00000000005000000000 ");
    TEST_CHECK(blk_large_destroy(large) == BLK_OK);
}

static void deleting_over_32_bits(void) {
    app_memory memory = {.allocations = 0};
    made_file file;
    blk_large *large = made_open(&memory, &file, TERA);
    const uint64_t start = 50U * (uint64_t)LINE_BYTES;
    blk_large_erased erased = {
        .size = sizeof(erased), .start = start, .end = 10000000000U * LINE_BYTES};
    blk_result result = BLK_OK;
    while (result == BLK_OK) result = blk_large_erase(large, &erased);
    TEST_CHECK(result == BLK_NOTHING_TO_DO);
    TEST_CHECK(erased.start == start && erased.end == start);
    copy_is(large, start - LINE_BYTES, "00000000000000000049 ");
    copy_is(large, start, "00000000010000000000 ");
    blk_large_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_large_info_get(large, &info) == BLK_OK);
    TEST_CHECK(info.bytes == TERA - ((10000000000U - 50U) * (uint64_t)LINE_BYTES));
    blk_large_undone undone = {.size = sizeof(undone), .is_more = 1};
    while (undone.is_more != 0) TEST_CHECK(blk_large_undo(large, 0, &undone) == BLK_OK);
    TEST_CHECK(blk_large_info_get(large, &info) == BLK_OK);
    TEST_CHECK(info.bytes == TERA);
    TEST_CHECK(info.can_undo == 0);
    copy_is(large, 5000000000U * LINE_BYTES, "00000000005000000000 ");
    TEST_CHECK(blk_large_destroy(large) == BLK_OK);
}

static void finding_over_32_bits(void) {
    app_memory memory = {.allocations = 0};
    made_file file;
    blk_large *large = made_open(&memory, &file, TERA);
    blk_large_find *find = NULL;
    TEST_CHECK(blk_large_find_create(large, &find) == BLK_OK);
    const blk_large_find_options options = {
        .size = sizeof(options),
        .pattern = (const uint8_t *)"5000000321 ",
        .pattern_bytes = 11,
        .from = 5000000000U * LINE_BYTES,
    };
    blk_large_found found = {.size = sizeof(found)};
    TEST_CHECK(blk_large_find_next(find, &options, &found) == BLK_OK);
    TEST_CHECK(found.start == (5000000321U * LINE_BYTES) + 10U);
    TEST_CHECK(found.end == found.start + 11U);
    TEST_CHECK(blk_large_find_destroy(find) == BLK_OK);
    TEST_CHECK(blk_large_destroy(large) == BLK_OK);
}

static void what_an_app_does_wrong(void) {
    app_memory memory = {.allocations = 0};
    made_file file = {.bytes = 1000};
    blk_large_options options = {
        .size = sizeof(options),
        .allocator = app_allocator(&memory),
        .read = made_read,
        .read_context = &file,
        .file_bytes = 1000,
    };
    blk_large *large = NULL;
    options.size += 64U;
    TEST_CHECK(blk_large_create(&options, &large) == BLK_UNSUPPORTED);
    options.size = sizeof(options);
    options.reserved = 1;
    TEST_CHECK(blk_large_create(&options, &large) == BLK_UNSUPPORTED);
    options.reserved = 0;
    options.read = NULL;
    TEST_CHECK(blk_large_create(&options, &large) == BLK_INVALID);
    options.read = made_read;
    options.file_bytes_max = 999;
    TEST_CHECK(blk_large_create(&options, &large) == BLK_INVALID);
    options.file_bytes_max = 0;
    options.window_bytes = 1000;
    TEST_CHECK(blk_large_create(&options, &large) == BLK_INVALID);
    options.window_bytes = 0;
    options.file_bytes = UINT64_MAX;
    TEST_CHECK(blk_large_create(&options, &large) == BLK_INVALID);
    options.file_bytes = 1000;
    // Without memory for one or for the other, nothing stays.
    for (uint32_t fails = 1; fails <= 2; fails += 1) {
        memory = (app_memory){.fails_at = fails};
        TEST_CHECK(blk_large_create(&options, &large) == BLK_OUT_OF_MEMORY);
        TEST_CHECK(memory.alive == 0);
    }
    memory = (app_memory){.fails_at = 0};
    TEST_CHECK(blk_large_create(&options, &large) == BLK_OK);
    uint64_t place = 0;
    uint64_t end = 0;
    TEST_CHECK(blk_large_slide(large, &place, &end) == BLK_INVALID); // It shows nothing yet.
    blk_large_place_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_large_place(large, 0, &info) == BLK_INVALID);
    TEST_CHECK(blk_large_show(large, 0, &place) == BLK_OK);
    end = 1001;
    TEST_CHECK(blk_large_slide(large, &place, &end) == BLK_INVALID);
    TEST_CHECK(blk_large_place(large, 1001, &info) == BLK_INVALID);
    // An answer that is not of its question.
    const blk_large_counts wrong = {.size = sizeof(wrong), .lines = 9, .from = 1, .to = 5};
    TEST_CHECK(blk_large_counted(large, &wrong) == BLK_INVALID);
    TEST_CHECK(blk_large_destroy(large) == BLK_OK);
}

static blk_result made_with(app_memory *memory, uint32_t window, uint64_t edited, uint64_t undo) {
    made_file file = {.bytes = 1000};
    const blk_large_options options = {.size = sizeof(options),
        .window_bytes = window,
        .allocator = app_allocator(memory),
        .read = made_read,
        .read_context = &file,
        .file_bytes = 1000,
        .edited_bytes_max = edited,
        .undo_bytes_max = undo};
    blk_large *large = NULL;
    const blk_result result = blk_large_create(&options, &large);
    if (result == BLK_OK) TEST_CHECK(blk_large_destroy(large) == BLK_OK);
    return result;
}

// The numbers of the header (#602): each one is enough, and one byte less is not.
static void the_least_of_each_limit(void) {
    app_memory memory = {.allocations = 0};
    const uint64_t mib = 1U << 20U;
    TEST_CHECK(made_with(&memory, 0, mib - 1U, 0) == BLK_INVALID);
    TEST_CHECK(made_with(&memory, 0, mib, 0) == BLK_OK);
    // It is as much as the window, whatever that is.
    TEST_CHECK(made_with(&memory, 1U << 18U, (1U << 18U) - 1U, 0) == BLK_INVALID);
    TEST_CHECK(made_with(&memory, 1U << 18U, 1U << 18U, 0) == BLK_OK);
    TEST_CHECK(made_with(&memory, 1U << 21U, mib, 0) == BLK_INVALID);
    TEST_CHECK(made_with(&memory, 1U << 21U, 2U * mib, 0) == BLK_OK);
    TEST_CHECK(made_with(&memory, 0, 0, (1U << 16U) - 1U) == BLK_INVALID);
    TEST_CHECK(made_with(&memory, 0, 0, 1U << 16U) == BLK_OK);
    TEST_CHECK(memory.alive == 0);
}

static void it_waits_for_who_uses_its_document(void) {
    app_memory memory = {.allocations = 0};
    made_file file;
    blk_large *large = made_open(&memory, &file, 1000);
    blk_snapshot *snapshot = NULL;
    TEST_CHECK(blk_snapshot_take(blk_large_document(large), &snapshot) == BLK_OK);
    TEST_CHECK(blk_large_destroy(large) == BLK_BUSY);
    uint64_t place = 0;
    TEST_CHECK(blk_large_show(large, 500, &place) == BLK_OK);
    TEST_CHECK(number_at(large, place) == 5);
    blk_snapshot_release(snapshot);
    TEST_CHECK(blk_large_destroy(large) == BLK_OK);
    TEST_CHECK(blk_large_destroy(NULL) == BLK_OK);
    TEST_CHECK(memory.alive == 0);
}

// Nearly all of the file is replaced with nothing, and each page has only a short line. A screen of
// many rows has more of these pages than of any other ones, and it goes down until the end.
#define SHORT_PAGES 400U
#define SHORT_PAGE_BYTES 65536U
#define SHORT_LINE_BYTES 12U
#define SHORT_ROWS 200U

static blk_result short_read(
    void *context, uint64_t byte, uint8_t *buffer, uint64_t bytes, uint64_t *read_bytes) {
    (void)context;
    const uint64_t left = ((uint64_t)SHORT_PAGES * SHORT_PAGE_BYTES) - byte;
    *read_bytes = bytes < left ? bytes : left;
    for (uint64_t index = 0; index < *read_bytes; index += 1) {
        const uint64_t at = (byte + index) % SHORT_PAGE_BYTES;
        const bool is_end = at == SHORT_LINE_BYTES - 1U || at % 4096U == 4095U;
        buffer[index] = is_end ? '\n' : (at < SHORT_LINE_BYTES ? 'x' : 'a');
    }
    return BLK_OK;
}

static void short_replace(blk_large *large, uint32_t bytes) {
    static uint8_t text[4096];
    memset(text, 'a', sizeof(text));
    text[bytes - 1U] = '\n';
    blk_large_find *find = NULL;
    TEST_CHECK(blk_large_find_create(large, &find) == BLK_OK);
    const blk_large_find_options options = {
        .size = sizeof(options), .pattern = text, .pattern_bytes = bytes, .pages = 1000};
    blk_large_replaced replaced = {.size = sizeof(replaced)};
    blk_result result = BLK_OK;
    while (result == BLK_OK) result = blk_large_replace(find, &options, NULL, 0, &replaced);
    TEST_CHECK(result == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_large_find_destroy(find) == BLK_OK);
}

static void pages_that_have_a_short_line(void) {
    app_memory memory = {.alive = 0};
    const blk_large_options options = {
        .size = sizeof(options),
        .allocator = app_allocator(&memory),
        .read = short_read,
        .file_bytes = (uint64_t)SHORT_PAGES * SHORT_PAGE_BYTES,
        .undo_bytes_max = 64ULL << 20U,
    };
    blk_large *large = NULL;
    TEST_CHECK(blk_large_create(&options, &large) == BLK_OK);
    short_replace(large, 4096);
    short_replace(large, 4096U - SHORT_LINE_BYTES);
    blk_large_info info = {.size = sizeof(info)};
    uint64_t start = 0;
    TEST_CHECK(blk_large_show(large, 0, &start) == BLK_OK);
    TEST_CHECK(blk_large_info_get(large, &info) == BLK_OK);
    TEST_CHECK(info.bytes == (uint64_t)SHORT_PAGES * SHORT_LINE_BYTES);
    // Five rows down in each frame, until the last row is on the screen.
    const uint64_t screen = (uint64_t)SHORT_ROWS * SHORT_LINE_BYTES;
    for (uint32_t row = 0; row <= SHORT_PAGES - SHORT_ROWS; row += 5U) {
        uint64_t end = start + screen;
        const uint64_t all = blk_text_end(blk_document_text(blk_large_document(large))).byte;
        TEST_CHECK(end <= all);
        blk_result result = BLK_OK;
        while (result == BLK_OK) result = blk_large_slide(large, &start, &end);
        TEST_CHECK(result == BLK_NOTHING_TO_DO);
        TEST_CHECK(blk_large_info_get(large, &info) == BLK_OK);
        TEST_CHECK(info.window_start + start == (uint64_t)row * SHORT_LINE_BYTES);
        start += 5U * (uint64_t)SHORT_LINE_BYTES;
    }
    TEST_CHECK(info.window_end == info.bytes);
    TEST_CHECK(blk_large_destroy(large) == BLK_OK);
    TEST_CHECK(memory.alive == 0);
}

// Pasting -----------------------------------------------------------------------------------------

#define PASTED_AT 5000000U

static blk_result paste(blk_large *large, uint64_t start, uint64_t end, uint32_t bytes) {
    static uint8_t text[900000];
    TEST_CHECK(bytes <= sizeof(text) && bytes % LINE_BYTES == 0);
    for (uint32_t at = 0; at < bytes; at += LINE_BYTES) line_paste(&text[at]);
    const blk_edit edit = {.start = start, .end = end, .text = text, .text_bytes = bytes};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    const blk_result result = blk_document_edit(blk_large_document(large), &command, NULL);
    return result == BLK_OK ? blk_large_edited(large, 0) : result;
}

// As before a frame of an app, with a screen that starts at a byte that is in the window. Where
// that is in the document then: what was before it may have left with the last paste.
static uint64_t frame_slide(blk_large *large, uint64_t byte) {
    blk_large_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_large_info_get(large, &info) == BLK_OK);
    uint64_t start = byte - info.window_start;
    uint64_t end = start + 2000U;
    blk_result result = BLK_OK;
    for (uint32_t turn = 0; result == BLK_OK; turn += 1) {
        TEST_CHECK(turn < 1000);
        result = blk_large_slide(large, &start, &end);
    }
    TEST_CHECK(result == BLK_NOTHING_TO_DO);
    return start;
}

// Every byte, as it would be saved.
static void copy_is_made(blk_large *large, made_file *file) {
    static uint8_t copy[1048576];
    static uint8_t made[sizeof(copy)];
    uint64_t copied = 1;
    for (uint64_t byte = 0; copied > 0; byte += copied) {
        uint64_t count = 0;
        TEST_CHECK(blk_large_copy(large, byte, copy, sizeof(copy), &copied) == BLK_OK);
        TEST_CHECK(made_read(file, byte, made, copied, &count) == BLK_OK);
        TEST_CHECK(count == copied && memcmp(copy, made, (size_t)copied) == 0);
        TEST_CHECK(copied > 0 || byte == file->bytes);
    }
}

// The window has twice its text at most, and what is pasted in one place makes it longer. All the
// room for edits can be used, and saving gives it back.
static void many_pastes_in_one_place(void) {
    static const uint32_t sizes[] = {100000, 300000, 700000};
    for (uint32_t kind = 0; kind < sizeof(sizes) / sizeof(sizes[0]); kind += 1) {
        app_memory memory = {.alive = 0};
        made_file file;
        blk_large *large = made_open(&memory, &file, 1U << 30U);
        file.bytes = 20000000;
        TEST_CHECK(blk_large_file_set(large, file.bytes, BLK_LARGE_IS_REPLACED) == BLK_OK);
        blk_large_info info = {.size = sizeof(info)};
        uint64_t place = 0;
        file.pasted_at = PASTED_AT;
        for (uint32_t turn = 0; turn < 2; turn += 1) {
            TEST_CHECK(blk_large_show(large, PASTED_AT, &place) == BLK_OK);
            place = frame_slide(large, PASTED_AT);
            uint64_t pasted = 0;
            blk_result result = paste(large, place, place, sizes[kind]);
            while (result == BLK_OK) {
                pasted += sizes[kind];
                place = frame_slide(large, PASTED_AT + pasted);
                result = paste(large, place, place, sizes[kind]);
            }
            TEST_CHECK(result == BLK_LIMIT_REACHED);
            TEST_CHECK(blk_large_info_get(large, &info) == BLK_OK);
            // What the window has needs room too, when it leaves.
            TEST_CHECK(info.edited_bytes_left < (2U << 20U) + sizes[kind]);
            TEST_CHECK(pasted > 12U << 20U);
            // The file that is saved is another one, but nothing reads the old one from here on.
            file.pasted_bytes += pasted;
            file.bytes += pasted;
            TEST_CHECK(info.bytes == file.bytes);
            TEST_CHECK(blk_large_saved(large, info.edits) == BLK_OK);
            copy_is_made(large, &file);
        }
        TEST_CHECK(blk_large_destroy(large) == BLK_OK);
        TEST_CHECK(memory.alive == 0);
    }
}

static void whole_undo(blk_large *large, uint32_t is_redo) {
    blk_large_undone undone = {.size = sizeof(undone), .is_more = 1};
    while (undone.is_more != 0) TEST_CHECK(blk_large_undo(large, is_redo, &undone) == BLK_OK);
}

// Each turn leaves pages without text between the others.
static void a_part_of_a_paste_goes_and_comes_back(void) {
    static const uint32_t sizes[] = {500000, 900000};
    for (uint32_t kind = 0; kind < sizeof(sizes) / sizeof(sizes[0]); kind += 1) {
        app_memory memory = {.alive = 0};
        made_file file;
        const uint32_t bytes = sizes[kind];
        blk_large *large = made_open(&memory, &file, 20000000);
        uint64_t place = 0;
        TEST_CHECK(blk_large_show(large, PASTED_AT, &place) == BLK_OK);
        TEST_CHECK(paste(large, place, place, bytes) == BLK_OK);
        TEST_CHECK(blk_large_show(large, PASTED_AT + (bytes / 20U), &place) == BLK_OK);
        TEST_CHECK(paste(large, place, place + ((uint64_t)bytes / 10U * 9U), 0) == BLK_OK);
        for (uint32_t turn = 0; turn < 60; turn += 1) {
            whole_undo(large, 0);
            whole_undo(large, 1);
        }
        whole_undo(large, 0);
        whole_undo(large, 0);
        copy_is_made(large, &file);
        whole_undo(large, 1);
        file = (made_file){
            .bytes = file.bytes + bytes, .pasted_at = PASTED_AT, .pasted_bytes = bytes};
        blk_large_info info = {.size = sizeof(info)};
        TEST_CHECK(blk_large_info_get(large, &info) == BLK_OK);
        TEST_CHECK(info.bytes == file.bytes);
        TEST_CHECK(blk_large_destroy(large) == BLK_OK);
        TEST_CHECK(memory.alive == 0);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(places_over_32_bits),
        TEST_CASE(an_edit_over_32_bits),
        TEST_CASE(deleting_over_32_bits),
        TEST_CASE(finding_over_32_bits),
        TEST_CASE(what_an_app_does_wrong),
        TEST_CASE(the_least_of_each_limit),
        TEST_CASE(it_waits_for_who_uses_its_document),
        TEST_CASE(pages_that_have_a_short_line),
        TEST_CASE(many_pastes_in_one_place),
        TEST_CASE(a_part_of_a_paste_goes_and_comes_back),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

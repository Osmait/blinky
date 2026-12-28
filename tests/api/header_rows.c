#include "api/header_rows.h"

#include "api/header_names.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define NEWER_BYTES 64U // More than what the library of `cmake/grown.cmake` has.

static bool is_piece(const header_name *one) {
    return strcmp(one->type, "blk_piece") == 0;
}

blk_result header_found(uint32_t found) {
    return found > 0 ? BLK_OK : BLK_INVALID;
}

// Texts ------------------------------------------------------------------------------------------

static void pieces_are_all(const char *header, const header_piece *rows, uint32_t count) {
    static header_names names;
    header_names_read(&names, header);
    uint32_t used = 0;
    for (uint32_t index = 0; index < names.count; index += 1) {
        const header_name *one = &names.all[index];
        if (!is_piece(one)) continue;
        uint32_t found = 0;
        for (uint32_t at = 0; at < count; at += 1) {
            const header_piece *row = &rows[at];
            if (strcmp(row->owner, one->owner) != 0 || strcmp(row->name, one->name) != 0) continue;
            TEST_CHECK(!one->is_answer || row->kind == HEADER_ANSWER);
            found += 1;
        }
        if (found != 1) test_fail(one->name, one->owner, 0);
        used += found;
    }
    TEST_CHECK(used == count); // None is of something that the header no longer has.
}

void header_pieces_check(const header_world *world, const header_piece *rows, uint32_t count) {
    static const uint8_t broken[] = {'a', 0xFF, 0xFE, 'b'};
    pieces_are_all(world->header, rows, count);
    for (uint32_t at = 0; at < count; at += 1) {
        const header_piece *row = &rows[at];
        if (row->kind == HEADER_ANSWER) continue;
        world->open();
        const blk_piece without = {.text = NULL, .text_bytes = 4};
        if (row->give(without) != BLK_INVALID) test_fail("without letters", row->name, at);
        const blk_piece other = {.text = broken, .text_bytes = sizeof(broken)};
        if (row->give(other) != BLK_INVALID) test_fail("not UTF-8", row->name, at);
        // It was refused for its letters, and for nothing else.
        const blk_piece good = {
            .text = (const uint8_t *)row->good, .text_bytes = strlen(row->good)};
        if (row->give(good) != BLK_OK) test_fail(row->good, row->name, at);
        world->close();
    }
}

// Structs ----------------------------------------------------------------------------------------

static void structs_are_all(const char *header, const header_struct *rows, uint32_t count) {
    static header_names names;
    header_names_read(&names, header);
    uint32_t used = 0;
    for (uint32_t index = 0; index < names.count; index += 1) {
        const header_name *one = &names.all[index];
        if (is_piece(one)) continue;
        bool is_there = false;
        for (uint32_t at = 0; at < count && !is_there; at += 1) {
            is_there = strcmp(rows[at].owner, one->owner) == 0 &&
                       strcmp(rows[at].name, one->name) == 0 &&
                       strcmp(rows[at].type, one->type) == 0;
        }
        if (!is_there) test_fail(one->name, one->owner, 0);
        used += 1;
    }
    TEST_CHECK(used == count);
}

// In a block of its own, so ASan sees any byte after its end. Full of `fill`, as with zeros nothing
// else than its size is a reason to refuse it.
static void struct_check(
    const header_struct *row, uint32_t bytes, uint8_t fill, blk_result expected) {
    uint8_t *made = malloc(bytes);
    TEST_CHECK(made != NULL);
    (void)memset(made, fill, bytes);
    (void)memcpy(made, &bytes, sizeof(bytes));
    if (row->give(made) != expected) test_fail(row->name, row->owner, bytes);
    TEST_CHECK(memcmp(made, &bytes, sizeof(bytes)) == 0);
    for (uint32_t at = sizeof(bytes); at < bytes; at += 1) TEST_CHECK(made[at] == fill);
    free(made);
}

void header_structs_check(const header_world *world, const header_struct *rows, uint32_t count) {
    static const uint8_t fills[] = {0xA5, 0};
    structs_are_all(world->header, rows, count);
    for (uint32_t at = 0; at < count; at += 1) {
        for (uint32_t index = 0; index < sizeof(fills); index += 1) {
            world->open();
            struct_check(
                &rows[at], rows[at].now_bytes + NEWER_BYTES, fills[index], BLK_UNSUPPORTED);
            struct_check(&rows[at], sizeof(uint32_t), fills[index], BLK_INVALID);
            world->close();
        }
    }
}

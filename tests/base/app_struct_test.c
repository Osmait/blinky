#include "base/app_struct.h"

#include "base/memory.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define OLD_BYTES 16U

// The same struct in three versions: the first one, the one that this library knows, and a later
// one.
typedef struct thing_first {
    uint32_t size;
    uint32_t count;
    uint64_t place;
} thing_first;

typedef struct blk_thing {
    uint32_t size;
    uint32_t count;
    uint64_t place;
    uint64_t more;
} blk_thing;

typedef struct thing_next {
    uint32_t size;
    uint32_t count;
    uint64_t place;
    uint64_t more;
    uint64_t most;
} thing_next;

BK_APP_STRUCT_GROWN(thing, place, OLD_BYTES, more)

// The struct of an app of some version, and after it memory that nobody may touch.
typedef struct app {
    union {
        thing_first first;
        blk_thing now;
        thing_next next;
        uint8_t bytes[128];
    } given;
} app;

static app app_with(uint32_t size) {
    app self;
    for (uint32_t at = 0; at < sizeof(self.given.bytes); at += 1) self.given.bytes[at] = 0xAA;
    self.given.next = (thing_next){.size = size, .count = 3, .place = 5, .more = 7, .most = 9};
    return self;
}

static void app_close(app *self, uint32_t size) {
    bk_memory_forbid(&self->given.bytes[size], sizeof(self->given.bytes) - size);
}

static void app_open(app *self) {
    bk_memory_allow(self->given.bytes, sizeof(self->given.bytes));
}

static void an_older_app_has_zeros_in_what_it_does_not_know(void) {
    app older = app_with(sizeof(thing_first));
    app_close(&older, sizeof(thing_first));
    blk_thing own;
    TEST_CHECK(bk_app_thing_fits(&older.given.now) == BLK_OK);
    TEST_CHECK(bk_app_thing_read(&own, &older.given.now) == BLK_OK);
    TEST_CHECK(own.count == 3);
    TEST_CHECK(own.place == 5);
    TEST_CHECK(own.more == 0);
    app_open(&older);
}

static void an_app_of_now_gives_everything(void) {
    app same = app_with(sizeof(blk_thing));
    app_close(&same, sizeof(blk_thing));
    blk_thing own;
    TEST_CHECK(bk_app_thing_read(&own, &same.given.now) == BLK_OK);
    TEST_CHECK(own.count == 3);
    TEST_CHECK(own.more == 7);
    app_open(&same);
}

// What it asks for may be something that this library does not do.
static void a_newer_app_is_refused(void) {
    app newer = app_with(sizeof(thing_next));
    app_close(&newer, sizeof(thing_next));
    blk_thing own = {.count = 1};
    TEST_CHECK(bk_app_thing_fits(&newer.given.now) == BLK_UNSUPPORTED);
    TEST_CHECK(bk_app_thing_read(&own, &newer.given.now) == BLK_UNSUPPORTED);
    TEST_CHECK(own.size == 0);
    TEST_CHECK(own.count == 0);
    app_open(&newer);
}

static void nothing_is_before_the_first_version(void) {
    static const uint32_t sizes[] = {0, 1, 4, 8, sizeof(thing_first) - 1U, UINT32_MAX};
    for (uint32_t index = 0; index < sizeof(sizes) / sizeof(sizes[0]); index += 1) {
        app wrong = app_with(sizes[index]);
        // Only its `size` is looked at.
        app_close(&wrong, sizeof(uint64_t));
        blk_thing own;
        const blk_result expected = sizes[index] > sizeof(blk_thing) ? BLK_UNSUPPORTED
                                                                     : BLK_INVALID;
        TEST_CHECK(bk_app_thing_fits(&wrong.given.now) == expected);
        TEST_CHECK(bk_app_thing_read(&own, &wrong.given.now) == expected);
        app_open(&wrong);
    }
}

static void an_answer_stops_where_the_one_of_the_app_ends(void) {
    const blk_thing own = {.count = 30, .place = 50, .more = 70};
    app older = app_with(sizeof(thing_first));
    app_close(&older, sizeof(thing_first));
    bk_app_thing_write(&older.given.now, &own);
    TEST_CHECK(older.given.first.size == sizeof(thing_first));
    TEST_CHECK(older.given.first.count == 30);
    TEST_CHECK(older.given.first.place == 50);
    app_open(&older);
    // Also without a sanitizer.
    TEST_CHECK(older.given.now.more == 7);
    app same = app_with(sizeof(blk_thing));
    app_close(&same, sizeof(blk_thing));
    bk_app_thing_write(&same.given.now, &own);
    TEST_CHECK(same.given.now.size == sizeof(blk_thing));
    TEST_CHECK(same.given.now.more == 70);
    app_open(&same);
    TEST_CHECK(same.given.next.most == 9);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(an_older_app_has_zeros_in_what_it_does_not_know),
        TEST_CASE(an_app_of_now_gives_everything),
        TEST_CASE(a_newer_app_is_refused),
        TEST_CASE(nothing_is_before_the_first_version),
        TEST_CASE(an_answer_stops_where_the_one_of_the_app_ends),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

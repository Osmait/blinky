// Who gets more room when a document does: all of them, or none.
#include "text/growers.h"

#include "base/result.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct part {
    bk_grower grower;
    bk_result result; // Of its first step.
    uint64_t wanted;
    uint32_t prepared;
    uint32_t good;
    uint32_t bad;
} part;

static bk_result part_prepare(void *context, uint64_t text_bytes_max) {
    part *self = context;
    self->prepared += 1;
    self->wanted = text_bytes_max;
    return self->result;
}

static void part_finish(void *context, bool is_good) {
    part *self = context;
    if (is_good) {
        self->good += 1;
    } else {
        self->bad += 1;
    }
}

static void part_open(part *self, bk_document *document) {
    *self = (part){.grower = {.context = self, .prepare = part_prepare, .finish = part_finish}};
    bk_growers_add(document, &self->grower);
}

static void all_of_them_grow(void) {
    app_memory memory = {.alive = 0};
    bk_document *document = app_document(&memory, "a", 1000);
    part parts[3];
    for (uint32_t at = 0; at < 3; at += 1) part_open(&parts[at], document);
    TEST_CHECK(bk_document_reserve(document, 24) == BK_OK);
    for (uint32_t at = 0; at < 3; at += 1) {
        TEST_CHECK(parts[at].prepared == 1 && parts[at].wanted == 1024);
        TEST_CHECK(parts[at].good == 1 && parts[at].bad == 0);
    }
    // The ones that left, from the middle and from the ends, hear nothing.
    bk_growers_remove(document, &parts[1].grower);
    TEST_CHECK(bk_document_reserve(document, 1) == BK_OK);
    TEST_CHECK(parts[0].good == 2 && parts[1].good == 1 && parts[2].good == 2);
    bk_growers_remove(document, &parts[2].grower);
    bk_growers_remove(document, &parts[0].grower);
    TEST_CHECK(bk_document_reserve(document, 1) == BK_OK);
    TEST_CHECK(parts[0].good == 2 && parts[2].good == 2);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void if_one_cannot_nobody_does(void) {
    app_memory memory = {.alive = 0};
    bk_document *document = app_document(&memory, "a", 1000);
    part parts[3];
    for (uint32_t at = 0; at < 3; at += 1) part_open(&parts[at], document);
    parts[1].result = BK_OUT_OF_MEMORY;
    TEST_CHECK(bk_document_reserve(document, 24) == BK_OUT_OF_MEMORY);
    TEST_CHECK(document->limits.text_bytes_max == 1000);
    for (uint32_t at = 0; at < 3; at += 1) TEST_CHECK(parts[at].good == 0 && parts[at].bad == 1);
    // The document itself is the one that cannot.
    parts[1].result = BK_OK;
    memory.fails_at = memory.allocations + 1U;
    TEST_CHECK(bk_document_reserve(document, 24) == BK_OUT_OF_MEMORY);
    TEST_CHECK(document->limits.text_bytes_max == 1000);
    for (uint32_t at = 0; at < 3; at += 1) TEST_CHECK(parts[at].good == 0 && parts[at].bad == 2);
    // What no document may have is refused before anybody asks for memory.
    const uint32_t prepared = parts[0].prepared;
    TEST_CHECK(bk_document_reserve(document, UINT32_MAX) == BK_LIMIT_REACHED);
    TEST_CHECK(parts[0].prepared == prepared);
    for (uint32_t at = 0; at < 3; at += 1) bk_growers_remove(document, &parts[at].grower);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(all_of_them_grow), TEST_CASE(if_one_cannot_nobody_does)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

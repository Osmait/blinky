// What the client of language servers does with four times as many requests or registrations,
// counted as in `growth_test`.
#define BLK_UNSTABLE
#include "blinky_lsp.h"

#include "growth.h"

#include "blinky.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define COUNT 1000U
#define TIMES 4U
#define MESSAGE_BYTES_MAX (1U << 20U)
#define HEADER_BYTES 64U

static app_memory memory;
static char message[HEADER_BYTES + MESSAGE_BYTES_MAX];
static uint32_t message_bytes;

static void message_add(const char *text) {
    const size_t bytes = strlen(text);
    TEST_CHECK(message_bytes + bytes < MESSAGE_BYTES_MAX);
    // Its size says where it ends.
    // NOLINTNEXTLINE(bugprone-not-null-terminated-result)
    memcpy(&message[HEADER_BYTES + message_bytes], text, bytes);
    message_bytes += (uint32_t)bytes;
}

// The server says what was added, and the client has one event.
static blk_lsp_event message_say(blk_lsp *lsp) {
    char header[HEADER_BYTES];
    const int size = snprintf(header, sizeof(header), "Content-Length: %u\r\n\r\n", message_bytes);
    TEST_CHECK(size > 0 && (uint32_t)size < HEADER_BYTES);
    char *start = &message[HEADER_BYTES - (uint32_t)size];
    memcpy(start, header, (size_t)size);
    const uint64_t bytes = (uint64_t)size + message_bytes;
    uint64_t taken = 0;
    blk_lsp_event event = {.size = sizeof(event)};
    TEST_CHECK(blk_lsp_read(lsp, (const uint8_t *)start, bytes, &taken, &event) == BLK_OK);
    TEST_CHECK(taken == bytes);
    message_bytes = 0;
    uint32_t pending = 0;
    (void)blk_lsp_pending(lsp, &pending);
    TEST_CHECK(blk_lsp_sent(lsp, pending) == BLK_OK);
    return event;
}

static blk_lsp *client_open(uint32_t count) {
    const blk_lsp_options options = {.size = sizeof(options),
        .message_bytes_max = MESSAGE_BYTES_MAX,
        .requests_max = count,
        .registrations_max = count,
        .allocator = app_allocator(&memory)};
    blk_lsp *lsp = NULL;
    TEST_CHECK(blk_lsp_create(&options, &lsp) == BLK_OK);
    const blk_lsp_start start = {.size = sizeof(start)};
    TEST_CHECK(blk_lsp_start_server(lsp, &start) == BLK_OK);
    message_add("{\"id\":1,\"result\":{\"capabilities\":{\"hoverProvider\":true}}}");
    TEST_CHECK(message_say(lsp).kind == BLK_LSP_READY);
    return lsp;
}

// Each request that waits has its event when the server is not there.
static uint64_t work_of_an_end(uint32_t count) {
    blk_lsp *lsp = client_open(count);
    const blk_piece params = {.text = (const uint8_t *)"{}", .text_bytes = 2};
    for (uint32_t tag = 0; tag < count; tag += 1) {
        uint32_t request = 0;
        TEST_CHECK(blk_lsp_ask(lsp, BLK_LSP_TEXT_DOCUMENT_HOVER, params, tag, &request) == BLK_OK);
    }
    blk_lsp_lose(lsp);
    growth_work_start();
    uint32_t failed = 0;
    blk_lsp_event event = {.size = sizeof(event), .kind = BLK_LSP_FAILED};
    while (event.kind == BLK_LSP_FAILED) {
        uint64_t taken = 0;
        TEST_CHECK(blk_lsp_read(lsp, NULL, 0, &taken, &event) == BLK_OK);
        if (event.kind == BLK_LSP_FAILED) failed += 1;
    }
    const uint64_t work = growth_work();
    TEST_CHECK(event.kind == BLK_LSP_LOST && failed == count);
    blk_lsp_destroy(lsp);
    return work;
}

// `first` and `times` say the number of each one: 0 and 1 are all of them in their order.
static void registrations_add(
    const char *method, const char *list, uint32_t count, uint32_t first, uint32_t times) {
    char text[128];
    (void)snprintf(text, sizeof(text), "{\"id\":7,\"method\":\"client/%s\",\"params\":{\"%s\":[",
        method, list);
    message_add(text);
    for (uint32_t index = 0; index < count; index += 1) {
        (void)snprintf(text, sizeof(text), "%s{\"id\":\"%u\",\"method\":\"textDocument/hover\"}",
            index > 0 ? "," : "", (first + (index * times)) % count);
        message_add(text);
    }
    message_add("]}}");
}

static uint64_t work_of_adding(uint32_t count, uint32_t times) {
    blk_lsp *lsp = client_open(count);
    registrations_add("registerCapability", "registrations", count, 0, times);
    growth_work_start();
    TEST_CHECK(message_say(lsp).code == 0);
    const uint64_t work = growth_work();
    blk_lsp_destroy(lsp);
    return work;
}

static uint64_t work_of_registering(uint32_t count) {
    return work_of_adding(count, 1);
}

// Each one takes the place of the one before.
static uint64_t work_of_one_again(uint32_t count) {
    return work_of_adding(count, 0);
}

static uint64_t work_of_removing(uint32_t count, uint32_t first, uint32_t times) {
    blk_lsp *lsp = client_open(count);
    registrations_add("registerCapability", "registrations", count, 0, 1);
    TEST_CHECK(message_say(lsp).code == 0);
    registrations_add("unregisterCapability", "unregisterations", count, first, times);
    growth_work_start();
    TEST_CHECK(message_say(lsp).code == 0);
    const uint64_t work = growth_work();
    blk_lsp_destroy(lsp);
    return work;
}

static uint64_t work_of_taking_back(uint32_t count) {
    return work_of_removing(count, 0, 1);
}

static uint64_t work_from_the_last_one(uint32_t count) {
    return work_of_removing(count, count - 1U, count - 1U);
}

static void with_four_times_as_many(void) {
    static const struct {
        const char *name;
        uint64_t (*work)(uint32_t count);
    } rows[] = {
        {"the server is lost", work_of_an_end},
        {"it registers", work_of_registering},
        {"it registers the same one again", work_of_one_again},
        {"it takes back what it registered", work_of_taking_back},
        {"it takes it back from the last one", work_from_the_last_one},
    };
    bool are_right = true;
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        const uint64_t small = rows[index].work(COUNT);
        const uint64_t large = rows[index].work(COUNT * TIMES);
        if (large <= small * TIMES * 5U / 4U) continue;
        (void)fprintf(stderr, "%s: %llu, and %llu with %u times as many\n", rows[index].name,
            (unsigned long long)small, (unsigned long long)large, TIMES);
        are_right = false;
    }
    TEST_CHECK(are_right);
    TEST_CHECK(memory.alive == 0);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(with_four_times_as_many),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

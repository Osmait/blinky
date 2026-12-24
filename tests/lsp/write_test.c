#include "lsp/write.h"

#include "lsp/frame.h"
#include "lsp/json.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define ROOM_BYTES 6000U

static uint8_t room[ROOM_BYTES];

static void one_message(void) {
    bk_lsp_write self = bk_lsp_write_create(room, ROOM_BYTES);
    bk_lsp_write_begin(&self);
    bk_lsp_write_mark(&self, '{');
    bk_lsp_write_key(&self, "id");
    bk_lsp_write_integer(&self, 7);
    bk_lsp_write_key(&self, "list");
    bk_lsp_write_mark(&self, '[');
    bk_lsp_write_integer(&self, INT64_MIN);
    bk_lsp_write_integer(&self, INT64_MAX);
    bk_lsp_write_bool(&self, true);
    bk_lsp_write_bool(&self, false);
    bk_lsp_write_raw(&self, (const uint8_t *)"null", 4);
    bk_lsp_write_mark(&self, '{');
    bk_lsp_write_mark(&self, '}');
    bk_lsp_write_mark(&self, ']');
    bk_lsp_write_key(&self, "text");
    bk_lsp_write_text_open(&self);
    bk_lsp_write_text_part(&self, (const uint8_t *)"a\"\\\n", 4);
    bk_lsp_write_text_part(&self, (const uint8_t *)"\r\t\x01\x1F\xC3\xB1", 6);
    bk_lsp_write_text_close(&self);
    bk_lsp_write_key(&self, "name");
    bk_lsp_write_name(&self, "x");
    bk_lsp_write_mark(&self, '}');
    TEST_CHECK(bk_lsp_write_end(&self));
    static const char body[] =
        "{\"id\":7,\"list\":[-9223372036854775808,9223372036854775807,"
        "true,false,null,{}],\"text\":\"a\\\"\\\\\\n\\r\\t\\u0001\\u001f\xC3\xB1\","
        "\"name\":\"x\"}";
    uint32_t bytes = 0;
    const uint8_t *pending = bk_lsp_write_pending(&self, &bytes);
    const uint32_t body_bytes = sizeof(body) - 1U;
    const uint32_t head_bytes = bytes - body_bytes;
    // Its length is written with its digits and nothing else. clangd reads one that starts with a
    // zero as octal, and rust-analyzer does not understand more than one blank.
    static const char head[] = "Content-Length: 123\r\n\r\n";
    TEST_CHECK(head_bytes == sizeof(head) - 1U);
    TEST_CHECK(memcmp(pending, head, sizeof(head) - 1U) == 0);
    TEST_CHECK(bytes > body_bytes && memcmp(&pending[head_bytes], body, body_bytes) == 0);
}

static bool message(bk_lsp_write *self, uint32_t number, uint32_t letters) {
    static uint8_t text[ROOM_BYTES];
    (void)memset(text, '\n', sizeof(text));
    bk_lsp_write_begin(self);
    bk_lsp_write_mark(self, '[');
    bk_lsp_write_integer(self, number);
    bk_lsp_write_text(self, text, letters);
    bk_lsp_write_mark(self, ']');
    return bk_lsp_write_end(self);
}

// What a text takes is counted as it is written.
static void counted(void) {
    for (uint32_t letter = 0; letter < 128; letter += 1) {
        const uint8_t text[3] = {'a', (uint8_t)letter, 'b'};
        bk_lsp_write self = bk_lsp_write_plain(room, ROOM_BYTES);
        bk_lsp_write_text(&self, text, 3);
        TEST_CHECK(self.at == bk_lsp_write_text_bytes(text, 3) + 2U);
    }
}

// What does not fit leaves no trace, and what is before it stays.
static void full(void) {
    bk_lsp_write self = bk_lsp_write_create(room, ROOM_BYTES);
    TEST_CHECK(message(&self, 1, 10));
    uint32_t before = 0;
    (void)bk_lsp_write_pending(&self, &before);
    TEST_CHECK(!message(&self, 2, ROOM_BYTES / 2U));
    uint32_t after = 0;
    (void)bk_lsp_write_pending(&self, &after);
    TEST_CHECK(before == after);
    TEST_CHECK(message(&self, 3, 10));
    // Once all of it is sent, all of the room is there again.
    (void)bk_lsp_write_pending(&self, &after);
    bk_lsp_write_sent(&self, after);
    TEST_CHECK(message(&self, 4, (ROOM_BYTES - 50U) / 2U));
}

// They arrive in order and whole, sent in parts of any size while others are written.
static void sent_in_parts(void) {
    static uint8_t body[ROOM_BYTES];
    static bk_json_node nodes[16];
    test_random random = {.state = 72};
    bk_lsp_write self = bk_lsp_write_create(room, ROOM_BYTES);
    bk_lsp_frame frame = bk_lsp_frame_create(body, ROOM_BYTES);
    static uint32_t letters[4096];
    uint32_t written = 0;
    uint32_t read = 0;
    while (written < 4096) {
        letters[written] = test_random_next(&random) % 600U;
        if (message(&self, written, letters[written])) written += 1;
        uint32_t bytes = 0;
        const uint8_t *pending = bk_lsp_write_pending(&self, &bytes);
        const uint32_t part = test_random_next(&random) % (bytes + 1U);
        uint32_t at = 0;
        while (at < part) {
            uint32_t taken = 0;
            const bk_lsp_framed framed = bk_lsp_frame_read(&frame, &pending[at], part - at, &taken);
            at += taken;
            if (framed == BK_LSP_FRAMED_MORE) continue;
            TEST_CHECK(framed == BK_LSP_FRAMED_MESSAGE);
            bk_json value = {
                .text = body, .text_bytes = frame.body_bytes, .nodes = nodes, .nodes_max = 16};
            TEST_CHECK(bk_json_read(&value) == BK_JSON_OK);
            int64_t number = 0;
            TEST_CHECK(bk_json_integer(&value, 1, &number) && number == read);
            TEST_CHECK(nodes[2].count == letters[read]);
            read += 1;
        }
        bk_lsp_write_sent(&self, part);
    }
    TEST_CHECK(read > 3000);
}

// A message is refused only if it is larger than all that is free, wherever that is.
static void all_the_room(void) {
    for (uint32_t sent = 1; sent < 5000; sent += 97) {
        for (uint32_t more = 0; more < 2; more += 1) {
            bk_lsp_write self = bk_lsp_write_create(room, ROOM_BYTES);
            TEST_CHECK(message(&self, 1, 2480)); // Each letter takes two.
            uint32_t pending = 0;
            (void)bk_lsp_write_pending(&self, &pending);
            TEST_CHECK(pending > 4960 && pending < 5000);
            static uint8_t before[ROOM_BYTES];
            const uint32_t gone = sent < pending ? sent : pending;
            bk_lsp_write_sent(&self, gone);
            const uint8_t *left = bk_lsp_write_pending(&self, &pending);
            (void)memcpy(before, left, pending);
            // The head takes 30 bytes until its length is known, and `[1,""]` takes 6.
            const uint32_t letters = ((ROOM_BYTES - pending - 36U) / 2U) + more;
            TEST_CHECK(message(&self, 2, letters) == (more == 0));
            uint32_t after = 0;
            left = bk_lsp_write_pending(&self, &after);
            TEST_CHECK(memcmp(left, before, pending) == 0);
            TEST_CHECK(more == 0 ? after > pending : after == pending);
            if (more > 0) continue;
            bk_lsp_frame frame = bk_lsp_frame_create(before, ROOM_BYTES);
            uint32_t taken = 0;
            TEST_CHECK(bk_lsp_frame_read(&frame, &left[pending], after - pending, &taken) ==
                       BK_LSP_FRAMED_MESSAGE);
            TEST_CHECK(taken == after - pending && frame.body_bytes == (2U * letters) + 6U);
        }
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(one_message),
        TEST_CASE(counted),
        TEST_CASE(full),
        TEST_CASE(sent_in_parts),
        TEST_CASE(all_the_room),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

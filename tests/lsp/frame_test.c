#include "lsp/frame.h"

#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define BODY_BYTES_MAX 5000U
#define STREAM_BYTES_MAX (1U << 17U)

static uint8_t body[BODY_BYTES_MAX];

static bk_lsp_framed read_text(bk_lsp_frame *frame, const char *text, uint32_t *taken) {
    return bk_lsp_frame_read(frame, (const uint8_t *)text, (uint32_t)strlen(text), taken);
}

static void one_message(void) {
    bk_lsp_frame frame = bk_lsp_frame_create(body, BODY_BYTES_MAX);
    uint32_t taken = 0;
    const char *text = "Content-Length: 2\r\n\r\n{}Content";
    TEST_CHECK(read_text(&frame, text, &taken) == BK_LSP_FRAMED_MESSAGE);
    TEST_CHECK(taken == strlen(text) - strlen("Content"));
    TEST_CHECK(frame.body_bytes == 2 && memcmp(body, "{}", 2) == 0);
    // What comes after it is the start of another one.
    TEST_CHECK(read_text(&frame, "Content", &taken) == BK_LSP_FRAMED_MORE);
    TEST_CHECK(read_text(&frame, "-Length:1\r\n\r\n7", &taken) == BK_LSP_FRAMED_MESSAGE);
    TEST_CHECK(frame.body_bytes == 1 && body[0] == '7');
}

static void other_headers(void) {
    static const char long_header[] =
        "Content-Length: 2\r\nX: 0123456789012345678901234567890123456789012345678901234567890123"
        "\r\n\r\n{}";
    static const char *const good[] = {
        "content-LENGTH:\t2 \r\n\r\n{}",
        "Content-Type: application/vscode-jsonrpc; charset=utf-8\r\nContent-Length: 2\r\n\r\n{}",
        long_header,
        "Content-Length: 2\n\n{}",
    };
    for (uint32_t index = 0; index < sizeof(good) / sizeof(good[0]); index += 1) {
        bk_lsp_frame frame = bk_lsp_frame_create(body, BODY_BYTES_MAX);
        uint32_t taken = 0;
        TEST_CHECK(read_text(&frame, good[index], &taken) == BK_LSP_FRAMED_MESSAGE);
        TEST_CHECK(taken == strlen(good[index]) && frame.body_bytes == 2);
    }
}

static void broken(void) {
    static const char *const bad[] = {
        "\r\n",
        "Content-Type: text\r\n\r\n",
        "Content-Length: \r\n\r\n",
        "Content-Length: -2\r\n\r\n{}",
        "Content-Length: 2 2\r\n\r\n{}",
        "Content-Length: 1234567890123456789\r\n\r\n",
        "Content-Length: 2\r\nContent-Length: 2\r\n\r\n{}",
        "Starting the server\r\nContent-Length: 2\r\n\r\n{}",
        "Content-Length:                                                                 2\r\n",
    };
    for (uint32_t index = 0; index < sizeof(bad) / sizeof(bad[0]); index += 1) {
        bk_lsp_frame frame = bk_lsp_frame_create(body, BODY_BYTES_MAX);
        uint32_t taken = 0;
        TEST_CHECK(read_text(&frame, bad[index], &taken) == BK_LSP_FRAMED_BROKEN);
        // And it stays so.
        const char *good = "Content-Length: 2\r\n\r\n{}";
        TEST_CHECK(read_text(&frame, good, &taken) == BK_LSP_FRAMED_BROKEN);
        TEST_CHECK(taken == 0);
    }
    // Headers that never end.
    bk_lsp_frame frame = bk_lsp_frame_create(body, BODY_BYTES_MAX);
    bk_lsp_framed framed = BK_LSP_FRAMED_MORE;
    for (uint32_t line = 0; line < 1000 && framed == BK_LSP_FRAMED_MORE; line += 1) {
        uint32_t taken = 0;
        framed = read_text(&frame, "X: 1\r\n", &taken);
    }
    TEST_CHECK(framed == BK_LSP_FRAMED_BROKEN);
}

static uint8_t stream[STREAM_BYTES_MAX];
static uint32_t lengths[64];

// Messages of any length, with letters that say where they are.
static uint32_t stream_write(test_random *random, uint32_t *count) {
    uint32_t bytes = 0;
    *count = 1 + (test_random_next(random) % 20U);
    for (uint32_t index = 0; index < *count; index += 1) {
        static const uint32_t near[] = {0, 1, 4095, 4096, 4097, 4999, 5000, 5001, 6000};
        const uint32_t pick = test_random_next(random);
        lengths[index] = pick % 3U == 0 ? near[(pick >> 8U) % 9U] : (pick >> 8U) % 300U;
        const int32_t head = snprintf((char *)&stream[bytes], 64,
            pick % 2U == 0 ? "Content-Length: %u\r\n\r\n" : "Content-Length: %u\r\nA: b\r\n\r\n",
            lengths[index]);
        bytes += (uint32_t)head;
        for (uint32_t at = 0; at < lengths[index]; at += 1) {
            stream[bytes + at] = (uint8_t)(index + at);
        }
        bytes += lengths[index];
    }
    return bytes;
}

static void body_check(const bk_lsp_frame *frame, bk_lsp_framed framed, uint32_t index) {
    const bool is_long = lengths[index] > BODY_BYTES_MAX;
    TEST_CHECK(framed == (is_long ? BK_LSP_FRAMED_SKIPPED : BK_LSP_FRAMED_MESSAGE));
    TEST_CHECK(frame->body_bytes == (is_long ? 0 : lengths[index]));
    for (uint32_t at = 0; at < frame->body_bytes; at += 1) {
        if (frame->body[at] != (uint8_t)(index + at)) TEST_CHECK(false);
    }
}

// The number is found also when it is at the end of a message that does not fit.
static void whose_is_it(void) {
    static char text[BODY_BYTES_MAX + 200U];
    (void)memset(text, 'a', sizeof(text));
    const int32_t head = snprintf(
        text, 100, "Content-Length: %u\r\n\r\n{\"result\":\"", BODY_BYTES_MAX + 40U);
    TEST_CHECK(head > 0);
    const uint32_t start = (uint32_t)(strstr(text, "{") - text);
    text[head] = 'a';
    const uint32_t end = start + BODY_BYTES_MAX + 40U;
    static const char tail[] = "\",\"id\":42}";
    for (uint32_t at = 0; at < 10; at += 1) text[end - 10U + at] = tail[at];
    bk_lsp_frame frame = bk_lsp_frame_create(body, BODY_BYTES_MAX);
    uint32_t taken = 0;
    const bk_lsp_framed framed = bk_lsp_frame_read(&frame, (const uint8_t *)text, end, &taken);
    TEST_CHECK(framed == BK_LSP_FRAMED_SKIPPED && taken == end);
    TEST_CHECK(frame.glance.id_bytes == 2 && memcmp(frame.glance.id, "42", 2) == 0);
    TEST_CHECK(!frame.glance.has_method);
}

// The same messages come out, however the bytes are cut.
static void cut_anywhere(void) {
    test_random random = {.state = 71};
    for (uint32_t round = 0; round < 300; round += 1) {
        uint32_t count = 0;
        const uint32_t bytes = stream_write(&random, &count);
        TEST_CHECK(bytes <= STREAM_BYTES_MAX);
        bk_lsp_frame frame = bk_lsp_frame_create(body, BODY_BYTES_MAX);
        const uint32_t part_max = round % 3U == 0 ? 3U : 3000U;
        uint32_t index = 0;
        uint32_t at = 0;
        while (at < bytes) {
            uint32_t part = 1U + (test_random_next(&random) % part_max);
            if (part > bytes - at) part = bytes - at;
            uint32_t taken = 0;
            const bk_lsp_framed framed = bk_lsp_frame_read(&frame, &stream[at], part, &taken);
            TEST_CHECK(taken > 0 && taken <= part);
            at += taken;
            if (framed == BK_LSP_FRAMED_MORE) {
                TEST_CHECK(taken == part);
                continue;
            }
            TEST_CHECK(index < count);
            body_check(&frame, framed, index);
            index += 1;
        }
        TEST_CHECK(index == count);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(one_message),
        TEST_CASE(other_headers),
        TEST_CASE(broken),
        TEST_CASE(whose_is_it),
        TEST_CASE(cut_anywhere),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

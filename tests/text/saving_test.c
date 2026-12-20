#include "text/saving.h"

#include "base/result.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define LETTERS 60U
#define FILE_BYTES_MAX 512U

static const char *const letters[] = {"a", "bc", "\n", "\xC3\xB1", "\xF0\x9F\x98\x80", "\n\n"};

static void file_check(const bk_reader *reader, const char *expected, uint32_t expected_bytes,
    bool is_pair, bool has_mark) {
    TEST_CHECK(bk_saving_bytes(reader, is_pair, has_mark) == expected_bytes);
    for (uint32_t room = has_mark ? 3 : 1; room < 40; room += 4) {
        bk_saving saving = {.is_pair = is_pair, .has_mark = has_mark};
        uint8_t file[FILE_BYTES_MAX];
        uint64_t size = 0;
        while (true) {
            TEST_CHECK(size + room <= sizeof(file));
            const uint64_t written = bk_saving_write(&saving, reader, &file[size], room);
            TEST_CHECK(written <= room);
            if (written == 0) break;
            size += written;
        }
        TEST_CHECK(size == expected_bytes);
        TEST_CHECK(memcmp(file, expected, expected_bytes) == 0);
    }
}

typedef struct file_text {
    char bytes[FILE_BYTES_MAX];
    uint32_t size;
} file_text;

static void file_add(file_text *file, const char *text) {
    const uint32_t size = (uint32_t)strlen(text);
    TEST_CHECK(file->size + size <= sizeof(file->bytes));
    (void)memcpy(&file->bytes[file->size], text, size);
    file->size += size;
}

static void every_file_comes_back_as_it_was(void) {
    test_random random = {.state = 12};
    for (uint32_t round = 0; round < 400; round += 1) {
        const bool is_pair = round % 2U == 0;
        const bool has_mark = round % 3U == 0;
        file_text file = {.size = 0};
        if (has_mark) file_add(&file, "\xEF\xBB\xBF");
        app_memory memory = {.allocations = 0};
        bk_document *document = app_document(&memory, "", 4096);
        uint32_t size = 0;
        for (uint32_t count = test_random_next(&random) % LETTERS; count > 0; count -= 1) {
            const char *letter = letters[test_random_next(&random) % 6U];
            app_edit(document, size, size, letter);
            size += (uint32_t)strlen(letter);
            for (const char *byte = letter; *byte != '\0'; byte += 1) {
                if (*byte == '\n' && is_pair) file_add(&file, "\r");
                const char one[2] = {*byte, '\0'};
                file_add(&file, one);
            }
        }
        const bk_reader reader = bk_document_reader(document);
        file_check(&reader, file.bytes, file.size, is_pair, has_mark);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

static void write_to_nothing(void) {
    app_memory memory = {.allocations = 0};
    const bk_document *document = app_document(&memory, "a", 4096);
    const bk_reader reader = bk_document_reader(document);
    bk_saving saving = {.is_pair = false};
    (void)bk_saving_write(&saving, &reader, NULL, 1);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(write_to_nothing, "to != NULL");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_file_comes_back_as_it_was),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

// Asks what `oracle/headings.mjs` asked Monaco, which says there how the file is.
//
// Usage: headings_replay [FILE]
#include "features/headings.h"

#include "base/result.h"
#include "json.h"
#include "rules/names.h"
#include "rules/pattern.h"
#include "rules/pattern_build.h"
#include "rules/pattern_parse.h"
#include "rules/workshop.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FILE_NAME TEST_PARITY_FOLDER "/recorded/headings.jsonl"
#define TEXT_BYTES_MAX (1U << 15U)
#define LINE_BYTES_MAX (1U << 17U)
#define NODES_MAX 8192U
#define WRONG_SHOWN_MAX 10U

static const char *file_name = FILE_NAME;

static uint32_t number_of(const json *record, uint32_t list, uint32_t at) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, json_item(record, list, at), &value));
    TEST_CHECK(value >= 0);
    return (uint32_t)value;
}

static bk_name name_of(const json *record, uint32_t at, char *to, uint32_t to_bytes) {
    const uint32_t size = json_text(record, json_item(record, 0, at), to, to_bytes);
    TEST_CHECK(size < to_bytes);
    return (bk_name){(const uint8_t *)to, size};
}

// Whether a heading is the one that Monaco has.
static bool heading_is(
    const json *record, uint32_t answer, const bk_reader *reader, const bk_heading *heading) {
    static char expected[TEXT_BYTES_MAX];
    static uint8_t label[TEXT_BYTES_MAX];
    if (heading->range.start.at != number_of(record, answer, 0)) return false;
    if (heading->range.end.at != number_of(record, answer, 1)) return false;
    if ((heading->has_line ? 1U : 0U) != number_of(record, answer, 3)) return false;
    const uint32_t size = json_text(
        record, json_item(record, answer, 2), expected, sizeof(expected));
    if (heading->label.end.at - heading->label.start.at != size) return false;
    if (size == 0) return true;
    TEST_CHECK(bk_reader_copy(reader, heading->label.start, label, size) == size);
    return memcmp(label, expected, size) == 0;
}

static bool headings_play(const json *record, const bk_reader *reader,
    const bk_headings_options *options, uint32_t work) {
    static bk_headings headings;
    const uint32_t answers = json_item(record, 0, 5);
    bk_headings_open(&headings, reader, options);
    uint32_t count = 0;
    while (true) {
        bk_heading heading;
        const bk_headings_state state = bk_headings_next(&headings, work, &heading);
        if (state == BK_HEADINGS_DONE) return count == record->nodes[answers].count;
        if (state == BK_HEADINGS_MORE) continue;
        if (count == record->nodes[answers].count) return false;
        if (heading.is_mark != (options->marks.pattern != NULL)) return false;
        if (!heading_is(record, json_item(record, answers, count), reader, &heading)) return false;
        count += 1;
    }
}

static bool question_play(const json *record) {
    static char text[TEXT_BYTES_MAX];
    char kind[8];
    char source[256];
    char open[8];
    char close[8];
    const bk_name what = name_of(record, 0, kind, sizeof(kind));
    text[name_of(record, 1, text, sizeof(text)).size] = 0;
    const bk_name pattern = name_of(record, 2, source, sizeof(source));
    workshop *shop = workshop_open();
    bk_headings_options options = {.room = &shop->room,
        .comment_open = name_of(record, 3, open, sizeof(open)),
        .comment_close = name_of(record, 4, close, sizeof(close))};
    bk_pattern made;
    if (what.text[0] == 'm') {
        TEST_CHECK(bk_heading_compile(&shop->shop, &shop->room, pattern, &made, &options.marks) ==
                   BK_PATTERN_GOOD);
    } else {
        TEST_CHECK(bk_pattern_compile(&shop->shop, pattern.text, pattern.size, 0, &made) ==
                   BK_PATTERN_GOOD);
        options.regions = (bk_heading_pattern){
            .pattern = &made, .label = bk_pattern_group_named(&shop->shop, "label")};
    }
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, 65536);
    const bk_reader reader = bk_document_reader(document);
    const bool is_same = headings_play(record, &reader, &options, 1) &&
                         headings_play(record, &reader, &options, 100000);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    return is_same;
}

static void as_in_monaco(void) {
    static char line[LINE_BYTES_MAX];
    static json_node nodes[NODES_MAX];
    FILE *file = fopen(file_name, "rb");
    TEST_CHECK(file != NULL);
    uint32_t played = 0;
    uint32_t wrong = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        const size_t size = strlen(line);
        TEST_CHECK(line[size - 1U] == '\n');
        json record = {
            .text = line, .text_bytes = (uint32_t)size, .nodes = nodes, .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        played += 1;
        if (question_play(&record)) continue;
        wrong += 1;
        if (wrong <= WRONG_SHOWN_MAX) (void)printf("line %u: %s", played, line);
    }
    (void)printf("%u questions, %u wrong\n", played, wrong);
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(played > 0);
    TEST_CHECK(wrong == 0);
}

int main(int count, char **arguments) {
    static const test_case cases[] = {
        TEST_CASE(as_in_monaco),
    };
    if (count > 1) file_name = arguments[1];
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

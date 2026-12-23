#include "language/addresses.h"

#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "base/utf8.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define TEXT_MAX 4096U
#define LINKS_MAX 512U

static app_memory memory;
static bk_document *document;

static void text_open(const char *text) {
    memory = (app_memory){.allocations = 0};
    document = app_document(&memory, text, 65536);
}

static void text_close(void) {
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// All of them, reading `step` bytes each time.
static uint32_t links_read(uint32_t step, bk_address *found) {
    const bk_reader reader = bk_document_reader(document);
    const uint32_t to = bk_reader_end(&reader).of[BK_SUM_BYTES];
    bk_addresses links = bk_addresses_open(&reader, (bk_line){0});
    uint32_t count = 0;
    while (true) {
        uint32_t bytes = step;
        const bk_addresses_state state = bk_addresses_next(
            &reader, &links, to, &bytes, &found[count]);
        if (state == BK_ADDRESSES_DONE) return count;
        if (state == BK_ADDRESSES_MORE) TEST_CHECK(bytes == 0);
        if (state == BK_ADDRESSES_FOUND) count += 1;
        TEST_CHECK(count < LINKS_MAX);
    }
}

// `linkComputer.test.ts`: a text, and the only link that it has.
static const char *const cases_of_monaco[][2] = {
    {"x = \"http://foo.bar\";", "http://foo.bar"},
    {"x = (http://foo.bar);", "http://foo.bar"},
    {"x = [http://foo.bar];", "http://foo.bar"},
    {"x = 'http://foo.bar';", "http://foo.bar"},
    {"x =  http://foo.bar ;", "http://foo.bar"},
    {"x = <http://foo.bar>;", "http://foo.bar"},
    {"x = {http://foo.bar};", "http://foo.bar"},
    {"(see http://foo.bar)", "http://foo.bar"},
    {"[see http://foo.bar]", "http://foo.bar"},
    {"{see http://foo.bar}", "http://foo.bar"},
    {"<see http://foo.bar>", "http://foo.bar"},
    {"<url>http://mylink.com</url>", "http://mylink.com"},
    {"// Click here to learn more. https://go.microsoft.com/fwlink/?LinkID=513275&cl"
     "cid=0x409",
        "https://go.microsoft.com/fwlink/?LinkID=513275&clcid=0x409"},
    {"// Click here to learn more. https://msdn.microsoft.com/en-us/library/windows/"
     "desktop/aa365247(v=vs.85).aspx",
        "https://msdn.microsoft.com/en-us/library/windows/desktop/aa365247(v=vs.85).asp"
        "x"},
    {"// https://github.com/projectkudu/kudu/blob/master/Kudu.Core/Scripts/selectNod"
     "eVersion.js",
        "https://github.com/projectkudu/kudu/blob/master/Kudu.Core/Scripts/selectNodeVe"
        "rsion.js"},
    {"<!-- !!! Do not remove !!!   WebContentRef(link:https://go.microsoft.com/fwlin"
     "k/?LinkId=166007, area:Admin, updated:2015, nextUpdate:2016, tags:SqlServer)  "
     " !!! Do not remove !!! -->",
        "https://go.microsoft.com/fwlink/?LinkId=166007"},
    {"For instructions, see https://go.microsoft.com/fwlink/?LinkId=166007.</value>",
        "https://go.microsoft.com/fwlink/?LinkId=166007"},
    {"For instructions, see https://msdn.microsoft.com/en-us/library/windows/desktop"
     "/aa365247(v=vs.85).aspx.</value>",
        "https://msdn.microsoft.com/en-us/library/windows/desktop/aa365247(v=vs.85).asp"
        "x"},
    {"x = \"https://en.wikipedia.org/wiki/Zürich\";", "https://en.wikipedia.org/wiki/Zürich"},
    {"請參閱 http://go.microsoft.com/fwlink/?LinkId=761051。",
        "http://go.microsoft.com/fwlink/?LinkId=761051"},
    {"（請參閱 http://go.microsoft.com/fwlink/?LinkId=761051）",
        "http://go.microsoft.com/fwlink/?LinkId=761051"},
    {"x = \"file:///foo.bar\";", "file:///foo.bar"},
    {"x = \"file://c:/foo.bar\";", "file://c:/foo.bar"},
    {"x = \"file://shares/foo.bar\";", "file://shares/foo.bar"},
    {"x = \"file://shäres/foo.bar\";", "file://shäres/foo.bar"},
    {"Some text, then http://www.bing.com.", "http://www.bing.com"},
    {"let url = `http://***/_api/web/lists/GetByTitle('Teambuildingaanvragen')/items"
     "`;",
        "http://***/_api/web/lists/GetByTitle('Teambuildingaanvragen')/items"},
    {"7. At this point, ServiceMain has been called.  There is no functionality pres"
     "ently in ServiceMain, but you can consult the [MSDN documentation](https://msd"
     "n.microsoft.com/en-us/library/windows/desktop/ms687414(v=vs.85).aspx) to add f"
     "unctionality as desired!",
        "https://msdn.microsoft.com/en-us/library/windows/desktop/ms687414(v=vs.85).asp"
        "x"},
    {"let x = \"http://[::1]:5000/connect/token\"", "http://[::1]:5000/connect/token"},
    {"2. Navigate to **https://portal.azure.com**", "https://portal.azure.com"},
    {"POST|https://portal.azure.com|2019-12-05|", "https://portal.azure.com"},
    {"aa  https://foo.bar/[this is foo site]  aa", "https://foo.bar/[this is foo site]"},
    {"aa  http://tree-mark.chips.jp/レーズン＆ベリーミックス  aa",
        "http://tree-mark.chips.jp/レーズン＆ベリーミックス"},
    {"aa  https://zh.wikipedia.org/wiki/【我推的孩子】 aa",
        "https://zh.wikipedia.org/wiki/【我推的孩子】"},
    {"aa  https://zh.wikipedia.org/wiki/《新青年》编辑部旧址 aa",
        "https://zh.wikipedia.org/wiki/《新青年》编辑部旧址"},
    {"aa  https://zh.wikipedia.org/wiki/“常凯申”误译事件 aa",
        "https://zh.wikipedia.org/wiki/“常凯申”误译事件"},
    {"https://site.web/page.html: blah blah blah", "https://site.web/page.html"},
    {"\"This file has been converted from https://github.com/jeff-hykin/better-c-syn"
     "tax/blob/master/autogenerated/c.tmLanguage.json\",",
        "https://github.com/jeff-hykin/better-c-syntax/blob/master/autogenerated/c.tmLa"
        "nguage.json"},
    {" * {@link https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Gl"
     "obal_Objects/Promise/withResolvers|Promise.withResolvers}",
        "https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Global_Objec"
        "ts/Promise/withResolvers"},
};

static void the_cases_of_monaco(void) {
    const uint32_t count = (uint32_t)(sizeof(cases_of_monaco) / sizeof(cases_of_monaco[0]));
    TEST_CHECK(count == 39U);
    for (uint32_t index = 0; index < count; index += 1) {
        const char *text = cases_of_monaco[index][0];
        const char *expected = cases_of_monaco[index][1];
        bk_address found[LINKS_MAX];
        text_open(text);
        TEST_CHECK(links_read(UINT32_MAX, found) == 1);
        TEST_CHECK(found[0].end - found[0].start == strlen(expected));
        TEST_CHECK(memcmp(text + found[0].start, expected, strlen(expected)) == 0);
        text_close();
    }
}

static bool one_of(uint32_t point, const char *letters) {
    return point < 0x80U && point != 0 && strchr(letters, (int)point) != NULL;
}

// `computeLinks` as Monaco has it: each line by itself, and going back from the end of each link.
typedef struct line_model {
    uint32_t points[TEXT_MAX];
    uint32_t places[TEXT_MAX + 1U];
    uint32_t count;
} line_model;

static bk_address model_link(const line_model *line, uint32_t start, uint32_t end) {
    uint32_t last = end - 1U;
    while (last > start && one_of(line->points[last], ".,;:")) last -= 1;
    if (start > 0) {
        const uint32_t before = line->points[start - 1U];
        const uint32_t after = line->points[last];
        const bool is_round = before == '(' && after == ')';
        const bool is_square = before == '[' && after == ']';
        const bool is_curly = before == '{' && after == '}';
        if (is_round || is_square || is_curly) last -= 1;
    }
    return (bk_address){.start = line->places[start], .end = line->places[last + 1U]};
}

static bool model_ends(uint32_t point) {
    static const uint32_t wide[] = {0x3002, 0xFF08, 0x300D, 0x2019};
    for (uint32_t index = 0; index < 4U; index += 1) {
        if (wide[index] == point) return true;
    }
    return one_of(point, " \t<>'\"|");
}

// How many letters the start of a link has at a place, or how many fit before it fails.
static uint32_t model_head(const line_model *line, uint32_t at, bool *is_whole) {
    static const char *const heads[] = {"http://", "https://", "file://"};
    uint32_t longest = 0;
    for (uint32_t head = 0; head < 3U; head += 1) {
        uint32_t same = 0;
        while (heads[head][same] != 0 && at + same < line->count) {
            uint32_t point = line->points[at + same];
            if (point >= 'A' && point <= 'Z') point += 32U;
            if (point != (uint32_t)heads[head][same]) break;
            same += 1;
        }
        if (same > longest) longest = same;
        *is_whole = heads[head][same] == 0;
        if (*is_whole) return same;
    }
    return longest;
}

static uint32_t model_line(const line_model *line, bk_address *found) {
    uint32_t count = 0;
    bool in_square = false;
    uint32_t start = 0;
    while (start < line->count) {
        bool is_whole = false;
        uint32_t at = start + model_head(line, start, &is_whole);
        if (!is_whole) {
            start = at + 1U; // The letter that failed is lost, even if another link starts there.
            continue;
        }
        const uint32_t quote = start > 0 ? line->points[start - 1U] : 0;
        bool square = at < line->count && line->points[at] == '[';
        bool round = false;
        bool curly = false;
        const uint32_t first = at;
        for (; at < line->count; at += 1) {
            const uint32_t point = line->points[at];
            bool ends = model_ends(point);
            if (at > first) {
                if (point == '(') round = true;
                if (point == ')') ends = !round;
                if (point == '[') square = true;
                if (point == '[') in_square = true;
                if (point == ']') in_square = false;
                if (point == ']') ends = !square;
                if (point == '{') curly = true;
                if (point == '}') ends = !curly;
                if (point == ' ') ends = !in_square;
                if (point == '*') ends = quote == '*';
                if (one_of(point, "'\"`")) ends = quote == point || !one_of(quote, "'\"`");
            }
            if (ends) break;
        }
        if (at > first) {
            found[count] = model_link(line, start, at);
            count += 1;
        }
        start = at + 1U;
    }
    return count;
}

static uint32_t model_read(const char *text, bk_address *found) {
    static line_model line;
    const uint32_t size = (uint32_t)strlen(text);
    uint32_t count = 0;
    line.count = 0;
    for (uint32_t at = 0; at <= size;) {
        line.places[line.count] = at;
        if (at == size || text[at] == '\n') {
            count += model_line(&line, found + count);
            line.count = 0;
            at += 1;
            continue;
        }
        const uint8_t *letter = (const uint8_t *)text + at;
        line.points[line.count] = bk_utf8_point(letter);
        line.count += 1;
        at += bk_utf8_letter_bytes(letter, size - at);
    }
    return count;
}

static void random_texts(void) {
    static const char *const parts[] = {"http://", "https://", "file://", "HTTP://", "h", "ht", "f",
        "fi", "http:/", "a", "b.c", ".", ",", ":", ";", "(", ")", "[", "]", "{", "}", "'", "\"",
        "`", "*", " ", " ", "\t", "|", "<", ">", "\n", "\n", "\xE3\x80\x82", "\xEF\xBC\x88",
        "\xE3\x80\x8D", "\xE2\x80\x99", "\xE2\x80\x9C", "\xC3\xB1", "\xF0\x9F\x98\x80"};
    const uint32_t parts_count = (uint32_t)(sizeof(parts) / sizeof(parts[0]));
    test_random random = {.state = 11};
    uint32_t total = 0;
    for (uint32_t round = 0; round < 3000U; round += 1) {
        char text[TEXT_MAX] = "";
        const uint32_t count = test_random_next(&random) % 60U;
        for (uint32_t part = 0; part < count; part += 1) {
            // Half of them are the start of a link.
            const uint32_t kind = test_random_next(&random) % 4U == 0
                                      ? test_random_next(&random) % 4U
                                      : test_random_next(&random) % parts_count;
            test_text_add(text, sizeof(text), parts[kind]);
        }
        bk_address expected[LINKS_MAX];
        bk_address found[LINKS_MAX];
        const uint32_t links = model_read(text, expected);
        text_open(text);
        const uint32_t steps[] = {UINT32_MAX, 1, 1U + (test_random_next(&random) % 20U)};
        for (uint32_t step = 0; step < 3U; step += 1) {
            TEST_CHECK(links_read(steps[step], found) == links);
            for (uint32_t index = 0; index < links; index += 1) {
                TEST_CHECK(found[index].start == expected[index].start);
                TEST_CHECK(found[index].end == expected[index].end);
            }
        }
        text_close();
        total += links;
    }
    TEST_CHECK(total > 5000U);
}

static void some_lines_only(void) {
    text_open("http://a\nx http://b\nhttp://c");
    const bk_reader reader = bk_document_reader(document);
    bk_addresses links = bk_addresses_open(&reader, (bk_line){1});
    uint32_t bytes = UINT32_MAX;
    bk_address link;
    TEST_CHECK(bk_addresses_next(&reader, &links, 20, &bytes, &link) == BK_ADDRESSES_FOUND);
    TEST_CHECK(link.start == 11);
    TEST_CHECK(link.end == 19);
    TEST_CHECK(bk_addresses_next(&reader, &links, 20, &bytes, &link) == BK_ADDRESSES_DONE);
    TEST_CHECK(bk_addresses_next(&reader, &links, 20, &bytes, &link) == BK_ADDRESSES_DONE);
    text_close();
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_cases_of_monaco),
        TEST_CASE(random_texts),
        TEST_CASE(some_lines_only),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

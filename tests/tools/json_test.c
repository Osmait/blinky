#include "json.h"

#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define NODES_MAX 100U

static json_node nodes[NODES_MAX];

static json json_from(const char *text) {
    return (json){
        .text = text, .text_bytes = (uint32_t)strlen(text), .nodes = nodes, .nodes_max = NODES_MAX};
}

static void what_is_json_and_what_is_not(void) {
    static const char *const good[] = {"0", "-0", "1.5e+3", "1E9", " [ ] ", "{}", "[1,[2,[]],{}]",
        "{\"a\":{\"b\":[null,true,false]}}", "\"\\u00f1\\\\\\\"\"", "\"\"", "[[],[]]", "\n1\t"};
    static const char *const bad[] = {"", " ", "01", "1.", ".5", "-", "1e", "+1", "[1,]", "[,1]",
        "[1 2]", "{\"a\"}", "{\"a\":}", "{\"a\":1,}", "{a:1}", "{1:1}", "\"", "\"\\x\"",
        "\"\\u12g4\"", "\"\n\"", "tru", "nul", "[", "]", "[}", "{]", "1 1", "[1]]", "'a'", "\"\\"};
    for (uint32_t index = 0; index < sizeof(good) / sizeof(good[0]); index += 1) {
        json value = json_from(good[index]);
        TEST_CHECK(json_parse(&value));
        TEST_CHECK(value.nodes[0].next == value.nodes_count);
    }
    for (uint32_t index = 0; index < sizeof(bad) / sizeof(bad[0]); index += 1) {
        json value = json_from(bad[index]);
        TEST_CHECK(!json_parse(&value));
    }
}

static void the_limits_are_answers(void) {
    char deep[(2U * JSON_DEPTH_MAX) + 3U];
    for (size_t depth = JSON_DEPTH_MAX; depth <= JSON_DEPTH_MAX + 1U; depth += 1) {
        (void)memset(deep, '[', depth);
        (void)memset(&deep[depth], ']', depth);
        deep[2U * depth] = '\0';
        json value = json_from(deep);
        TEST_CHECK(json_parse(&value) == (depth == JSON_DEPTH_MAX));
    }
    json value = json_from("[1,2,3]");
    value.nodes_max = 3;
    TEST_CHECK(!json_parse(&value));
    value.nodes_max = 4;
    TEST_CHECK(json_parse(&value));
}

static void values_are_found(void) {
    json value = json_from("{\"one\":[10,[20,21],-30],\"two\":{\"one\":1.5},\"three\":\"x\"}");
    TEST_CHECK(json_parse(&value));
    const uint32_t one = json_member(&value, 0, "one");
    int64_t number = 0;
    TEST_CHECK(json_integer(&value, json_item(&value, one, 2), &number));
    TEST_CHECK(number == -30);
    const uint32_t inside = json_item(&value, json_item(&value, one, 1), 1);
    TEST_CHECK(json_integer(&value, inside, &number));
    TEST_CHECK(number == 21);
    TEST_CHECK(json_item(&value, one, 3) == JSON_NONE);
    const uint32_t two = json_member(&value, 0, "two");
    TEST_CHECK(!json_integer(&value, json_member(&value, two, "one"), &number));
    TEST_CHECK(json_member(&value, two, "three") == JSON_NONE);
    TEST_CHECK(json_is_text(&value, json_member(&value, 0, "three"), "x"));
    TEST_CHECK(!json_is_text(&value, json_member(&value, 0, "three"), "xy"));
    TEST_CHECK(json_member(&value, one, "one") == JSON_NONE);
    json large = json_from("[9223372036854775807,9223372036854775808]");
    TEST_CHECK(json_parse(&large));
    TEST_CHECK(!json_integer(&large, json_item(&large, 0, 1), &number));
}

static void letters_are_written_in_utf8(void) {
    static const char *const pairs[][2] = {
        {"\"a\\n\\t\\/\\\"\"", "a\n\t/\""},
        {"\"\\u00f1\\u4F60\"", "\xC3\xB1\xE4\xBD\xA0"},
        {"\"\\ud83d\\ude00!\"", "\xF0\x9F\x98\x80!"},
        {"\"\\ud83d\"", "\xEF\xBF\xBD"},
        {"\"\\ud83dab\\u0041\"", "\xEF\xBF\xBD"
                                 "abA"},
        {"\"\\ude00\\ud83d\\u0041\"", "\xEF\xBF\xBD\xEF\xBF\xBD"
                                      "A"},
        {"\"\xC3\xB1\"", "\xC3\xB1"},
    };
    for (uint32_t index = 0; index < sizeof(pairs) / sizeof(pairs[0]); index += 1) {
        json value = json_from(pairs[index][0]);
        TEST_CHECK(json_parse(&value));
        char text[32] = "";
        const uint32_t size = json_text(&value, 0, text, sizeof(text));
        TEST_CHECK(size == strlen(pairs[index][1]));
        TEST_CHECK(memcmp(text, pairs[index][1], size) == 0);
        char cut[2] = {'#', '#'};
        TEST_CHECK(json_text(&value, 0, cut, 1) == size);
        TEST_CHECK(cut[1] == '#');
    }
}

static void read_a_number_as_text(void) {
    json value = json_from("1");
    TEST_CHECK(json_parse(&value));
    (void)json_text(&value, 0, NULL, 0);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(read_a_number_as_text, "kind == JSON_STRING");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_is_json_and_what_is_not),
        TEST_CASE(the_limits_are_answers),
        TEST_CASE(values_are_found),
        TEST_CASE(letters_are_written_in_utf8),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

#include "lsp/json.h"

#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define NODES_MAX 1000U
#define TEXT_BYTES_MAX 4096U

static bk_json_node nodes[NODES_MAX];
static uint8_t text[TEXT_BYTES_MAX];

static bk_json json_from(const char *from) {
    const uint32_t bytes = (uint32_t)strlen(from);
    TEST_CHECK(bytes <= TEXT_BYTES_MAX);
    for (uint32_t at = 0; at < bytes; at += 1) text[at] = (uint8_t)from[at];
    return (bk_json){.text = text, .text_bytes = bytes, .nodes = nodes, .nodes_max = NODES_MAX};
}

static void what_is_json_and_what_is_not(void) {
    static const char *const good[] = {"0", "-0", "1.5e+3", "1E9", " [ ] ", "{}", "[1,[2,[]],{}]",
        "{\"a\":{\"b\":[null,true,false]}}", "\"\\u00f1\\\\\\\"\"", "\"\"", "[[],[]]", "\n1\t",
        "\"\x7F\"", "{\"a\":1,\"a\":2}"};
    static const char *const bad[] = {"", " ", "01", "1.", ".5", "-", "1e", "+1", "[1,]", "[,1]",
        "[1 2]", "{\"a\"}", "{\"a\":}", "{\"a\":1,}", "{a:1}", "{1:1}", "\"", "\"\\x\"",
        "\"\\u12g4\"", "\"\n\"", "tru", "nul", "[", "]", "[}", "{]", "1 1", "[1]]", "'a'", "\"\\",
        "\"\\ud800\\u12\"", "\"\xFF\"", "\"\xC3\"", "\"\xED\xA0\x80\"", "12345678\n\"1234567"};
    for (uint32_t index = 0; index < sizeof(good) / sizeof(good[0]); index += 1) {
        bk_json value = json_from(good[index]);
        TEST_CHECK(bk_json_read(&value) == BK_JSON_OK);
        TEST_CHECK(value.nodes[0].next == value.nodes_count);
    }
    for (uint32_t index = 0; index < sizeof(bad) / sizeof(bad[0]); index += 1) {
        bk_json value = json_from(bad[index]);
        TEST_CHECK(bk_json_read(&value) == BK_JSON_WRONG);
    }
    // One that is wrong at its end is still as it came.
    static const char late[] = "[\"a\\nb\",{\"\\u0041\":\"\\\"\"},x]";
    bk_json value = json_from(late);
    TEST_CHECK(bk_json_read(&value) == BK_JSON_WRONG);
    TEST_CHECK(memcmp(value.text, late, sizeof(late) - 1U) == 0);
}

static void strings_lose_their_escapes(void) {
    static const struct {
        const char *json;
        const char *text;
    } list[] = {
        {"\"plain letters, more than eight\"", "plain letters, more than eight"},
        {"\"\\b\\f\\n\\r\\t\\/\\\\\\\"\"", "\b\f\n\r\t/\\\""},
        {"\"a\\u00f1b\\u20ACc\"", "a\xC3\xB1"
                                  "b\xE2\x82\xAC"
                                  "c"},
        {"\"\\ud83d\\ude00!\"", "\xF0\x9F\x98\x80!"},
        // Halves that are alone, and one before a letter that is not its other half.
        {"\"\\ude00\"", "\xEF\xBF\xBD"},
        {"\"\\ud83dx\"", "\xEF\xBF\xBDx"},
        {"\"\\ud83d\\n\"", "\xEF\xBF\xBD\n"},
        {"\"\\ud83d\\u0041\"", "\xEF\xBF\xBD"
                               "A"},
        {"\"\\ud83d\\ud83d\\ude00\"", "\xEF\xBF\xBD\xF0\x9F\x98\x80"},
        {"\"12345678901234\\n12345678901234\xC3\xB1\"", "12345678901234\n12345678901234\xC3\xB1"},
    };
    for (uint32_t index = 0; index < sizeof(list) / sizeof(list[0]); index += 1) {
        bk_json value = json_from(list[index].json);
        TEST_CHECK(bk_json_read(&value) == BK_JSON_OK);
        TEST_CHECK(nodes[0].count == strlen(list[index].text));
        TEST_CHECK(bk_json_is_text(&value, 0, list[index].text));
    }
    // A key with escapes is the same key.
    bk_json value = json_from("{\"m\\u0065thod\":\"a\\u0000b\"}");
    TEST_CHECK(bk_json_read(&value) == BK_JSON_OK);
    const uint32_t method = bk_json_member(&value, 0, "method");
    TEST_CHECK(method != BK_JSON_NONE && nodes[method].count == 3);
    TEST_CHECK(!bk_json_is_text(&value, method, "a"));
}

// As the ranges of `selectionRange`, each one inside of its parent.
static void very_deep(void) {
    char deep[1601];
    for (size_t depth = 799; depth <= 800; depth += 1) {
        (void)memset(deep, '[', depth);
        (void)memset(&deep[depth], ']', depth);
        deep[2U * depth] = '\0';
        bk_json value = json_from(deep);
        value.nodes_max = 799;
        TEST_CHECK(bk_json_read(&value) == (depth == 799 ? BK_JSON_OK : BK_JSON_LARGE));
    }
}

static void values_are_found(void) {
    bk_json value = json_from("{\"one\":[10,[20,21],-30],\"two\":{\"one\":1.5},\"three\":\"x\","
                              "\"max\":9223372036854775807,\"none\":[],\"two\":3}");
    TEST_CHECK(bk_json_read(&value) == BK_JSON_OK);
    int64_t number = 0;
    uint32_t item = bk_json_first(&value, bk_json_member(&value, 0, "one"));
    TEST_CHECK(bk_json_integer(&value, item, &number) && number == 10);
    item = nodes[item].next;
    TEST_CHECK(bk_json_is(&value, item, BK_JSON_ARRAY) && nodes[item].count == 2);
    item = nodes[item].next;
    TEST_CHECK(bk_json_integer(&value, item, &number) && number == -30);
    const uint32_t two = bk_json_member(&value, 0, "two");
    TEST_CHECK(!bk_json_integer(&value, bk_json_member(&value, two, "one"), &number));
    TEST_CHECK(bk_json_is_text(&value, bk_json_member(&value, 0, "three"), "x"));
    TEST_CHECK(bk_json_integer(&value, bk_json_member(&value, 0, "max"), &number));
    TEST_CHECK(number == INT64_MAX);
    TEST_CHECK(bk_json_first(&value, bk_json_member(&value, 0, "none")) == BK_JSON_NONE);
    // What is not there has nothing inside.
    const uint32_t nothing = bk_json_member(&value, bk_json_member(&value, 0, "four"), "one");
    TEST_CHECK(nothing == BK_JSON_NONE && bk_json_first(&value, nothing) == BK_JSON_NONE);
    TEST_CHECK(!bk_json_is_text(&value, nothing, ""));
}

// All the ones of 64 bits, and not one more.
static void the_largest_numbers(void) {
    static const struct {
        const char *text;
        int64_t number;
    } good[] = {{"0", 0}, {"-0", 0}, {"-1", -1}, {"9223372036854775799", INT64_MAX - 8},
        {"9223372036854775800", INT64_MAX - 7}, {"9223372036854775807", INT64_MAX},
        {"-9223372036854775807", -INT64_MAX}, {"-9223372036854775808", INT64_MIN},
        // The same number, as some libraries write it.
        {"2.0", 2}, {"-3.000", -3}, {"0.0", 0}, {"9223372036854775807.0", INT64_MAX}};
    static const char *const large[] = {"9223372036854775808", "-9223372036854775809",
        "9223372036854775810", "18446744073709551616", "18446744073709551617",
        "99999999999999999999999999", "9223372036854775808.0", "2.5", "2.01", "2.10", "2.0e1",
        "20e-1"};
    int64_t number = 0;
    for (uint32_t index = 0; index < sizeof(good) / sizeof(good[0]); index += 1) {
        bk_json value = json_from(good[index].text);
        TEST_CHECK(bk_json_read(&value) == BK_JSON_OK);
        TEST_CHECK(bk_json_integer(&value, 0, &number) && number == good[index].number);
    }
    for (uint32_t index = 0; index < sizeof(large) / sizeof(large[0]); index += 1) {
        bk_json value = json_from(large[index]);
        TEST_CHECK(bk_json_read(&value) == BK_JSON_OK && !bk_json_integer(&value, 0, &number));
    }
}

// The ones that no text gets to, in all the ways that a server has to write them.
static void numbers_that_are_huge(void) {
    static const char *const huge[] = {"10000000000", "9007199254740991", "18446744073709551616",
        "1e21", "1E+10", "1.7976931348623157e+308", "12345678901.5", "100000000000e-1",
        "10000000000e0", "1e99999999999999999999999"};
    static const char *const others[] = {"0", "9999999999", "4294967296", "-1", "-10000000000",
        "-1e21", "1e9", "1.5", "0e99", "0.5e30", "10000000000e-1", "1e-99999999999999999999999",
        "\"10000000000\"", "null", "[10000000000]"};
    for (uint32_t index = 0; index < sizeof(huge) / sizeof(huge[0]); index += 1) {
        bk_json value = json_from(huge[index]);
        TEST_CHECK(bk_json_read(&value) == BK_JSON_OK && bk_json_is_huge(&value, 0));
    }
    for (uint32_t index = 0; index < sizeof(others) / sizeof(others[0]); index += 1) {
        bk_json value = json_from(others[index]);
        TEST_CHECK(bk_json_read(&value) == BK_JSON_OK && !bk_json_is_huge(&value, 0));
    }
    const bk_json nothing = json_from("1");
    TEST_CHECK(!bk_json_is_huge(&nothing, BK_JSON_NONE));
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_is_json_and_what_is_not),
        TEST_CASE(strings_lose_their_escapes),
        TEST_CASE(very_deep),
        TEST_CASE(values_are_found),
        TEST_CASE(the_largest_numbers),
        TEST_CASE(numbers_that_are_huge),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

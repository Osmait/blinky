#include "lsp/glance.h"

#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// The same however it is cut.
static void look(const char *text, const char *id, bool has_method) {
    const uint32_t bytes = (uint32_t)strlen(text);
    for (uint32_t cut = 0; cut <= bytes; cut += 1) {
        bk_lsp_glance glance = {.depth = 0};
        bk_lsp_glance_read(&glance, (const uint8_t *)text, cut);
        bk_lsp_glance_read(&glance, (const uint8_t *)&text[cut], bytes - cut);
        TEST_CHECK(glance.id_bytes == strlen(id));
        TEST_CHECK(memcmp(glance.id, id, strlen(id)) == 0);
        TEST_CHECK(glance.has_method == has_method);
    }
}

static void numbers(void) {
    look("{\"jsonrpc\":\"2.0\",\"id\":12,\"result\":[1,{\"id\":3}]}", "12", false);
    look("{ \"id\" : 12 , \"method\" : \"window/showDocument\" }", "12", true);
    look("{\"id\":\"a,\\\"b}\",\"method\":\"x\"}", "\"a,\\\"b}\"", true);
    // After everything else, as some servers write it.
    look("{\"result\":{\"id\":1,\"method\":[\"id\",{}]},\"id\":-7}", "-7", false);
    look("{\"id\":null,\"error\":{}}", "null", false);
}

static void none(void) {
    look("{\"method\":\"$/progress\",\"params\":{\"id\":1}}", "", true);
    look("{\"text\":\"\\\"id\\\":5\",\"identity\":1,\"i\":2,\"methods\":3}", "", false);
    look("[{\"id\":1}]", "", false);
    look("", "", false);
    look("}}]:,\"id\":3", "", false);
    // What is inside of one that is no number is not one either.
    look("{\"id\":[1,2],\"result\":3}", "", false);
    look("{\"id\":{\"x\":5},\"result\":3}", "", false);
    look("{\"id\":[[7]],\"method\":\"x\"}", "", true);
    char text[300];
    (void)memset(text, '1', sizeof(text));
    (void)memcpy(text, "{\"id\":", 6);
    text[sizeof(text) - 2U] = '}';
    text[sizeof(text) - 1U] = '\0';
    look(text, "", false);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(numbers),
        TEST_CASE(none),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

#include "edit/typing.h"

#include "base/result.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

static const uint8_t space[] = " ";
static const uint8_t letter[] = "a";

// `getTypingOperation` and `shouldPushStackElementBetween`, from their code.
static void groups_end_where_monaco_ends_them(void) {
    TEST_CHECK(bk_typing_kind(space, 1, BK_EDIT_OTHER) == BK_EDIT_TYPING_FIRST_SPACE);
    TEST_CHECK(bk_typing_kind(space, 1, BK_EDIT_TYPING_FIRST_SPACE) == BK_EDIT_TYPING_MORE_SPACE);
    TEST_CHECK(bk_typing_kind(space, 1, BK_EDIT_TYPING_MORE_SPACE) == BK_EDIT_TYPING_MORE_SPACE);
    TEST_CHECK(bk_typing_kind(letter, 1, BK_EDIT_TYPING_MORE_SPACE) == BK_EDIT_TYPING_OTHER);
    TEST_CHECK(bk_typing_kind(space, 0, BK_EDIT_OTHER) == BK_EDIT_TYPING_OTHER);
    // `abc |d` has no stop, and `abc  |d` has one.
    TEST_CHECK(!bk_typing_ends_group(BK_EDIT_TYPING_OTHER, BK_EDIT_TYPING_OTHER));
    TEST_CHECK(bk_typing_ends_group(BK_EDIT_TYPING_OTHER, BK_EDIT_TYPING_FIRST_SPACE));
    TEST_CHECK(!bk_typing_ends_group(BK_EDIT_TYPING_FIRST_SPACE, BK_EDIT_TYPING_OTHER));
    TEST_CHECK(!bk_typing_ends_group(BK_EDIT_TYPING_FIRST_SPACE, BK_EDIT_TYPING_MORE_SPACE));
    TEST_CHECK(bk_typing_ends_group(BK_EDIT_TYPING_MORE_SPACE, BK_EDIT_TYPING_OTHER));
    TEST_CHECK(!bk_typing_ends_group(BK_EDIT_TYPING_MORE_SPACE, BK_EDIT_TYPING_MORE_SPACE));
    TEST_CHECK(bk_typing_ends_group(BK_EDIT_TYPING_OTHER, BK_EDIT_DELETING_LEFT));
    TEST_CHECK(!bk_typing_ends_group(BK_EDIT_DELETING_LEFT, BK_EDIT_DELETING_LEFT));
    TEST_CHECK(bk_typing_ends_group(BK_EDIT_DELETING_LEFT, BK_EDIT_DELETING_RIGHT));
    TEST_CHECK(bk_typing_ends_group(BK_EDIT_OTHER, BK_EDIT_TYPING_OTHER));
}

static uint32_t left_delete(const char *text, uint32_t column) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, 4096);
    const bk_reader reader = bk_document_reader(document);
    const uint32_t start = bk_typing_left_delete(&reader, (bk_spot){.line = {0}, .column = column});
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    return start;
}

// `getLeftDeleteOffset`: an emoji with its modifiers and its joiner goes at once, anything else
// one code point at a time, also the halves of a grapheme.
static void backspace_takes_emoji_whole(void) {
    TEST_CHECK(left_delete("ab", 2) == 1);
    TEST_CHECK(left_delete("e\xCC\x81", 3) == 1);                         // e and an accent
    TEST_CHECK(left_delete("a\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD", 9) == 1); // thumb and skin
    TEST_CHECK(
        left_delete("\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x92\xBB", 11) == 4); // and a joiner
    TEST_CHECK(left_delete("\xF0\x9F\x8F\xBD", 4) == 0); // a modifier alone at the start
    TEST_CHECK(left_delete("x\xF0\x9F\x8F\xBD", 5) == 1);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(groups_end_where_monaco_ends_them),
        TEST_CASE(backspace_takes_emoji_whole),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

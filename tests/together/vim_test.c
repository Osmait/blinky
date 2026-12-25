// Vim in a document where others write at any moment. Nothing breaks, the cursor is always at a
// letter, and all end with the same text.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_together.h"

#include "test.h"
#include "text/app.h"
#include "vim/vim_world.h"

#include <stdint.h>
#include <string.h>

#define TEXT_MAX WORLD_DOCUMENT_BYTES

typedef struct other {
    app_memory memory;
    blk_document *document;
    blk_together *together;
} other;

static blk_together *together_of(
    app_memory *memory, blk_document *document, uint64_t person, uint32_t flags) {
    blk_together *together = NULL;
    TEST_CHECK(blk_together_create(&(blk_together_options){.size = sizeof(blk_together_options),
                                       .flags = flags,
                                       .allocator = app_allocator(memory),
                                       .document = document,
                                       .person = person},
                   &together) == BLK_OK);
    return together;
}

static void together_gets(blk_together *to, blk_together *from) {
    uint8_t message[4096];
    uint64_t size = 0;
    while (blk_together_send(from, message, sizeof(message), &size) == BLK_OK) {
        TEST_CHECK(blk_together_receive(to, message, size, 0) == BLK_OK);
    }
    TEST_CHECK(blk_together_step(to, 0, NULL) == BLK_OK);
}

static uint32_t text_of(blk_document *document, uint8_t *text) {
    uint64_t size = 0;
    TEST_CHECK(blk_text_read(blk_document_text(document), 0, text, TEXT_MAX, &size) == BLK_OK);
    TEST_CHECK(size < TEXT_MAX);
    return (uint32_t)size;
}

static uint32_t letter_start(const uint8_t *text, uint32_t size, uint32_t at) {
    while (at > 0 && at < size && (text[at] & 0xC0U) == 0x80U) at -= 1;
    return at;
}

static void other_writes(other *self, test_random *random) {
    static const char *const words[] = {"", "x", "\n", "their words ", "\xC3\xA9", "}"};
    static uint8_t text[TEXT_MAX];
    const uint32_t size = text_of(self->document, text);
    const uint32_t start = letter_start(text, size, test_random_next(random) % (size + 1U));
    uint32_t end = start + (test_random_next(random) % 12U);
    end = letter_start(text, size, end > size ? size : end);
    const char *word = words[test_random_next(random) % 6U];
    const blk_edit edit = {.start = start,
        .end = end < start ? start : end,
        .text = (const uint8_t *)word,
        .text_bytes = strlen(word)};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    const blk_result result = blk_document_edit(self->document, &command, NULL);
    TEST_CHECK(result == BLK_OK || result == BLK_NOTHING_TO_DO);
}

static void cursor_is_good(vim_world *self) {
    static uint8_t text[TEXT_MAX];
    const uint32_t size = text_of(self->document, text);
    blk_selection selection = {.anchor = 0};
    TEST_CHECK(blk_editor_selections(self->editor, &selection, 1) > 0);
    TEST_CHECK(selection.cursor <= size && selection.anchor <= size);
    const uint32_t cursor = (uint32_t)selection.cursor;
    TEST_CHECK(letter_start(text, size, cursor) == cursor);
}

static void test_others_write_between_the_keys(void) {
    static const char *const keys[] = {"i", "a", "o", "<Esc>", "<Esc>", "word ", "\xC3\xA9", "x",
        "dw", "dd", "cw", "u", "u", "u", "<C-r>", "<C-r>", "p", "P", "yy", "V", "v", "<C-v>", "j",
        "k", "l", "h", "w", "b", "G", "gg", ".", "3.", ">>", "J", "ma", "`a", "R", "<BS>", "<CR>",
        "ci(", "A", "D", "/o<CR>", "n", ":s/o/0/<CR>", "qq", "q", "@q", "<C-o>", "~", "U"};
    const uint32_t keys_count = sizeof(keys) / sizeof(keys[0]);
    static uint8_t texts[2][TEXT_MAX];
    test_random random = {.state = 21};
    for (uint32_t session = 0; session < 40; session += 1) {
        vim_world vim;
        vim_world_open(&vim, vim_piece("one (two) three\n  four \xC3\xA9 five\n\nlast words\n"), 0,
            (vim_world_size){.columns = 0});
        blk_together *mine = together_of(&vim.memory, vim.document, 3, BLK_TOGETHER_STARTS);
        other theirs = {.document = NULL};
        TEST_CHECK(blk_document_create(&(blk_document_options){.size = sizeof(blk_document_options),
                                           .allocator = app_allocator(&theirs.memory),
                                           .text_bytes_max = WORLD_DOCUMENT_BYTES},
                       &theirs.document) == BLK_OK);
        theirs.together = together_of(&theirs.memory, theirs.document, 8, 0);
        together_gets(theirs.together, mine);
        for (uint32_t step = 0; step < 150; step += 1) {
            (void)vim_world_keys(&vim, keys[test_random_next(&random) % keys_count]);
            cursor_is_good(&vim);
            if (test_random_next(&random) % 3U != 0) continue;
            other_writes(&theirs, &random);
            together_gets(mine, theirs.together);
            cursor_is_good(&vim);
            together_gets(theirs.together, mine);
            const uint32_t size = text_of(vim.document, texts[0]);
            TEST_CHECK(text_of(theirs.document, texts[1]) == size);
            TEST_CHECK(memcmp(texts[0], texts[1], size) == 0);
        }
        TEST_CHECK(blk_together_destroy(mine) == BLK_OK);
        TEST_CHECK(blk_together_destroy(theirs.together) == BLK_OK);
        TEST_CHECK(blk_document_destroy(theirs.document) == BLK_OK);
        TEST_CHECK(theirs.memory.alive == 0);
        vim_world_close(&vim);
    }
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(test_others_write_between_the_keys)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

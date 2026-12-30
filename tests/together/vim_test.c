// Vim in a document where others write at any moment. Nothing breaks, the cursor is always at a
// letter, and all end with the same text.
#define BLK_UNSTABLE
#include "api/convert.h"
#include "blinky.h"
#include "blinky_together.h"
#include "blinky_vim.h"

#include "test.h"
#include "text/app.h"
#include "text/document.h"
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

// Vim over a text that starts here, and somebody else who has it too.
typedef struct both {
    vim_world vim;
    blk_together *mine;
    other theirs;
} both;

static void both_open_in(both *self, const char *text, const char *keys, vim_world_size size) {
    vim_world_open(&self->vim, vim_piece(text), 0, size);
    self->mine = together_of(&self->vim.memory, self->vim.document, 3, BLK_TOGETHER_STARTS);
    self->theirs = (other){.document = NULL};
    TEST_CHECK(blk_document_create(&(blk_document_options){.size = sizeof(blk_document_options),
                                       .allocator = app_allocator(&self->theirs.memory),
                                       .text_bytes_max = WORLD_DOCUMENT_BYTES},
                   &self->theirs.document) == BLK_OK);
    self->theirs.together = together_of(&self->theirs.memory, self->theirs.document, 8, 0);
    together_gets(self->theirs.together, self->mine);
    TEST_CHECK(vim_world_keys(&self->vim, keys) == BLK_OK);
}

static void both_open(both *self, const char *text, const char *keys) {
    both_open_in(self, text, keys, (vim_world_size){.columns = 0});
}

static void both_close(both *self) {
    TEST_CHECK(blk_together_destroy(self->mine) == BLK_OK);
    TEST_CHECK(blk_together_destroy(self->theirs.together) == BLK_OK);
    TEST_CHECK(blk_document_destroy(self->theirs.document) == BLK_OK);
    TEST_CHECK(self->theirs.memory.alive == 0);
    vim_world_close(&self->vim);
}

static void other_puts(const both *self, uint64_t at, const char *text) {
    const blk_edit edit = {
        .start = at, .end = at, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(self->theirs.document, &command, NULL) == BLK_OK);
}

static void vim_text_is(const both *self, const char *expected) {
    static uint8_t text[TEXT_MAX];
    const uint32_t size = text_of(self->vim.document, text);
    TEST_CHECK(size == strlen(expected));
    TEST_CHECK(memcmp(text, expected, strlen(expected)) == 0);
}

// What another one writes at two places after some keys, both in one step, and what the next ones
// do.
typedef struct both_row {
    const char *text;
    const char *before;
    uint32_t places[2]; // The second one goes first.
    const char *words[2];
    const char *after;
    const char *expected;
} both_row;

// No key takes away what another one wrote just at the cursor, or at an end of an area. In Normal
// mode the cursor stays on its letter, as when `nvim_buf_set_text` writes there.
static void test_keys_do_not_take_what_others_write(void) {
    static const both_row rows[] = {
        {"the name of it", "w", {4, 8}, {"old ", "s"}, "x", "the old ames of it"},
        {"the name of it", "wi", {4, 8}, {"old ", "s"}, "my <Esc>", "the my old names of it"},
        {"the name of it", "wve", {4, 8}, {"old ", "s"}, "d", "the old s of it"},
        {"the name of it", "wevb", {4, 8}, {"old ", "s"}, "d", "the old s of it"},
        {"a\nbb\nc", "jV", {2, 5}, {"x", "y"}, "d", "a\nyc"},
        {"a\nbb\nc", "jv$", {2, 5}, {"x", "y"}, "d", "a\nxyc"},
    };
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        const both_row *row = &rows[index];
        both self;
        both_open(&self, row->text, row->before);
        other_puts(&self, row->places[1], row->words[1]);
        other_puts(&self, row->places[0], row->words[0]);
        together_gets(self.mine, self.theirs.together);
        TEST_CHECK(vim_world_keys(&self.vim, row->after) == BLK_OK);
        vim_text_is(&self, row->expected);
        both_close(&self);
    }
}

static uint64_t screen_top(const both *self) {
    blk_view_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_view_info_get(self->vim.view, &info) == BLK_OK);
    return info.scroll_top;
}

// Who scrolled away from the cursor to read stays there while somebody else writes, also where the
// cursor is, and in several steps before the app says it.
static void test_who_reads_stays_there(void) {
    static const uint32_t places[] = {4, 0, 5, 9, 60}; // The cursor is at 4.
    char text[256];
    for (uint32_t at = 0; at < 255U; at += 1) text[at] = at % 4U == 3U ? '\n' : 'a';
    text[255] = 0;
    for (uint32_t steps = 1; steps <= sizeof(places) / sizeof(places[0]); steps += 1) {
        both self;
        both_open_in(
            &self, text, steps % 2U == 0 ? "j" : "ji", (vim_world_size){.columns = 20, .rows = 4});
        const blk_view_settings settings = vim_world_settings(20, 4);
        const uint64_t away = 30U * (uint64_t)settings.row_height;
        TEST_CHECK(blk_view_scroll_set(self.vim.view, away, 0) == BLK_OK);
        for (uint32_t step = 0; step < steps; step += 1) {
            other_puts(&self, places[step], step % 2U == 0 ? "b" : "b\n");
            together_gets(self.mine, self.theirs.together);
        }
        const uint64_t top = screen_top(&self);
        TEST_CHECK(blk_vim_window_follow(self.vim.vim, self.vim.window, 0) == BLK_OK);
        TEST_CHECK(screen_top(&self) == top);
        TEST_CHECK(vim_world_keys(&self.vim, "<Esc>") == BLK_OK);
        TEST_CHECK(screen_top(&self) < top);
        both_close(&self);
    }
}

// Somebody else writes after a step, and undo gives the number of before the step to another text,
// as it does after 4,294,967,296 edits. The places that the marks had then are not of this one.
static void test_a_number_that_starts_again(void) {
    static uint8_t texts[2][TEXT_MAX];
    uint32_t sizes[2] = {0};
    uint64_t taken = 0; // How many numbers the undo takes, which the first turn says.
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        both self;
        both_open(&self, "a1\nb2\nc3\nd4", "");
        bk_document *inside = bk_api_document(self.vim.document);
        const uint64_t before = inside->content;
        TEST_CHECK(vim_world_keys(&self.vim, "jmadd") == BLK_OK);
        together_gets(self.theirs.together, self.mine);
        other_puts(&self, 0, "new\n");
        together_gets(self.mine, self.theirs.together);
        if (turn == 1) {
            inside->content_count = before + UINT32_MAX + 1U - taken;
            inside->version += UINT32_MAX;
        }
        const uint64_t count = inside->content_count;
        TEST_CHECK(vim_world_keys(&self.vim, "u") == BLK_OK);
        taken = inside->content - count;
        TEST_CHECK(turn == 0 || inside->content == before + UINT32_MAX + 1U);
        (void)vim_world_keys(&self.vim, "G'ax");
        sizes[turn] = text_of(self.vim.document, texts[turn]);
        both_close(&self);
    }
    TEST_CHECK(sizes[0] == sizes[1] && memcmp(texts[0], texts[1], sizes[0]) == 0);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(test_keys_do_not_take_what_others_write),
        TEST_CASE(test_who_reads_stays_there), TEST_CASE(test_a_number_that_starts_again),
        TEST_CASE(test_others_write_between_the_keys)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

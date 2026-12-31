// The registers of Vim against a slow model of them, and what goes to the clipboards of the app.
#define BLK_UNSTABLE
#include "vim/registers.h"

#include "blinky.h"
#include "blinky_vim.h"

#include "test.h"
#include "text/app.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ROOM 64U
#define TEXT_MAX 40U
#define STEPS 200000U
#define CLIPBOARDS (BK_VIM_CLIPBOARD_STAR | BK_VIM_CLIPBOARD_PLUS)
#define BIG_BYTES (1U << 20U)

// The model --------------------------------------------------------------------------------------

/// Each register has its own room, and nothing of the others moves.
typedef struct model_register {
    uint8_t bytes[ROOM + 2U];
    uint32_t size;
    bk_vim_kind kind;
} model_register;

typedef struct model {
    model_register all[128]; // By the name.
    uint32_t unnamed;
} model;

static const char model_names[] = "0123456789-ab+*";

static uint32_t model_used(const model *self) {
    uint32_t used = 0;
    for (const char *name = model_names; *name != 0; name += 1) {
        used += self->all[(uint8_t)*name].size;
    }
    return used;
}

/// Without a limit. The text has more room than any one that fits.
static void model_put(model *self, uint32_t name, const bk_vim_register_text *text) {
    const bool adds = name >= 'A' && name <= 'Z';
    model_register *own = &self->all[adds ? name | 0x20U : name];
    if (!adds) *own = (model_register){.kind = text->kind};
    const bool is_lines = own->kind == BK_VIM_LINES || text->kind == BK_VIM_LINES;
    uint8_t bytes[ROOM + TEXT_MAX + 4U];
    uint32_t size = own->size;
    memcpy(bytes, own->bytes, size);
    const bool is_row = adds && !is_lines && own->kind == BK_VIM_BLOCK && size > 0;
    if (is_row) bytes[size++] = '\n';
    if (adds && is_lines && size > 0 && bytes[size - 1U] != '\n') bytes[size++] = '\n';
    if (text->text.size > 0) memcpy(bytes + size, text->text.bytes, text->text.size);
    size += text->text.size;
    if (adds && is_lines && (size == 0 || bytes[size - 1U] != '\n')) bytes[size++] = '\n';
    if (adds && is_lines) own->kind = BK_VIM_LINES;
    if (adds && !is_lines && own->size == 0) own->kind = text->kind;
    own->size = size;
    memcpy(own->bytes, bytes, size < sizeof(own->bytes) ? size : sizeof(own->bytes));
}

static void model_clipboards(
    model *self, uint32_t name, uint32_t clipboards, const bk_vim_register_text *text) {
    if (name != 0) return;
    if ((clipboards & BK_VIM_CLIPBOARD_PLUS) != 0) model_put(self, '+', text);
    if ((clipboards & BK_VIM_CLIPBOARD_STAR) != 0) model_put(self, '*', text);
}

static void model_yank(
    model *self, uint32_t name, uint32_t clipboards, const bk_vim_register_text *text) {
    const uint32_t own = name == 0 || name == '"' ? '0' : name;
    if (name == '_') return;
    model_put(self, own, text);
    self->unnamed = own >= 'A' && own <= 'Z' ? own | 0x20U : own;
    model_clipboards(self, name, clipboards, text);
}

static void model_delete(model *self, uint32_t name, uint32_t clipboards,
    const bk_vim_register_text *text, bool is_long, bool is_big) {
    const bool is_named = name != 0;
    const uint32_t own = name == '"' ? '0' : name;
    if (name == '_') return;
    if (is_named) model_put(self, own, text);
    if (is_named) self->unnamed = own >= 'A' && own <= 'Z' ? own | 0x20U : own;
    if (is_long || is_big) {
        for (uint32_t place = '9'; place > '1'; place -= 1) {
            self->all[place] = self->all[place - 1U];
        }
        model_put(self, '1', text);
        if (name < 'A' || name > 'Z') self->unnamed = '1';
    }
    if (!is_named && !is_long) {
        model_put(self, '-', text);
        self->unnamed = '-';
    }
    model_clipboards(self, name, clipboards, text);
}

/// The oldest deletes go, but the one that was just written, until the rest fits. `more` is the
/// room that is asked for and may not be used.
static bool model_fits(model *self, uint32_t kept, uint32_t more) {
    for (uint32_t place = '9'; place > '1' && model_used(self) + more > ROOM; place -= 1) {
        if (place != kept) self->all[place] = (model_register){0};
    }
    return model_used(self) + more <= ROOM;
}

/// How many bytes a capital letter did not use of the two that it asks for.
static uint32_t model_spare(const model *before, const model *after, uint32_t name, uint32_t size) {
    if (name < 'A' || name > 'Z') return 0;
    const uint32_t own = name | 0x20U;
    return before->all[own].size + size + 2U - after->all[own].size;
}

static void model_check(const model *self, const bk_vim_registers *registers) {
    TEST_CHECK(registers->used == model_used(self));
    TEST_CHECK(registers->used <= registers->room);
    for (const char *name = model_names; *name != 0; name += 1) {
        const model_register *own = &self->all[(uint8_t)*name];
        bk_vim_register_text read = {0};
        TEST_CHECK(bk_vim_register_read(registers, (uint8_t)*name, &read));
        TEST_CHECK(read.text.size == own->size);
        TEST_CHECK(own->size == 0 || memcmp(read.text.bytes, own->bytes, own->size) == 0);
        TEST_CHECK(own->size == 0 || read.kind == own->kind);
    }
}

static void the_registers_are_the_ones_of_a_model(void) {
    static const char names[] = {
        0, 0, 0, '"', '_', '0', '1', '2', '8', '9', '-', 'a', 'b', 'A', 'A', 'B', '+', '*'};
    static model now;
    static model next;
    uint8_t room[ROOM];
    now = (model){0};
    bk_vim_registers registers = {.bytes = room, .room = ROOM};
    test_random random = {334};
    uint32_t refused = 0;
    for (uint32_t step = 0; step < STEPS; step += 1) {
        uint8_t bytes[TEXT_MAX + 1U];
        const uint32_t most = test_random_next(&random) % 4U == 0 ? TEXT_MAX : 8U;
        const uint32_t size = test_random_next(&random) % (most + 1U);
        for (uint32_t at = 0; at < size; at += 1) {
            bytes[at] = (uint8_t)"abcdefg\n"[test_random_next(&random) % 8U];
        }
        const bk_vim_register_text text = {.text = {.bytes = bytes, .size = size},
            .kind = (bk_vim_kind)(test_random_next(&random) % 3U)};
        const uint32_t name = (uint8_t)names[test_random_next(&random) % sizeof(names)];
        const uint32_t clipboards = test_random_next(&random) % (CLIPBOARDS + 1U);
        const uint32_t how = test_random_next(&random) % 3U;
        const bool has_lines = test_random_next(&random) % 2U == 0;
        const bool is_big = test_random_next(&random) % 4U == 0;
        const bool is_long = has_lines || text.kind == BK_VIM_LINES;
        next = now;
        bool is_done = false;
        if (how == 0) {
            if (name == 0) continue;
            is_done = bk_vim_register_write(&registers, name, &text);
            if (name != '_') model_put(&next, name == '"' ? '0' : name, &text);
            if (name == '"') next.unnamed = '0';
        } else if (how == 1) {
            is_done = bk_vim_register_yank(&registers, name, clipboards, &text);
            model_yank(&next, name, clipboards, &text);
        } else {
            is_done = bk_vim_register_delete(
                &registers, name, clipboards, &text, has_lines, is_big);
            model_delete(&next, name, clipboards, &text, is_long, is_big);
        }
        // With a digit the text is in the next place after a delete.
        const bool goes_on = how == 2 && (is_long || is_big);
        const uint32_t kept = name == 0 ? 0 : name + (goes_on ? 1U : 0U);
        const uint32_t spare = model_spare(&now, &next, name, size);
        TEST_CHECK(is_done == model_fits(&next, kept, spare));
        if (is_done) now = next; // One that is refused changes nothing.
        if (is_done) TEST_CHECK(registers.unnamed == now.unnamed || now.unnamed == 0);
        refused += is_done ? 0U : 1U;
        model_check(&now, &registers);
    }
    TEST_CHECK(refused > STEPS / 100U);
    TEST_CHECK(refused < STEPS / 2U);
}

// The clipboards of the app ----------------------------------------------------------------------

typedef struct clipboard {
    char bytes[BIG_BYTES + 1U];
    uint32_t size;
    uint32_t kind;
    uint32_t writes;
} clipboard;

static clipboard plus;
static clipboard star;

/// Does what the engine asks for, as an app.
static void clipboards_serve(vim_world *world) {
    blk_vim_event event = {.size = sizeof(event)};
    while (blk_vim_event_next(world->vim, &event) == BLK_OK) {
        if (event.kind != BLK_VIM_EVENT_REQUEST) continue;
        TEST_CHECK(event.reg == '+' || event.reg == '*');
        clipboard *own = event.reg == '+' ? &plus : &star;
        if (event.request == BLK_VIM_REQUEST_CLIPBOARD_WRITE) {
            TEST_CHECK(event.text.text_bytes < sizeof(own->bytes));
            own->size = (uint32_t)event.text.text_bytes;
            if (own->size > 0) memcpy(own->bytes, event.text.text, own->size);
            own->bytes[own->size] = 0;
            own->kind = event.text_kind;
            own->writes += 1;
            continue;
        }
        TEST_CHECK(event.request == BLK_VIM_REQUEST_CLIPBOARD_READ);
        const blk_vim_reply reply = {.size = sizeof(reply),
            .text = {.text = (const uint8_t *)own->bytes, .text_bytes = own->size},
            .text_kind = own->kind};
        TEST_CHECK(blk_vim_answer(world->vim, event.request_number, &reply, 9) == BLK_OK);
    }
}

static void clipboards_start(void) {
    plus = (clipboard){.bytes = "OLD", .size = 3};
    star = (clipboard){.bytes = "OLD", .size = 3};
}

typedef struct clipboard_case {
    const char *option;
    const char *keys;
    const char *after;
    const char *plus;
    const char *star;
} clipboard_case;

/// As in Neovim 0.13 with a clipboard of its own.
static void a_delete_goes_to_the_clipboard(void) {
    static const clipboard_case cases[] = {
        {"unnamedplus", "yyp", "one two\none two\nthree\nfour", "one two\n", "OLD"},
        {"unnamedplus", "ddp", "three\none two\nfour", "one two\n", "OLD"},
        {"unnamedplus", "xp", "noe two\nthree\nfour", "o", "OLD"},
        {"unnamedplus", "dwjP", "two\none three\nfour", "one ", "OLD"},
        {"unnamedplus", "cwx<Esc>jP", "x two\nonethree\nfour", "one", "OLD"},
        {"unnamedplus", "ccx<Esc>p", "x\none two\nthree\nfour", "one two\n", "OLD"},
        {"unnamedplus", "yiwwviwp", "one one\nthree\nfour", "two", "OLD"},
        {"unnamedplus", "yiwwviwP", "one one\nthree\nfour", "one", "OLD"},
        {"unnamedplus", "\"_ddp", "tOLDhree\nfour", "OLD", "OLD"},
        {"unnamedplus", "\"add\"ap", "three\none two\nfour", "OLD", "OLD"},
        {"unnamedplus", "\"addp", "tOLDhree\nfour", "OLD", "OLD"},
        {"unnamedplus", "l<C-v>jd", "oe two\ntree\nfour", "n\nh", "OLD"},
        {"unnamed", "ddp", "three\none two\nfour", "OLD", "one two\n"},
        {"unnamed", "xp", "noe two\nthree\nfour", "OLD", "o"},
        {"unnamed,unnamedplus", "yiwP", "oneone two\nthree\nfour", "one", "one"},
        {"unnamed,unnamedplus", "dd", "three\nfour", "one two\n", "one two\n"},
        {"", "dd", "three\nfour", "OLD", "OLD"},
        {"", "\"+dd\"+p", "three\none two\nfour", "one two\n", "OLD"},
        {"", "\"+x\"+p", "noe two\nthree\nfour", "o", "OLD"},
        {"", "\"*cwx<Esc>", "x two\nthree\nfour", "OLD", "one"},
        {"", "V\"+d", "three\nfour", "one two\n", "OLD"},
        {"", ":d +<CR>\"+p", "three\none two\nfour", "one two\n", "OLD"},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        const clipboard_case *own = &cases[index];
        char line[64] = "set clipboard=";
        vim_world world;
        vim_world_open(&world, vim_piece("one two\nthree\nfour"), 0, (vim_world_size){0});
        test_text_add(line, sizeof(line), own->option);
        TEST_CHECK(vim_world_command(&world, line) == BLK_OK);
        clipboards_start();
        const blk_result typed = vim_world_keys(&world, own->keys);
        TEST_CHECK(typed == BLK_OK || typed == BLK_BUSY);
        clipboards_serve(&world);
        char text[256];
        (void)vim_world_text(&world, text, sizeof(text));
        TEST_CHECK(strcmp(text, own->after) == 0);
        TEST_CHECK(strcmp(plus.bytes, own->plus) == 0);
        TEST_CHECK(strcmp(star.bytes, own->star) == 0);
        vim_world_close(&world);
    }
}

/// What a row of a block, a line whose indentation nobody typed, and nothing at all leave in a
/// register. As Neovim 0.13 and 0.9.5.
static void blocks_and_nothing_are_kept_as_in_vim(void) {
    static const struct {
        const char *text;
        const char *keys;
        const char *after;
        uint64_t cursor;
    } cases[] = {
        {"abcd\nefgh", "<C-v>j\"ayl<C-v>j\"Ay$\"ap", "abcda\nefghe\n    b\n    f", 4},
        {"abcd\nefgh", "<C-v>j\"ayl\"Ayl$\"ap", "abcda\nefghe\n    b", 4},
        {"abcd\nefgh", "\"ayl<C-v>j\"Ay$\"ap", "abcdaa\ne\nefgh", 4},
        {"abcd\nefgh", "<C-v>j\"ayl\"Ayy\"ap", "abcd\na\ne\nabcd\nefgh", 5},
        {"  one\nx", ":set ai<CR>yyo<C-r><C-o>\"<Esc>", "  one\n  one\n\nx", 12},
        {"  one\nx", ":set ai<CR>yyo<C-r><C-p>\"<Esc>", "  one\n  one\n\nx", 12},
        {"  one\nx", ":set ai<CR>yyo<C-r><C-o>\"z<Esc>", "  one\n  one\nz  \nx", 12},
        {"  one\nx", ":set ai<CR>yyo<C-r><C-o>\"<CR><Esc>", "  one\n  one\n\n\nx", 13},
        {"  one\nx", ":set ai<CR>yyo<C-r><C-o>\"<C-r><C-o>\"<Esc>", "  one\n  one\n  one\n\nx", 18},
        {"  one\nx", ":set ai<CR>yyo<C-r><C-o>\"<Up><Esc>", "  one\n  one\n\nx", 6},
        {"  one\nx", ":set ai<CR>yyo <BS><C-r><C-o>\"<Esc>", "  one\n  one\n  \nx", 12},
        {"  one\nx", ":set ai<CR>yyO<C-r><C-o>\"<Esc>", "  one\n\n  one\nx", 6},
        {"  one\nx", ":set ai<CR>yycc<C-r><C-o>\"<Esc>", "  one\n\nx", 6},
        {"  one\nx", ":set ai<CR>yyo<C-r><C-o>\"<Esc>.", "  one\n  one\n\n  one\n\nx", 19},
        {"one two\n\nab", "ywj<C-v>dp", "one two\none \nab", 11},
        {"one two\n\nab", "ywj<C-v>Dp", "one two\none \nab", 11},
        {"one two\n\nab", "ywj<C-v>\"adp", "one two\none \nab", 11},
        {"one two\n\nab", "ywj<C-v>cx<Esc>ggP", " one two\nx\nab", 0},
        {"one two\n\n\nab", "ywj<C-v>jdggP", " one two\n\n\nab", 0},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece(cases[index].text), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, cases[index].keys) == BLK_OK);
        vim_world_check(&world, cases[index].after, cases[index].cursor);
        vim_world_close(&world);
    }
}

/// A block is put in the same way when it goes to the clipboard of the app and comes back.
static void a_block_is_as_wide_after_the_clipboard(void) {
    static const char *const texts[] = {"x\ty\nab\tcd\n\n\t\tz",
        "\xE4\xB8\x80\t\xE4\xB8\x80\nabc\n\ta b", "one two\n\nthree  four"};
    static const char *const blocks[] = {"<C-v>j", "<C-v>jl", "<C-v>jll", "l<C-v>jj", "l<C-v>jjl",
        "<C-v>jj$", "ll<C-v>jh", "w<C-v>j", "<C-v>"};
    static const char *const puts[] = {"yP", "yp", "y2P", "yjgp", "yo<C-r><C-o>\"<Esc>"};
    for (uint32_t index = 0; index < 3U * 9U * 5U; index += 1) {
        char keys[64] = "";
        char after[2][256];
        test_text_add(keys, sizeof(keys), blocks[index / 5U % 9U]);
        test_text_add(keys, sizeof(keys), puts[index % 5U]);
        for (uint32_t way = 0; way < 2; way += 1) {
            vim_world world;
            vim_world_open(&world, vim_piece(texts[index / 45U]), 0, (vim_world_size){0});
            const char *option = way == 0 ? "set clipboard=" : "set clipboard=unnamedplus";
            TEST_CHECK(vim_world_command(&world, option) == BLK_OK);
            clipboards_start();
            const blk_result typed = vim_world_keys(&world, keys);
            // Only a put that reads the clipboard waits for the app.
            TEST_CHECK(typed == BLK_OK || (way == 1 && typed == BLK_BUSY));
            clipboards_serve(&world);
            (void)vim_world_text(&world, after[way], sizeof(after[way]));
            vim_world_close(&world);
        }
        if (strcmp(after[0], after[1]) != 0) {
            (void)printf("%s: [%s] is not [%s]\n", keys, after[1], after[0]);
        }
        TEST_CHECK(strcmp(after[0], after[1]) == 0);
    }
}

/// The app does not say how wide a block is, so the widest line does. As with `setreg` of Neovim
/// 0.13.
static void a_block_of_the_app_is_as_wide_as_its_widest_line(void) {
    static const struct {
        const char *block;
        const char *more; // For the same register, with its capital letter.
        const char *after;
    } cases[] = {
        {"a\nlong\nb", NULL, "1a   234\n1long234\n1b   234"},
        {"long\na", NULL, "1long234\n1a   234\n1234"},
        {"\xE4\xB8\x80\nabc", NULL, "1\xE4\xB8\x80 234\n1abc234\n1234"},
        {"a\r\nlong\r\nb", NULL, "1a   234\n1long234\n1b   234"},
        {"", NULL, "1234\n1234\n1234"},
        {"a", "long", "1a   234\n1long234\n1234"},
        {"a", "\nlong", "1a   234\n1    234\n1long234"},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        for (uint32_t way = 0; way < 2; way += 1) {
            if (way == 1 && cases[index].more != NULL) continue;
            vim_world world;
            vim_world_open(&world, vim_piece("1234\n1234\n1234"), 0, (vim_world_size){0});
            const blk_piece block = vim_piece(cases[index].block);
            clipboards_start();
            if (way == 0) {
                TEST_CHECK(blk_vim_register_set(world.vim, 'a', block, BLK_VIM_BLOCK) == BLK_OK);
            } else {
                plus = (clipboard){.size = (uint32_t)block.text_bytes, .kind = BLK_VIM_BLOCK};
                memcpy(plus.bytes, block.text, (size_t)block.text_bytes);
            }
            if (cases[index].more != NULL) {
                const blk_piece more = vim_piece(cases[index].more);
                TEST_CHECK(blk_vim_register_set(world.vim, 'A', more, BLK_VIM_BLOCK) == BLK_OK);
            }
            const blk_result typed = vim_world_keys(&world, way == 0 ? "\"ap" : "\"+p");
            TEST_CHECK(typed == BLK_OK || typed == BLK_BUSY);
            clipboards_serve(&world);
            char text[256];
            (void)vim_world_text(&world, text, sizeof(text));
            if (strcmp(text, cases[index].after) != 0)
                (void)printf("%u %u: %s\n", index, way, text);
            TEST_CHECK(strcmp(text, cases[index].after) == 0);
            vim_world_close(&world);
        }
    }
}

/// Lines of 25 bytes. The world has 64 KiB for the texts of the events, as usual.
static char *many_lines(uint32_t lines) {
    char *text = malloc(((size_t)lines * 25U) + 1U);
    TEST_CHECK(text != NULL);
    for (uint32_t line = 0; line < lines; line += 1) {
        memcpy(text + ((size_t)line * 25U), "abcdefghijklmnopqrstuvwx\n", 25);
    }
    text[(size_t)lines * 25U] = 0;
    return text;
}

static void a_copy_is_as_large_as_a_register(void) {
    const uint32_t lines = 40000; // Almost a megabyte.
    char *text = many_lines(lines);
    vim_world world;
    vim_world_open(&world, vim_piece(text), 0, (vim_world_size){.document_bytes = 4U << 20U});
    // One with the usual limits.
    blk_vim_destroy(world.vim);
    const blk_vim_options options = {
        .size = sizeof(options), .allocator = app_allocator(&world.memory)};
    TEST_CHECK(blk_vim_create(&options, &world.vim) == BLK_OK);
    TEST_CHECK(blk_vim_window_open(world.vim, world.document, world.editor, NULL, &world.window) ==
               BLK_OK);
    clipboards_start();
    TEST_CHECK(vim_world_keys(&world, "\"+yG") == BLK_OK);
    clipboards_serve(&world);
    TEST_CHECK(plus.writes == 1);
    TEST_CHECK(plus.kind == BLK_VIM_LINES);
    TEST_CHECK(plus.size == (lines * 25U) + 1U); // The last line is empty.
    TEST_CHECK(memcmp(plus.bytes, text, (size_t)lines * 25U) == 0);
    TEST_CHECK(vim_world_keys(&world, "\"+dG") == BLK_OK);
    clipboards_serve(&world);
    TEST_CHECK(plus.writes == 2);
    vim_world_check(&world, "", 0);
    vim_world_close(&world);
    free(text);
}

/// The events have 256 places, and nobody takes one before the end.
static void one_write_waits_for_each_clipboard(void) {
    static const char *const keys[] = {":%normal yyAx<CR>", ":%normal ddOx<CR>"};
    for (uint32_t index = 0; index < 2; index += 1) {
        char *text = many_lines(1000);
        vim_world world;
        vim_world_open(&world, vim_piece(text), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_command(&world, "set clipboard=unnamed,unnamedplus") == BLK_OK);
        clipboards_start();
        TEST_CHECK(vim_world_keys(&world, keys[index]) == BLK_OK);
        clipboards_serve(&world);
        TEST_CHECK(plus.writes == 1);
        TEST_CHECK(star.writes == 1);
        static char after[WORLD_DOCUMENT_BYTES];
        const uint32_t size = vim_world_text(&world, after, sizeof(after));
        uint32_t letters = 0;
        for (uint32_t at = 0; at + 1U < size; at += 1) {
            if (after[at] == 'x' && after[at + 1U] == '\n') letters += 1;
        }
        TEST_CHECK(letters >= 1000U);
        vim_world_close(&world);
        free(text);
    }
}

static void the_app_writes_the_register_without_a_name(void) {
    vim_world world;
    blk_piece text = {0};
    uint32_t kind = 9;
    vim_world_open(&world, vim_piece("one"), 0, (vim_world_size){0});
    TEST_CHECK(vim_world_keys(&world, "x") == BLK_OK);
    TEST_CHECK(blk_vim_register_set(world.vim, '"', vim_piece("two\n"), BLK_VIM_LINES) == BLK_OK);
    TEST_CHECK(blk_vim_register_get(world.vim, '"', &text, &kind) == BLK_OK);
    TEST_CHECK(text.text_bytes == 4 && memcmp(text.text, "two\n", 4) == 0);
    TEST_CHECK(kind == BLK_VIM_LINES);
    TEST_CHECK(vim_world_keys(&world, "p") == BLK_OK);
    vim_world_check(&world, "ne\ntwo", 3);
    vim_world_close(&world);
}

/// Some commands, each one whole, and what the register of a macro has of them. Many of them wait
/// for the clipboard, and then their keys are done again.
typedef struct macro_part {
    const char *keys;
    const char *recorded;
} macro_part;

static const macro_part macro_parts[] = {{"p", "p"}, {"2P", "2P"}, {"\"+P", "\"+P"},
    {"\"*p", "\"*p"}, {"gp", "gp"}, {"]p", "]p"}, {"viw\"+p", "viw\"+p"}, {"Vp", "Vp"},
    {"A<C-r>+<Esc>", "A\x12+\x1b"}, {"I<C-r><C-o>*<Esc>", "I\x12\x0f*\x1b"},
    {"R<C-r>+<Esc>", "R\x12+\x1b"}, {":s/o/<C-r>+/<CR>", ":s/o/\x12+/\r"},
    {":put +<CR>", ":put +\r"}, {"Q", "Q"}, {"A~<Esc>", "A~\x1b"}, {"j", "j"}, {"x", "x"},
    {"yiw", "yiw"}, {"dd", "dd"}, {".", "."}, {"@b", "@b"}, {"u", "u"}};

#define MACRO_RUNS 400U
#define MACRO_PARTS 6U

static void macro_check(const vim_world *world, const char *recorded) {
    blk_piece text = {0};
    uint32_t kind = 0;
    TEST_CHECK(blk_vim_register_get(world->vim, 'a', &text, &kind) == BLK_OK);
    const bool is_same = text.text_bytes == strlen(recorded) &&
                         memcmp(text.text, recorded, (size_t)text.text_bytes) == 0;
    if (!is_same) {
        (void)fprintf(stderr, "[%.*s] is not [%s]\n", (int)text.text_bytes, (const char *)text.text,
            recorded);
    }
    TEST_CHECK(is_same);
}

/// A macro is what was typed, once, whoever has to wait. The app answers after each command, or
/// when all of them were typed.
static void a_macro_is_what_was_typed(void) {
    test_random random = {.state = 421};
    for (uint32_t run = 0; run < MACRO_RUNS; run += 1) {
        const bool is_late = run % 2U == 0;
        char keys[256] = "qa";
        char recorded[256] = "";
        vim_world world;
        vim_world_open(&world, vim_piece("one two\nthree\nfour"), 0, (vim_world_size){0});
        clipboards_start();
        if (run % 4U < 2U) TEST_CHECK(vim_world_command(&world, "set cb=unnamedplus") == BLK_OK);
        TEST_CHECK(vim_world_command(&world, "nnoremap Q \"+Pj") == BLK_OK);
        TEST_CHECK(vim_world_command(&world, "inoremap ~ <C-r>+") == BLK_OK);
        TEST_CHECK(
            blk_vim_register_set(world.vim, 'b', vim_piece("\"+P"), BLK_VIM_CHARS) == BLK_OK);
        for (uint32_t part = 0; part < MACRO_PARTS; part += 1) {
            const uint64_t choice = test_random_next(&random) >> 8U;
            const macro_part *one =
                &macro_parts[choice % (sizeof(macro_parts) / sizeof(macro_parts[0]))];
            test_text_add(keys, sizeof(keys), one->keys);
            test_text_add(recorded, sizeof(recorded), one->recorded);
            if (is_late) continue;
            (void)vim_world_keys(&world, keys);
            clipboards_serve(&world);
            keys[0] = 0;
        }
        test_text_add(keys, sizeof(keys), "q");
        (void)vim_world_keys(&world, keys);
        clipboards_serve(&world);
        TEST_CHECK(vim_world_state(&world).recording == 0);
        macro_check(&world, recorded);
        vim_world_close(&world);
    }
}

/// A command that waited for it ends, and the next key is a key again.
static void a_text_larger_than_the_registers_is_refused(void) {
    const blk_piece large = vim_piece("from\nafar");
    vim_world world = {0};
    vim_world_open(&world, vim_piece("ab"), 0, (vim_world_size){.least = VIM_WORLD_LEAST_TEXT});
    TEST_CHECK(blk_vim_register_set(world.vim, 'a', large, BLK_VIM_CHARS) == BLK_LIMIT_REACHED);
    TEST_CHECK(blk_vim_register_set(world.vim, '+', large, BLK_VIM_CHARS) == BLK_LIMIT_REACHED);
    TEST_CHECK(vim_world_keys(&world, "\"+p") == BLK_OK);
    blk_vim_event event = {.size = sizeof(event)};
    while (event.kind != BLK_VIM_EVENT_REQUEST) {
        TEST_CHECK(blk_vim_event_next(world.vim, &event) == BLK_OK);
    }
    TEST_CHECK(event.request == BLK_VIM_REQUEST_CLIPBOARD_READ);
    const blk_vim_reply reply = {.size = sizeof(reply), .text = large};
    const blk_result done = blk_vim_answer(world.vim, event.request_number, &reply, world.time);
    TEST_CHECK(done == BLK_LIMIT_REACHED);
    TEST_CHECK(vim_world_state(&world).message.text_bytes > 0);
    vim_world_check(&world, "ab", 0);
    TEST_CHECK(vim_world_keys(&world, "~") == BLK_OK);
    vim_world_check(&world, "Ab", 1);
    vim_world_close(&world);
}

#define LAST_TEXT_MAX 1024U
#define LAST_SIZE_MIN 9U // The least room is 16.
#define LAST_SIZES 12U

/// A command that reads what was inserted, and what it does if nothing is there.
typedef struct last_reader {
    const char *keys;
    const char *empty;
} last_reader;

static const last_reader last_readers[] = {{"o<C-a><Esc>", "o<Esc>"}, {"o<C-r>.<Esc>", "o<Esc>"},
    {"o<C-r><C-r>.<Esc>", "o<Esc>"}, {"\".p", ""}, {"\".P", ""}, {"3\".p", ""}, {"v\".p", ""},
    {"V\".p", ""}, {":put .<CR>", ""}, {":put! .<CR>", ""}, {":s/$/\\=@./<CR>", ""},
    {":normal o<C-v><C-a>z<CR>", "o<Esc>"}, {"@.", ""}, {":s/$/<C-r>./<CR>", ":s/$//<CR>"}};

/// Types some letters, or gives them at once as an app, and then one of those commands.
static void last_run(
    vim_world *world, uint32_t least, uint32_t size, uint32_t way, const char *keys) {
    static const char letters[] =
        "ion \xC3\xB1 un two \xC3\xA9 three - four five six \xE6\x97\xA5 seven eight";
    char typed[sizeof(letters)] = {0};
    uint32_t end = size;
    while (((uint8_t)letters[end] & 0xC0U) == 0x80U) end += 1;
    memcpy(typed, letters, end);
    vim_world_open(world, vim_piece("one\ntwo"), 0, (vim_world_size){.least = least});
    TEST_CHECK(vim_world_keys(world, "i") == BLK_OK);
    if (way == 0) TEST_CHECK(vim_world_keys(world, typed) == BLK_OK);
    if (way == 1) {
        TEST_CHECK(blk_vim_text(world->vim, world->window, vim_piece(typed), 0) == BLK_OK);
    }
    if (way == 2) TEST_CHECK(vim_world_keys(world, "q<BS><CR>") == BLK_OK);
    if (way == 2) TEST_CHECK(vim_world_keys(world, typed) == BLK_OK);
    TEST_CHECK(vim_world_keys(world, "<Esc>") == BLK_OK);
    TEST_CHECK(vim_world_command(world, "set cpo&") != BLK_BUSY); // The message of before goes.
    (void)vim_world_keys(world, keys);
}

static const char last_is_lost[] = "The last insert was too long to be kept";

/// With little room for an insert, who asks for the last one gets all of it, or nothing and a
/// message. Never a part (#778).
static void the_last_insert_is_whole_or_it_is_not_there(void) {
    static char texts[3][LAST_TEXT_MAX];
    uint32_t wrong = 0;
    uint32_t lost = 0;
    uint32_t kept = 0;
    for (uint32_t run = 0; run < 3U * LAST_SIZES; run += 1) {
        for (uint32_t index = 0; index < sizeof(last_readers) / sizeof(last_readers[0]);
            index += 1) {
            const last_reader *reader = &last_readers[index];
            vim_world worlds[3];
            for (uint32_t which = 0; which < 3U; which += 1) {
                last_run(&worlds[which], which == 0 ? VIM_WORLD_LEAST_INSERT : 0U,
                    LAST_SIZE_MIN + run / 3U, run % 3U, which < 2U ? reader->keys : reader->empty);
                (void)vim_world_text(&worlds[which], texts[which], sizeof(texts[which]));
            }
            const blk_piece says = vim_world_state(&worlds[0]).message;
            const bool is_lost = says.text_bytes == sizeof(last_is_lost) - 1U &&
                                 memcmp(says.text, last_is_lost, sizeof(last_is_lost) - 1U) == 0;
            const char *wanted = texts[is_lost ? 2 : 1];
            lost += is_lost ? 1U : 0U;
            kept += is_lost ? 0U : 1U;
            if (strcmp(texts[0], wanted) != 0) {
                wrong += 1;
                (void)fprintf(stderr, "%s after %u bytes, way %u: [%s], and not [%s]\n",
                    reader->keys, LAST_SIZE_MIN + run / 3U, run % 3U, texts[0], wanted);
            }
            for (uint32_t which = 0; which < 3U; which += 1) vim_world_close(&worlds[which]);
        }
    }
    TEST_CHECK(wrong == 0);
    TEST_CHECK(lost > 100);
    TEST_CHECK(kept > 100);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(the_registers_are_the_ones_of_a_model),
        TEST_CASE(a_delete_goes_to_the_clipboard), TEST_CASE(a_macro_is_what_was_typed),
        TEST_CASE(a_block_of_the_app_is_as_wide_as_its_widest_line),
        TEST_CASE(blocks_and_nothing_are_kept_as_in_vim),
        TEST_CASE(a_block_is_as_wide_after_the_clipboard),
        TEST_CASE(a_copy_is_as_large_as_a_register), TEST_CASE(one_write_waits_for_each_clipboard),
        TEST_CASE(the_app_writes_the_register_without_a_name),
        TEST_CASE(a_text_larger_than_the_registers_is_refused),
        TEST_CASE(the_last_insert_is_whole_or_it_is_not_there)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

// A document without room for a command: the app reserves, and all ends as if it had the room from
// the start.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_vim.h"

#include "test.h"
#include "vim_world.h"
#include "vim_writers.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LINES 1500U
#define MANY_LINES 12000U
#define LITTLE_BYTES (1U << 16U)
#define KEYS_MAX 6U
#define PLACE_KEYS 3U
#define PLACE_BYTES 1024U // With less, each edit asks for more.
#define PLACE_SIZES 80U
#define MANY_STEPS 65536U // So that memory is what a command lacks, and not steps of undo.
#define ASKED_TIMES 4U    // The most that a register may ask for, over the same letters by hand.
#define ASKED_MORE_BYTES (1U << 22U)
#define QUESTIONS_MAX 4U // Of a command, before the one that is refused.
#define MARKS "ABCDEab"  // The ones that are looked at.
#define MARKS_COUNT (sizeof(MARKS) - 1U)
#define NOW_BYTES ((1U << 21U) + 1U)
#define COLUMNS 80U
#define ROWS 22U
/// The puts over an area that are made by chance.
#define AREA_ROUNDS 1200U
#define AREA_LINES 40U
#define AREA_WORDS 600U // Of the long line.
#define AREA_BYTES 8192U
/// The room that is left half of the times. The other ones it is about what the put writes.
#define AREA_LITTLE 3000U
#define AREA_PLENTY (1U << 22U)
/// What a snapshot has of the memory of a document.
#define HELD_BYTES 30000U
/// The room for it and for the edits that leave it there.
#define HELD_ROOM (HELD_BYTES + 1024U)

static char lines_text[LITTLE_BYTES];
static uint32_t lines_bytes;

/// Lines of some 26 bytes, so that little is left of the document.
static blk_piece lines_make(void) {
    lines_bytes = 0;
    for (uint32_t line = 0; line < LINES; line += 1) {
        const int added = snprintf(lines_text + lines_bytes, sizeof(lines_text) - lines_bytes,
            "%s one two, a%u b(c %u) one\n", line % 3U == 0 ? "x" : "y", line, line * 7U);
        TEST_CHECK(added > 0);
        lines_bytes += (uint32_t)added;
    }
    return (blk_piece){.text = (const uint8_t *)lines_text, .text_bytes = lines_bytes};
}

/// The bytes that a document of these lines has free, or almost.
static vim_world_size lines_room(uint32_t free_bytes) {
    return (vim_world_size){
        .document_bytes = lines_bytes + free_bytes, .columns = COLUMNS, .rows = ROWS};
}

static void same_text(vim_world *world, vim_world *other) {
    static char text[NOW_BYTES];
    static char text_other[NOW_BYTES];
    const uint32_t size = vim_world_text(world, text, sizeof(text));
    TEST_CHECK(size == vim_world_text(other, text_other, sizeof(text_other)));
    TEST_CHECK(memcmp(text, text_other, size) == 0);
}

static void same_registers(vim_world *world, vim_world *other, const char *names) {
    for (const char *name = names; *name != 0; name += 1) {
        blk_piece text = {0};
        blk_piece text_other = {0};
        uint32_t kind = 0;
        uint32_t kind_other = 0;
        const blk_result got = blk_vim_register_get(world->vim, (uint8_t)*name, &text, &kind);
        TEST_CHECK(
            got == blk_vim_register_get(other->vim, (uint8_t)*name, &text_other, &kind_other));
        TEST_CHECK(kind == kind_other);
        TEST_CHECK(text.text_bytes == text_other.text_bytes);
        TEST_CHECK(text.text_bytes == 0 ||
                   memcmp(text.text, text_other.text, (size_t)text.text_bytes) == 0);
    }
}

/// A command that waits in its middle shows no more of it than one that does not.
static void same_screen(const vim_world *world, const vim_world *other) {
    blk_view_info info = {.size = sizeof(info)};
    blk_view_info info_other = {.size = sizeof(info_other)};
    if (world->view == NULL || other->view == NULL) return;
    TEST_CHECK(blk_view_info_get(world->view, &info) == BLK_OK);
    TEST_CHECK(blk_view_info_get(other->view, &info_other) == BLK_OK);
    TEST_CHECK(info.scroll_top == info_other.scroll_top);
}

static void same_worlds(vim_world *world, vim_world *other) {
    const blk_vim_state state = vim_world_state(world);
    const blk_vim_state state_other = vim_world_state(other);
    TEST_CHECK(state.mode == state_other.mode);
    TEST_CHECK(state.cursor == state_other.cursor);
    TEST_CHECK(state.message_level == state_other.message_level);
    TEST_CHECK(state.message.text_bytes == state_other.message.text_bytes);
    TEST_CHECK((state.flags & BLK_VIM_STATE_WAITING) == 0);
    TEST_CHECK(state.missing_bytes == 0);
    same_text(world, other);
    same_screen(world, other);
    same_registers(world, other, "\"0123-abq./:");
}

/// Each part of the keys is a call. `rooms` is how many requests there are at least.
typedef struct room_case {
    const char *keys[KEYS_MAX];
    uint32_t free_bytes;
    uint32_t rooms;
} room_case;

static void check_room(const room_case *one) {
    vim_world little;
    vim_world large;
    const blk_piece text = lines_make();
    vim_world_open(&little, text, 0, lines_room(one->free_bytes));
    vim_world_open(&large, text, 0,
        (vim_world_size){.document_bytes = 1U << 26U, .columns = COLUMNS, .rows = ROWS});
    little.gives_room = true;
    large.gives_room = true; // It asks for none, and what it says is counted.
    for (uint32_t index = 0; index < KEYS_MAX && one->keys[index] != NULL; index += 1) {
        const blk_result done = vim_world_keys(&little, one->keys[index]);
        const blk_result done_other = vim_world_keys(&large, one->keys[index]);
        if (done != BLK_OK || done_other != BLK_OK) {
            (void)fprintf(stderr, "%s: %d and %d\n", one->keys[index], done, done_other);
        }
        TEST_CHECK(done == BLK_OK && done_other == BLK_OK);
        same_worlds(&little, &large);
        if (little.said != large.said) {
            (void)fprintf(
                stderr, "%s: says %u and %u\n", one->keys[index], little.said, large.said);
        }
        TEST_CHECK(little.said == large.said);
    }
    if (little.rooms_given < one->rooms) (void)fprintf(stderr, "%s\n", one->keys[0]);
    TEST_CHECK(little.rooms_given >= one->rooms);
    // Every step of undo is the same too.
    for (uint32_t step = 0; step < 40; step += 1) {
        TEST_CHECK(vim_world_keys(&little, "u") == BLK_OK);
        TEST_CHECK(vim_world_keys(&large, "u") == BLK_OK);
        same_worlds(&little, &large);
    }
    TEST_CHECK(vim_world_keys(&little, "40<C-r>") == BLK_OK);
    TEST_CHECK(vim_world_keys(&large, "40<C-r>") == BLK_OK);
    same_worlds(&little, &large);
    vim_world_close(&little);
    vim_world_close(&large);
}

static void a_command_goes_on_after_the_room(void) {
    const test_part part = test_part_asked();
    static const room_case cases[] = {
        {{">G", "j.", "3j>>"}, 256, 1},
        {{"3>G", "j2."}, 0, 1},
        {{":%s/one/three/g<CR>", "u", "<C-r>", ":s/x/y/|s//z/<CR>"}, 256, 1},
        {{":%s/t\\(w\\)o/&\\1&/g|%s/a/bb/|1d<CR>", "u", "<C-r>"}, 1024, 1},
        {{":g/x/d<CR>", "p", "u"}, 0, 1},
        {{":g/x/s/one/a much longer text than before/g<CR>", "."}, 2048, 1},
        {{":g/x/t.|s/one/12345678901234567890/|normal! Aend<CR>"}, 2048, 1},
        {{"yG", "p", ".", "\"bP"}, 256, 1},
        {{"\"ayG", "3\"ap", "u", "<C-r>"}, 256, 1},
        {{"qqAthe end of this line<Esc>jq", "120@q", "."}, 1024, 1},
        {{"200ia word <Esc>", "j."}, 512, 1},
        {{"900oab<lt>c<Esc>", "."}, 512, 1},
        {{"yGVjp", "j\"_dd", "V9jp"}, 0, 1},
        {{"<C-v>800jIbefore<Esc>", "j."}, 512, 1},
        {{"dGu", "ggcGnew<Esc>u", "<C-r>"}, 0, 1},
        {{":%normal! A and more at the end<CR>", "u", "<C-r>"}, 1024, 1},
        {{":sort! n<CR>", ":%j<CR>", "ggg~G"}, 0, 1},
        {{"gUG", "g?G", "g~G", "guG"}, 0, 1},
        {{":set tw=20<CR>A and more at the end<Esc>", "j.", "300ofive six<Esc>", "u"}, 512, 1},
        {{":set tw=9 fo+=ro cms=//\\ %s<CR>", "300o// ab cd ef<Esc>", "Rone two six<CR>five"}, 512,
            1},
        {{"900G", "gU``", "``", "<C-o>", "g?''"}, 0, 1}, // The motion changes where it goes.
        // It waits far from the lines that the screen shows, and ends farther.
        {{":2,16y<CR>", ":normal! 900Ggp<CR>", "gg", ":normal! 600G2gp<CR>"}, 0, 1},
        // And these change the pattern that they start from.
        {{"/two<CR>gg", ">//;/x<CR>", "u"}, 0, 1},
        {{"/one<CR>gg", "://;/x/,$s/$/ and more/<CR>", "n"}, 0, 1},
        {{"/one<CR>gg", ":1,//;?x?t$<CR>", "n"}, 0, 1},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        if (index % part.count == part.at) check_room(&cases[index]);
    }
}

/// Some say something before they ask, which is said once. The others start from a pattern that
/// they change.
static void a_command_that_waits_says_things_once(void) {
    static const room_case cases[] = {
        {{"G$", "gU/two<CR>", "u"}, 0, 1},
        {{"gg", "g~?two<CR>", "u"}, 0, 1},
        {{":set nows<CR>G$", "gU/two<CR>", ":v/one/s/x/yy/<CR>"}, 0, 0},
        {{"/one<CR>gg", ":\\/;/x/,$s/$/ and more/<CR>", ":\\/<CR>"}, 0, 1},
        {{":2s/two/~2/<CR>", ":\\&;/x/,$s/$/ ~ more/<CR>", ":&&<CR>"}, 0, 1},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        check_room(&cases[index]);
    }
}

/// Letter by letter, broken in lines, in the rows of a block, over others, and with tabs that are
/// written as blanks. The room is for all of them, as the first ones cannot be taken back.
static void a_register_that_is_typed_waits_before_its_first_letter(void) {
    const test_part part = test_part_asked();
    static const room_case cases[] = {
        {{"\"ayG", "jo<C-r>a<Esc>", "."}, 256, 1},
        {{":set tw=9<CR>600J0\"ay$", "o  <C-r>a<Esc>", "."}, 256, 1},
        {{"\"ay9jggqbix<Tab><Esc>q", "<C-v>9jI<C-r>b<C-r>a<Esc>"}, 256, 0},
        // More than the least that a document grows, which the first letter gets in any case.
        {{"16J0\"ay$", "j0<C-v>250jI<C-r>a<Esc>"}, 256, 1},
        {{"\"ay99jgg", "R<C-r>a<Esc>", "."}, 256, 1},
        {{":set et sw=8 ts=8<CR>:1,300s/ /\\t/g<CR>gg\"ay300j", "Go<C-r>a<Esc>"}, 256, 1},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        if (index % part.count == part.at) check_room(&cases[index]);
    }
}

/// How much the app reserved for some keys, in a document of so many short lines with little room.
/// The first ones fill a register, and are not counted.
static uint64_t bytes_reserved(uint32_t lines, const char *first, const char *keys) {
    static char text[MANY_LINES * 4U];
    TEST_CHECK(lines <= MANY_LINES);
    uint32_t bytes = 0;
    for (uint32_t line = 0; line < lines; line += 1) {
        const int added = snprintf(text + bytes, sizeof(text) - bytes, "%u\n", line % 100U);
        TEST_CHECK(added > 0);
        bytes += (uint32_t)added;
    }
    vim_world world;
    vim_world_open(&world, (blk_piece){.text = (const uint8_t *)text, .text_bytes = bytes - 1U}, 0,
        (vim_world_size){.document_bytes = bytes + LITTLE_BYTES, .undo_steps = MANY_STEPS});
    world.gives_room = true;
    blk_document_info before = {.size = sizeof(before)};
    blk_document_info after = {.size = sizeof(after)};
    TEST_CHECK(vim_world_keys(&world, first) == BLK_OK);
    TEST_CHECK(blk_document_info_get(world.document, &before) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, keys) == BLK_OK);
    TEST_CHECK(blk_document_info_get(world.document, &after) == BLK_OK);
    TEST_CHECK(after.version > before.version);
    vim_world_close(&world);
    return after.reserved_bytes - before.reserved_bytes;
}

/// The room of a register is asked for at once, and by hand each letter asks for its own. An app
/// that gives only so much would refuse one that asks for many times more than it needs.
static void a_register_asks_for_about_what_its_letters_need(void) {
    static const struct {
        uint32_t lines;
        const char *first; // It writes the register `a`.
        const char *keys;
        const char *by_hand;
    } cases[] = {
        {100, "qaabcdefghijklmnopqrst<Esc>qu", "<C-v>GI<C-r>a<Esc>",
            "<C-v>GIabcdefghijklmnopqrst<Esc>"},
        {1000, "qaabcdefghijklmnopqrst<Esc>qu", "<C-v>GI<C-r>a<Esc>",
            "<C-v>GIabcdefghijklmnopqrst<Esc>"},
        {1000, "qaabcdefghijklmnopqrst<Esc>qu", "<C-v>G$A<C-r>a<Esc>",
            "<C-v>G$Aabcdefghijklmnopqrst<Esc>"},
        {1000, "qaabcdefghijklmnopqrst<Esc>qu", "<C-v>Gc<C-r>a<Esc>",
            "<C-v>Gcabcdefghijklmnopqrst<Esc>"},
        {10000, "\"ayG", "Go<C-r>a<Esc>", "G9999o12<Esc>"},
    };
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        const uint64_t asked = bytes_reserved(
            cases[index].lines, cases[index].first, cases[index].keys);
        const uint64_t by_hand = bytes_reserved(
            cases[index].lines, cases[index].first, cases[index].by_hand);
        const bool is_near = asked <= ASKED_TIMES * by_hand + ASKED_MORE_BYTES;
        if (!is_near || getenv("BLINKY_ROOM_SAY") != NULL) {
            (void)fprintf(stderr, "%s in %u lines: %llu bytes, and by hand %llu\n",
                cases[index].keys, cases[index].lines, (unsigned long long)asked,
                (unsigned long long)by_hand);
        }
        TEST_CHECK(is_near);
    }
}

/// `:` is the motion of an operator, and it may write too. The room is for both, as the first one
/// cannot be taken back.
static void an_operator_waits_before_its_line(void) {
    const test_part part = test_part_asked();
    static const char *const keys[] = {"gU:1,2t$<CR>", "g~:$m0<CR>", ">:1t$<CR>", "gc:1t$|$<CR>",
        "g?:1s/one/two/|$<CR>", "d:1,2t$<CR>", "y:1t$|$<CR>", "gU:normal! x<lt>Esc>G<CR>"};
    static const uint32_t free_bytes[] = {1100, 1300, 1536, 2048, 3000, 4096, 6000, 9000, 20000};
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        for (uint32_t size = 0; size < sizeof(free_bytes) / sizeof(free_bytes[0]); size += 1) {
            if (size % part.count != part.at) continue;
            const room_case one = {{keys[index]}, free_bytes[size], 0};
            check_room(&one);
        }
    }
}

/// The line may also undo or redo, with more text after it than before. Some of its steps may wait
/// alone, and the operator comes after the last one.
static void an_operator_waits_after_an_undo(void) {
    const test_part part = test_part_asked();
    static const room_case cases[] = {
        {{"gUG", "G", "g~:undo<CR>"}, 0, 1},
        {{"gUG", "u", "G", "g~:redo<CR>"}, 0, 1},
        {{":1,1200d<CR>", "G", "g?:undo<CR>"}, 0, 1},
        {{":1,1200d<CR>", "p", "G", "g?:earlier 2<CR>"}, 0, 1},
        {{"gUG", ":%s/A/bcd/g<CR>", "guG", "u", "G", "g~:earlier 9<CR>"}, 0, 1},
        {{"gUG", ":%s/A/bcd/g<CR>", "guG", "3u", "G", "g~:later 3<CR>"}, 0, 1},
        {{":g/x/d<CR>", ":%d<CR>", ">:earlier 2<CR>"}, 0, 1},
        {{"yy", ":g/x/d<CR>", ":%d<CR>", "gc:earlier 2|$<CR>"}, 0, 1},
        {{"gUG", "G", "d:undo<CR>"}, 0, 0},
        {{"gUG", "G", "y:undo<CR>"}, 0, 0},
    };
    static const uint32_t free_bytes[] = {0, 1100, 4096};
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        for (uint32_t size = 0; size < sizeof(free_bytes) / sizeof(free_bytes[0]); size += 1) {
            if (size % part.count != part.at) continue;
            room_case one = cases[index];
            one.free_bytes = free_bytes[size];
            one.rooms = size == 0 ? one.rooms : 0;
            check_room(&one);
        }
    }
}

/// What an operator may need is only a guess: with few steps of undo it does not refuse the line.
static void a_guess_refuses_nothing(void) {
    vim_world world;
    vim_world_open(&world, lines_make(), 0,
        (vim_world_size){.document_bytes = 1U << 24U, .undo_steps = LINES / 2U});
    TEST_CHECK(vim_world_keys(&world, "gU:1s/one/two/<CR>") == BLK_OK);
    TEST_CHECK(vim_world_state(&world).message_level < BLK_VIM_FAILS);
    vim_world_close(&world);
}

static blk_vim_event next_request(vim_world *world, uint32_t request) {
    blk_vim_event event = {.size = sizeof(event)};
    do {
        TEST_CHECK(blk_vim_event_next(world->vim, &event) == BLK_OK);
    } while (event.kind != BLK_VIM_EVENT_REQUEST);
    TEST_CHECK(event.request == request);
    return event;
}

static blk_vim_event room_asked(vim_world *world) {
    return next_request(world, BLK_VIM_REQUEST_ROOM);
}

static bool message_is(const blk_vim_state *state, const char *text) {
    return state->message.text_bytes == strlen(text) &&
           memcmp(state->message.text, text, strlen(text)) == 0;
}

/// The keys that come while it waits are done after it, and the command itself is not done twice.
static void the_keys_after_it_wait(void) {
    vim_world world;
    const blk_piece lines = lines_make(); // Before its size is asked.
    vim_world_open(&world, lines, 0, lines_room(0));
    TEST_CHECK(vim_world_keys(&world, "\"a>G") == BLK_OK);
    const blk_vim_event event = room_asked(&world);
    TEST_CHECK(event.missing_bytes > 0);
    blk_vim_state state = vim_world_state(&world);
    TEST_CHECK((state.flags & BLK_VIM_STATE_WAITING) != 0);
    TEST_CHECK((state.flags & BLK_VIM_STATE_OPERATOR) != 0);
    TEST_CHECK(state.missing_bytes == event.missing_bytes);
    TEST_CHECK(vim_world_keys(&world, "ggx") == BLK_OK);
    TEST_CHECK(vim_world_state(&world).missing_bytes == event.missing_bytes);
    TEST_CHECK(blk_document_reserve(world.document, event.missing_bytes) == BLK_OK);
    const blk_vim_reply reply = {.size = sizeof(reply)};
    TEST_CHECK(blk_vim_answer(world.vim, event.request_number, &reply, 5000) == BLK_OK);
    state = vim_world_state(&world);
    TEST_CHECK((state.flags & BLK_VIM_STATE_WAITING) == 0);
    TEST_CHECK(state.missing_bytes == 0);
    vim_world large;
    vim_world_open(&large, lines_make(), 0, (vim_world_size){.document_bytes = 1U << 26U});
    TEST_CHECK(vim_world_keys(&large, "\"a>Gggx") == BLK_OK);
    same_worlds(&world, &large);
    vim_world_close(&large);
    vim_world_close(&world);
}

/// The app has no more: a command is refused, and what is typed goes in.
static void without_more_room_it_says_so(void) {
    const blk_vim_reply reply = {.size = sizeof(reply), .is_failed = 1};
    vim_world world;
    const blk_piece text = lines_make();
    vim_world_open(&world, text, 0, lines_room(64));
    static char now[NOW_BYTES];
    TEST_CHECK(vim_world_keys(&world, "\"add:%s/one/three/g<CR>") == BLK_OK);
    // The delete asks too, to be sure of its undo, and it is done without more.
    blk_vim_event asked = room_asked(&world);
    TEST_CHECK(blk_vim_answer(world.vim, asked.request_number, &reply, 5000) == BLK_OK);
    asked = room_asked(&world);
    TEST_CHECK(blk_vim_answer(world.vim, asked.request_number, &reply, 5000) == BLK_LIMIT_REACHED);
    const blk_vim_state state = vim_world_state(&world);
    TEST_CHECK(state.missing_bytes > 0);
    TEST_CHECK((state.flags & (BLK_VIM_STATE_WAITING | BLK_VIM_STATE_ALMOST_FULL)) ==
               BLK_VIM_STATE_ALMOST_FULL);
    TEST_CHECK(state.message_level == BLK_VIM_FAILS);
    TEST_CHECK(message_is(&state, "The document has no room for it"));
    const uint32_t first = (uint32_t)(strchr(lines_text, '\n') - lines_text) + 1U;
    TEST_CHECK(vim_world_text(&world, now, sizeof(now)) == lines_bytes - first);
    TEST_CHECK(memcmp(now, lines_text + first, lines_bytes - first) == 0);
    // What is typed takes the place of the oldest undo.
    TEST_CHECK(vim_world_keys(&world, "i") == BLK_OK);
    uint32_t written = 0;
    for (; written < 30; written += 1) {
        blk_result typed = vim_world_keys(&world, "z");
        if ((vim_world_state(&world).flags & BLK_VIM_STATE_WAITING) != 0) {
            typed = blk_vim_answer(world.vim, room_asked(&world).request_number, &reply, 6000);
        }
        TEST_CHECK(typed == BLK_OK);
    }
    TEST_CHECK(vim_world_text(&world, now, sizeof(now)) == lines_bytes - first + written);
    vim_world_close(&world);
}

/// Memory does not help here, and the message is another one.
/// How many documents, each one with more room than the one before.
#define SIZES 12U

static void refuse_all(vim_world *world) {
    const blk_vim_reply reply = {.size = sizeof(reply), .is_failed = 1};
    while ((vim_world_state(world).flags & BLK_VIM_STATE_WAITING) != 0) {
        (void)blk_vim_answer(world->vim, room_asked(world).request_number, &reply, 5000);
    }
}

/// Memory that only a snapshot has now, if `takes`, as the one that `blk_lsp` keeps of each
/// document. A document that lacks room says BLK_SNAPSHOT_HOLDS_MEMORY then, and not
/// BLK_LIMIT_REACHED (#798). The text is the same without it.
static blk_snapshot *memory_hold(vim_world *world, bool takes) {
    static char held[HELD_BYTES + 1U];
    blk_snapshot *snapshot = NULL;
    (void)memset(held, 'h', HELD_BYTES);
    vim_world_edit(world, 0, 0, held);
    if (takes) TEST_CHECK(blk_snapshot_take(world->document, &snapshot) == BLK_OK);
    TEST_CHECK(blk_document_undo(world->document, NULL) == BLK_OK);
    vim_world_edit(world, 0, 0, "#"); // And no redo has it.
    return snapshot;
}

/// With an app that has no more, a command of several edits is done whole, or not at all: neither
/// its text nor its registers.
static void a_refused_command_leaves_nothing_half_done(void) {
    const test_part part = test_part_asked();
    static const char *const keys[][2] = {{"yy", "Vjjp"}, {"\"ay5j", "viw\"ap"},
        {"\"ay5j", "viw\"aP"}, {"yiw", "<C-v>jjep"}, {"\"ay9j3j", "V9j\"ap"}, {"yiww", "velp"},
        {"<C-v>jjey", "Vjjp"}, {"yy", "<C-v>jjep"}, {"", "ysiw)"}, {"", "ysj}"}, {"", "ds)"},
        {"9w", "cs([Q"}, {"", "gc9j"}, {"", "9J"}, {"", "gU9j"}, {"", "9>>"}, {"", ":1,9m$<CR>"},
        {"", ":1,9t$<CR>"}, {"", ":1,9s/one/three four/g<CR>"}, {"", ":1,9!<BS><CR>"},
        {"\"ay9j", "9\"ap"}, {"", "V9j<C-a>"}, {"", ":1,9sort! n<CR>"}, {"", ":1,9retab! 3<CR>"}};
    static char before[NOW_BYTES];
    static char now[NOW_BYTES];
    const uint32_t count = sizeof(keys) / sizeof(keys[0]);
    uint32_t refused = 0;
    for (uint32_t index = 0; index < 2U * count * SIZES; index += 1) {
        if (index % part.count != part.at) continue;
        const char *const *one = keys[index / SIZES % count];
        const bool is_held = index >= count * SIZES;
        vim_world little;
        vim_world large;
        const blk_piece text = lines_make();
        const uint32_t more = (index % SIZES * 320U) + (is_held ? HELD_ROOM : 0U);
        vim_world_open(&little, text, 0, lines_room(more));
        vim_world_open(&large, text, 0, (vim_world_size){.document_bytes = 1U << 26U});
        blk_snapshot *snapshot = is_held ? memory_hold(&little, true) : NULL;
        if (is_held) (void)memory_hold(&large, false);
        (void)vim_world_keys(&little, one[0]);
        TEST_CHECK(vim_world_keys(&large, one[0]) == BLK_OK);
        same_registers(&little, &large, "\"0123-ab"); // Not the line of `:` that was refused.
        const uint32_t size = vim_world_text(&little, before, sizeof(before));
        (void)vim_world_keys(&little, one[1]);
        refuse_all(&little);
        const uint32_t left = vim_world_text(&little, now, sizeof(now));
        const bool is_same = left == size && memcmp(before, now, size) == 0;
        if (is_same) {
            refused += 1;
        } else {
            (void)vim_world_keys(&large, one[1]);
            const uint32_t whole = vim_world_text(&large, before, sizeof(before));
            const bool is_whole = left == whole && memcmp(before, now, whole) == 0;
            if (!is_whole) (void)fprintf(stderr, "%s with %u\n", one[1], more);
            TEST_CHECK(is_whole);
        }
        same_registers(&little, &large, "\"0123-ab");
        if (snapshot != NULL) blk_snapshot_release(snapshot);
        vim_world_close(&little);
        vim_world_close(&large);
    }
    refused *= part.count;
    TEST_CHECK(refused > 2U * count && refused < 2U * count * (SIZES - 2U));
}

/// The app has no more, and it is asked once for all of the command.
static void a_command_asks_no_more_after_a_refusal(void) {
    static const char *const keys[] = {
        "900oone two<Esc>", ":%normal! A and more<CR>", ":g/one/s/one/one two three/<CR>"};
    const blk_vim_reply reply = {.size = sizeof(reply), .is_failed = 1};
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        vim_world world;
        const blk_piece lines = lines_make(); // Before its size is asked.
        vim_world_open(&world, lines, 0, lines_room(4096));
        (void)vim_world_keys(&world, keys[index]);
        uint32_t asked = 0;
        while ((vim_world_state(&world).flags & BLK_VIM_STATE_WAITING) != 0) {
            const uint32_t number = room_asked(&world).request_number;
            (void)blk_vim_answer(world.vim, number, &reply, 5000);
            asked += 1;
        }
        if (asked != 1) (void)fprintf(stderr, "%s: asked %u times\n", keys[index], asked);
        TEST_CHECK(asked == 1);
        // The next command asks again: the app may have found more.
        (void)vim_world_keys(&world, "<Esc>:1<CR>yG");
        (void)vim_world_keys(&world, "p");
        TEST_CHECK((vim_world_state(&world).flags & BLK_VIM_STATE_WAITING) != 0);
        vim_world_close(&world);
    }
}

/// Letters that a person did not type one by one: they come from a register, from the last insert,
/// from a macro or from a mapping. It is one question for each key of a person, and not for each
/// letter (#800).
static void letters_that_nobody_typed_ask_once(void) {
    static const struct {
        const char *first; // With room.
        const char *keys;
        uint32_t asked; // At most.
    } cases[] = {{"gg40yy", "o<C-r>\"", 2}, {"gg\"a40yy", "o<C-r>a", 2},
        {"gg40yy", "o<C-r><C-r>\"", 2}, {"gg40yy", "o<C-r><C-o>\"", 2}, {"gg40yy", "R<C-r>\"", 1},
        {"gg40yy", "<C-v>jA<C-r>\"", 1}, {"gg3y$", "cc<C-r>\"", 2},
        {"iab cd ef gh ij kl<Esc>u", "o<C-r>.", 2}, {"iab cd ef gh ij kl<Esc>u", "o<C-a>", 2},
        {":let @q='oab cd ef gh ij kl'<CR>", "@q", 1},
        {":let @q='oab cd ef gh ij kl<C-v><Esc>'<CR>", "30@q", 1},
        {":nnoremap Q oab cd ef gh ij kl<CR>", "Q", 1},
        {":inoremap Q ab cd ef gh ij kl<CR>", "oQ", 2}, {"", ":normal oab cd ef gh<CR>", 1}};
    static const uint32_t free_bytes[] = {8, 64, 300, 1000, 2500};
    const blk_vim_reply reply = {.size = sizeof(reply), .is_failed = 1};
    const uint32_t sizes = sizeof(free_bytes) / sizeof(free_bytes[0]);
    uint32_t wrong = 0;
    uint32_t refused = 0;
    for (uint32_t index = 0; index < sizes * (sizeof(cases) / sizeof(cases[0])); index += 1) {
        const uint32_t row = index / sizes;
        vim_world world;
        const blk_piece lines = lines_make(); // Before its size is asked.
        vim_world_open(&world, lines, 0, lines_room(free_bytes[index % sizes]));
        (void)vim_world_keys(&world, cases[row].first);
        refuse_all(&world);
        (void)vim_world_keys(&world, cases[row].keys);
        uint32_t asked = 0;
        while ((vim_world_state(&world).flags & BLK_VIM_STATE_WAITING) != 0) {
            (void)blk_vim_answer(world.vim, room_asked(&world).request_number, &reply, 5000);
            asked += 1;
        }
        if (asked > cases[row].asked) {
            (void)fprintf(stderr, "%s with %u: asked %u times\n", cases[row].keys,
                free_bytes[index % sizes], asked);
            wrong += 1;
        }
        refused += asked;
        // The next key of a person asks again: the app may have found more.
        (void)vim_world_keys(&world, "<Esc>:1<CR>yG");
        (void)vim_world_keys(&world, "p");
        TEST_CHECK((vim_world_state(&world).flags & BLK_VIM_STATE_WAITING) != 0);
        vim_world_close(&world);
    }
    TEST_CHECK(wrong == 0);
    TEST_CHECK(refused > sizeof(cases) / sizeof(cases[0]));
}

typedef struct place_case {
    const char *text;
    const char *keys[PLACE_KEYS]; // Each one in a call. The last one goes to a place, and writes.
    const char *expected;         // As Neovim leaves it.
} place_case;

/// A command that waits is done again from its start, and where the jumps and the changes were is
/// as if it had not waited: a jump to a line that was cut has its column still (#805), and the end
/// of an insert in a block says its change once (#806). Each size of the document asks somewhere
/// else.
static void a_place_is_the_same_after_a_wait(void) {
    static const place_case cases[] = {
        {"abcdefghij\nb\no\nc", {"5|G3k0Dj", ":%s/o/xx/<CR>", "2ki0123456789xyz<Esc>j<C-o><C-o>rZ"},
            "0123Z56789xyz\nb\nxx\nc"},
        {"abcdefghij\nb\no\nc", {"5|G``G``0DG", ":%s/o/xx/<CR>", "ggi0123456789xyz<Esc>j<C-o>rZ"},
            "0123456789xyz\nb\nZx\nc"},
        {"abcd\n\tx\nabcd", {"jA5<Esc>", "k0l<C-v>jjIz<Esc>", "2g;rZ"},
            "azbcd\n zZ      x5\nazbcd"},
        {"abcd\n\tx\nabcd", {"x", "0l<C-v>jjIz<Esc>", "2g;rZ"}, "bZcd\n z       x\nazbcd"},
        {"abcd\n\tx\nabcd", {"jA5<Esc>", "k0l<C-v>jjIz<Esc>", "g;rZ"}, "azbcd\nZz       x5\nazbcd"},
        {"abcd\nwxyz\nabcd", {"jA5<Esc>", "k0l<C-v>jjIz<Esc>", "2g;rZ"}, "azbcd\nwzxyZ5\nazbcd"},
        {"abcd\nwxyz\nabcd", {"jA5<Esc>", "k0l<C-v>jjIz<Esc>", "g;rZ"}, "azbcd\nZzxyz5\nazbcd"},
        {"abcd\nwxyz\nabcd", {"jA5<Esc>", "k0l<C-v>jj$A9<Esc>", "2g;rZ"}, "abcd9\nwxyzZ9\nabcd9"},
        {"abcd\nwxyz\nabcd", {"jA5<Esc>", "k0l<C-v>jjcq<Esc>", "2g;rZ"}, "aqcd\nwqyzZ\naqcd"},
        {"abcd\nwxyz\nabcd", {"A5<Esc>", "0l<C-v>jjIz<Esc>", "2g;rZ"}, "aZbcd5\nwzxyz\nazbcd"},
    };
    uint32_t rooms = 0;
    uint32_t wrong = 0;
    const uint32_t count = sizeof(cases) / sizeof(cases[0]);
    for (uint32_t index = 0; index < count * PLACE_SIZES; index += 1) {
        const place_case *one = &cases[index / PLACE_SIZES];
        // The last size has all the room.
        const uint32_t size = index % PLACE_SIZES;
        const uint32_t bytes = size + 1U == PLACE_SIZES ? 0U : PLACE_BYTES + size;
        vim_world world;
        vim_world_open(&world, vim_piece(one->text), 0, (vim_world_size){.document_bytes = bytes});
        world.gives_room = true;
        for (uint32_t key = 0; key < PLACE_KEYS; key += 1) {
            (void)vim_world_keys(&world, one->keys[key]);
        }
        char now[128] = {0};
        (void)vim_world_text(&world, now, sizeof(now));
        if (strcmp(now, one->expected) != 0) {
            (void)fprintf(stderr, "%s with %u bytes: [%s]\n", one->keys[1], bytes, now);
            wrong += 1;
        }
        rooms += world.rooms_given;
        vim_world_close(&world);
    }
    TEST_CHECK(rooms > count * PLACE_SIZES / 4U);
    TEST_CHECK(wrong == 0);
}

/// It ends when the document is full, whatever its count says.
static void a_count_without_end_ends(void) {
    static const char *const keys[] = {
        "99999999999oa<Esc>", "99999999999ia<Esc>", "yy99999999999p", "x99999999999."};
    const blk_vim_reply reply = {.size = sizeof(reply), .is_failed = 1};
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        vim_world world;
        const blk_piece lines = lines_make(); // Before its size is asked.
        vim_world_open(&world, lines, 0, lines_room(4096));
        (void)vim_world_keys(&world, keys[index]);
        while ((vim_world_state(&world).flags & BLK_VIM_STATE_WAITING) != 0) {
            const uint32_t number = room_asked(&world).request_number;
            (void)blk_vim_answer(world.vim, number, &reply, 5000);
        }
        TEST_CHECK(vim_world_state(&world).mode == BLK_VIM_NORMAL);
        static char now[NOW_BYTES];
        TEST_CHECK(vim_world_text(&world, now, sizeof(now)) <= lines_bytes + 4096U);
        vim_world_close(&world);
    }
}

static void too_many_edits_for_one_step_are_told_apart(void) {
    vim_world world;
    static char many[2001];
    (void)memset(many, 'a', sizeof(many) - 1U);
    vim_world_open(&world, vim_piece(many), 0, (vim_world_size){.undo_steps = 1000});
    TEST_CHECK(vim_world_keys(&world, ":s/a/b/g<CR>") == BLK_LIMIT_REACHED);
    blk_vim_state state = vim_world_state(&world);
    TEST_CHECK(state.missing_bytes == 0);
    TEST_CHECK(message_is(&state, "Too many changes for one step of undo"));
    // The room of a key is of the engine, and the document has nothing to do with it.
    TEST_CHECK(vim_world_keys(&world, "yy999p") == BLK_LIMIT_REACHED);
    state = vim_world_state(&world);
    TEST_CHECK(state.missing_bytes == 0);
    TEST_CHECK(message_is(&state, "Too large for one command"));
    vim_world_check(&world, many, 0);
    vim_world_close(&world);
}

/// The keys before one that is refused are done, and the ones after it are forgotten, as the header
/// says: an app that gave them again would do some of them twice.
static void the_keys_around_a_refused_one(void) {
    static const struct {
        const char *keys;
        const char *text;
        uint64_t cursor;
        uint32_t mode;
    } cases[] = {
        {"jx", "one\ntwo\nthree", 4, BLK_VIM_NORMAL},
        {"jdd", "one\ntwo\nthree", 4, BLK_VIM_NORMAL},
        {"jxG", "one\ntwo\nthree", 4, BLK_VIM_NORMAL},
        {"jifoox", "one\nfotwo\nthree", 6, BLK_VIM_INSERT},
    };
    for (uint32_t index = 0; index < 2U * sizeof(cases) / sizeof(cases[0]); index += 1) {
        const uint32_t at = index / 2U;
        vim_world world;
        vim_world_open(&world, vim_piece("one\ntwo\nthree"), 0,
            (vim_world_size){.document_bytes = 15, .undo_steps = 2});
        const blk_piece keys = vim_piece(cases[at].keys);
        const blk_result done = index % 2U == 0
                                    ? blk_vim_keys(world.vim, world.window, keys, 0, 1000)
                                    : blk_vim_text(world.vim, world.window, keys, 1000);
        TEST_CHECK(vim_world_give_room(&world, done) == BLK_LIMIT_REACHED);
        vim_world_check(&world, cases[at].text, cases[at].cursor);
        TEST_CHECK(vim_world_state(&world).mode == cases[at].mode);
        vim_world_close(&world);
    }
}

/// A step of many commands, as the one of `:g`, stops before it loses its start: undo gives the
/// first text back, and never one that nobody wrote.
static void a_long_step_stops_and_is_undone_whole(void) {
    static const char *const commands[] = {":g/./s/./&\\r/<CR>", ":g/^x/t.<CR>",
        ":g/^x/normal! Ab<CR>", ":%normal! xx$x<CR>", ":g/^x/m0<CR>"};
    static char many[8001];
    for (uint32_t at = 0; at + 1U < sizeof(many); at += 1) many[at] = "x y\n"[at % 4U];
    for (uint32_t index = 0; index < sizeof(commands) / sizeof(commands[0]); index += 1) {
        vim_world world;
        const vim_world_size size = {.undo_steps = 1000};
        vim_world_open(&world, vim_piece(many), 0, size);
        (void)vim_world_keys(&world, commands[index]);
        const blk_vim_state state = vim_world_state(&world);
        TEST_CHECK(state.missing_bytes == 0);
        TEST_CHECK(message_is(&state, "Too many changes for one step of undo"));
        // Nobody types in the insert of a `:normal` that stopped.
        TEST_CHECK(state.mode == BLK_VIM_NORMAL);
        TEST_CHECK(vim_world_keys(&world, "u") == BLK_OK);
        vim_world_check(&world, many, vim_world_state(&world).cursor);
        vim_world_close(&world);
    }
}

/// A command that deletes and then writes has two edits, and the step may be full between them.
static void a_long_step_has_room_for_both_edits_or_for_none(void) {
    static const char *const commands[] = {":%normal! Vp<CR>", ":%normal! wviwp<CR>",
        ":g/one/normal! wviwp<CR>", ":%normal! v$p<CR>", ":%normal! viw\"0p<CR>"};
    static char many[301];
    for (uint32_t at = 0; at + 1U < sizeof(many); at += 1) many[at] = "one two(x)\n"[at % 11U];
    for (uint32_t index = 0; index < 5U * 8U; index += 1) {
        vim_world world;
        vim_world_open(
            &world, vim_piece(many), 0, (vim_world_size){.undo_steps = 19U + (index % 8U)});
        TEST_CHECK(vim_world_keys(&world, "yiw") == BLK_OK);
        (void)vim_world_keys(&world, commands[index / 8U]);
        const blk_vim_state state = vim_world_state(&world);
        TEST_CHECK(message_is(&state, "Too many changes for one step of undo"));
        while (blk_document_undo(world.document, NULL) == BLK_OK) {
        }
        vim_world_check(&world, many, vim_world_state(&world).cursor);
        vim_world_close(&world);
    }
}

/// It asks for the room of the long step too, so an app that answers has all of it done.
static void a_long_step_asks_for_the_room_of_all_its_edits(void) {
    static char many[MANY_LINES * 8U]; // Without a line break at the end.
    static char now[sizeof(many)];
    for (uint32_t at = 0; at + 1U < sizeof(many); at += 1) many[at] = "one two\n"[at % 8U];
    many[0] = 'x';
    vim_world world;
    vim_world_open(&world, vim_piece(many), 0,
        (vim_world_size){.undo_steps = 100000, .document_bytes = 4200000});
    world.gives_room = true;
    TEST_CHECK(vim_world_keys(&world, "yiw") == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, ":%normal! viw\"0p<CR>") == BLK_OK);
    TEST_CHECK(vim_world_text(&world, now, sizeof(now)) == sizeof(many) - 1U);
    uint32_t changed = 0;
    for (uint32_t at = 0; at < sizeof(many); at += 8U) {
        changed += memcmp(now + at, "xne two", 7) == 0 ? 1U : 0U;
    }
    TEST_CHECK(changed == MANY_LINES);
    vim_world_close(&world);
}

/// Who types is never stopped by an insert that has too many changes: what goes is its undo.
static void typing_goes_on_when_its_step_is_full(void) {
    vim_world world;
    static char many[4001];
    static char now[sizeof(many)];
    (void)memset(many, 'a', sizeof(many) - 1U);
    vim_world_open(&world, vim_piece(many), 0, (vim_world_size){.undo_steps = 1000});
    TEST_CHECK(vim_world_keys(&world, "i") == BLK_OK);
    for (uint32_t key = 0; key < 1500; key += 1) {
        TEST_CHECK(vim_world_keys(&world, "x<Del>") == BLK_OK);
        many[key] = 'x';
    }
    TEST_CHECK(vim_world_text(&world, now, sizeof(now)) == sizeof(many) - 1U);
    TEST_CHECK(memcmp(now, many, sizeof(many) - 1U) == 0);
    vim_world_close(&world);
}

/// A text that comes whole waits too, in Insert mode and in Replace mode.
static void a_text_waits_too(void) {
    static const char *const modes[] = {"i", "R"};
    static char large[30001];
    (void)memset(large, 'w', sizeof(large) - 1U);
    for (uint32_t index = 0; index < 2; index += 1) {
        vim_world little;
        vim_world plenty;
        const blk_piece text = lines_make();
        vim_world_open(&little, text, 0, lines_room(100));
        vim_world_open(&plenty, text, 0, (vim_world_size){.document_bytes = 1U << 26U});
        little.gives_room = true;
        const blk_piece written = {
            .text = (const uint8_t *)large, .text_bytes = index == 0 ? sizeof(large) - 1U : 3000U};
        TEST_CHECK(vim_world_keys(&little, modes[index]) == BLK_OK);
        TEST_CHECK(vim_world_keys(&plenty, modes[index]) == BLK_OK);
        TEST_CHECK(vim_world_give_room(
                       &little, blk_vim_text(little.vim, little.window, written, 5000)) == BLK_OK);
        TEST_CHECK(blk_vim_text(plenty.vim, plenty.window, written, 5000) == BLK_OK);
        TEST_CHECK(little.rooms_given > 0);
        same_worlds(&little, &plenty);
        TEST_CHECK(vim_world_keys(&little, "<BS><Esc>u") == BLK_OK);
        TEST_CHECK(vim_world_keys(&plenty, "<BS><Esc>u") == BLK_OK);
        same_worlds(&little, &plenty);
        vim_world_close(&little);
        vim_world_close(&plenty);
    }
}

/// The text of the clipboard comes first, and then the room for it.
static void a_text_of_the_clipboard_waits_twice(void) {
    static char large[30001];
    (void)memset(large, 'c', sizeof(large) - 1U);
    vim_world world;
    const blk_piece lines = lines_make(); // Before its size is asked.
    vim_world_open(&world, lines, 0, lines_room(100));
    TEST_CHECK(vim_world_keys(&world, "2\"+p") == BLK_OK);
    const blk_vim_event event = next_request(&world, BLK_VIM_REQUEST_CLIPBOARD_READ);
    const blk_vim_reply reply = {.size = sizeof(reply), .text = vim_piece(large)};
    world.gives_room = true;
    TEST_CHECK(vim_world_give_room(&world,
                   blk_vim_answer(world.vim, event.request_number, &reply, 5000)) == BLK_OK);
    TEST_CHECK(world.rooms_given == 1);
    static char now[NOW_BYTES];
    TEST_CHECK(vim_world_text(&world, now, sizeof(now)) == lines_bytes + 60000U);
    TEST_CHECK(now[0] == 'x' && now[1] == 'c' && now[60000] == 'c' && now[60001] == ' ');
    TEST_CHECK(vim_world_keys(&world, "u") == BLK_OK);
    TEST_CHECK(vim_world_text(&world, now, sizeof(now)) == lines_bytes);
    vim_world_close(&world);
}

/// An app that never answers has its Escape.
static void an_escape_forgets_the_request(void) {
    vim_world world;
    const blk_piece lines = lines_make(); // Before its size is asked.
    vim_world_open(&world, lines, 0, lines_room(0));
    TEST_CHECK(vim_world_keys(&world, ":g/x/s/one/12345678/<CR>") == BLK_OK);
    const blk_vim_event event = room_asked(&world);
    TEST_CHECK(blk_vim_escape(world.vim, world.window, 5000) == BLK_OK);
    TEST_CHECK((vim_world_state(&world).flags & BLK_VIM_STATE_WAITING) == 0);
    const blk_vim_reply reply = {.size = sizeof(reply)};
    TEST_CHECK(blk_vim_answer(world.vim, event.request_number, &reply, 6000) == BLK_OK);
    TEST_CHECK(vim_world_keys(&world, "gg") == BLK_OK);
    TEST_CHECK(vim_world_state(&world).cursor == 0);
    vim_world_close(&world);
}

/// The count of an insert waits for room in the middle, and somebody clicks or selects something
/// meanwhile. What was typed is not written again there.
static void a_click_ends_the_count_that_waits(void) {
    static const blk_selection clicks[] = {{.anchor = 2, .cursor = 2}, {.anchor = 0, .cursor = 2}};
    const blk_vim_reply no = {.size = sizeof(no), .is_failed = 1};
    const blk_vim_reply yes = {.size = sizeof(yes)};
    for (uint32_t index = 0; index < 2; index += 1) {
        vim_world world;
        const blk_piece lines = lines_make(); // Before its size is asked.
        vim_world_open(&world, lines, 0, lines_room(64));
        TEST_CHECK(vim_world_keys(&world, "4ix<Esc>") == BLK_OK);
        const uint32_t typed = room_asked(&world).request_number;
        TEST_CHECK(blk_vim_answer(world.vim, typed, &no, 5000) == BLK_OK);
        static char now[NOW_BYTES];
        TEST_CHECK(vim_world_text(&world, now, sizeof(now)) == lines_bytes + 1U);
        const blk_vim_event event = room_asked(&world); // To write it again.
        TEST_CHECK(blk_editor_select(world.editor, &clicks[index], 1, NULL) == BLK_OK);
        TEST_CHECK(blk_vim_window_follow(world.vim, world.window, 0) == BLK_OK);
        TEST_CHECK(blk_document_reserve(world.document, event.missing_bytes) == BLK_OK);
        TEST_CHECK(blk_vim_answer(world.vim, event.request_number, &yes, 6000) == BLK_OK);
        const blk_vim_state state = vim_world_state(&world);
        TEST_CHECK((state.flags & BLK_VIM_STATE_WAITING) == 0);
        TEST_CHECK(state.mode == (index == 0 ? BLK_VIM_NORMAL : BLK_VIM_VISUAL));
        TEST_CHECK(vim_world_text(&world, now, sizeof(now)) == lines_bytes + 1U);
        TEST_CHECK(vim_world_keys(&world, "<Esc>u") == BLK_OK);
        TEST_CHECK(vim_world_text(&world, now, sizeof(now)) == lines_bytes);
        vim_world_close(&world);
    }
}

// What `blk_document_author_set` takes, from an app that refuses.
typedef struct refuser {
    blk_result answer;
    uint32_t left; // How many times it says before that there is room.
    uint32_t refused;
    uint32_t count;
} refuser;

static blk_result refuser_answer(refuser *self) {
    self->refused += self->left == 0 && self->answer != BLK_OK ? 1U : 0U;
    if (self->left == 0) return self->answer;
    self->left -= 1;
    return BLK_OK;
}

static blk_result refuser_fits(void *context, const blk_edit *edits, uint32_t count,
    uint32_t more_edits, uint64_t more_written, uint64_t more_deleted) {
    TEST_CHECK(edits != NULL || count == 0);
    TEST_CHECK(more_written + more_deleted < UINT64_MAX && more_edits < UINT32_MAX);
    return refuser_answer(context);
}

static uint32_t refuser_change(
    void *context, uint64_t start, uint64_t end, uint64_t written_bytes, uint32_t starts) {
    refuser *self = context;
    TEST_CHECK(starts <= 1);
    const uint32_t before = self->count;
    self->count += (uint32_t)(end - start + written_bytes);
    return before;
}

static blk_result refuser_undo(
    void *context, uint32_t first, uint32_t end, uint32_t flags, uint64_t *missing_bytes) {
    refuser *self = context;
    TEST_CHECK(first < end && flags <= 7U);
    *missing_bytes = 0;
    self->left = 0; // It never does it, and says so from the first call.
    return refuser_answer(self);
}

static void any_answer_of_an_author_is_a_refusal(void) {
    static const char *const keys[] = {"x", "ix<Esc>", "ox<Esc>", "cwabc<Esc>", "dd", "J", "gUU",
        ">>", "p", "u", "<C-r>", ":s/o/0/<CR>", "qqxq@q", "ggVGd"};
    static const blk_result answers[] = {BLK_LIMIT_REACHED, BLK_INVALID, BLK_SNAPSHOT_HOLDS_MEMORY,
        BLK_NOTHING_TO_DO, BLK_BUSY, -100, 1};
    for (uint32_t index = 0; index < sizeof(answers) / sizeof(answers[0]); index += 1) {
        for (uint32_t key = 0; key < sizeof(keys) / sizeof(keys[0]); key += 1) {
            vim_world world;
            vim_world_open(
                &world, vim_piece("one two\nthree\n"), 0, (vim_world_size){.columns = 0});
            refuser self = {.answer = BLK_OK};
            const blk_author author = {.size = sizeof(author),
                .context = &self,
                .fits = refuser_fits,
                .change = refuser_change,
                .undo = refuser_undo};
            TEST_CHECK(blk_document_author_set(world.document, &author) == BLK_OK);
            TEST_CHECK(vim_world_keys(&world, "Aab<Esc>") == BLK_OK);
            self.answer = answers[index];
            (void)vim_world_keys(&world, keys[key]);
            static char now[NOW_BYTES];
            (void)vim_world_text(&world, now, sizeof(now));
            TEST_CHECK(strcmp(now, "one twoab\nthree\n") == 0);
            // What is in the middle of writing is no limit, and its message says so.
            const blk_vim_state state = vim_world_state(&world);
            const bool is_busy = message_is(&state, "Something else is writing in the text");
            TEST_CHECK(is_busy == (self.refused > 0 && answers[index] == BLK_BUSY));
            TEST_CHECK(blk_document_author_set(world.document, NULL) == BLK_OK);
            vim_world_close(&world);
        }
    }
}

/// Where the marks of a world are, and where they are after its lines are longer: one after the end
/// of its line has a column too.
static void marks_read(vim_world *world, uint64_t places[2U * MARKS_COUNT]) {
    for (uint32_t index = 0; index < 2U * MARKS_COUNT; index += 1) {
        if (index == MARKS_COUNT) {
            TEST_CHECK(vim_world_command(world, "%s/$/12345678/") == BLK_OK);
        }
        char keys[] = "gg0`A";
        keys[4] = MARKS[index % MARKS_COUNT];
        TEST_CHECK(vim_world_keys(world, keys) == BLK_OK);
        places[index] = vim_world_state(world).cursor;
    }
}

/// A text, and where its marks are.
typedef struct marked_text {
    char text[NOW_BYTES];
    uint64_t places[2U * MARKS_COUNT];
} marked_text;

static void marked_open(vim_world *world, const char *text, uint64_t cursor) {
    vim_writers_open(world, vim_piece(text), cursor);
    TEST_CHECK(vim_world_keys(world, "mA$mB0mCwmbG$mDgg0mE`A") == BLK_OK);
}

/// One command with a document that refuses its edit after it said some times that there is room.
/// Gives how many marks are not where they were, if the text is as before.
static uint32_t refuse_one(
    vim_world *world, uint32_t index, refuser *self, const marked_text *before) {
    static const blk_result answers[] = {BLK_BUSY, BLK_LIMIT_REACHED};
    static char now[NOW_BYTES];
    uint64_t places[2U * MARKS_COUNT];
    const uint32_t left = self->left;
    uint32_t wrong = 0;
    self->answer = answers[index % 2U];
    const blk_author author = {.size = sizeof(author),
        .context = self,
        .fits = refuser_fits,
        .change = refuser_change,
        .undo = refuser_undo};
    TEST_CHECK(blk_document_author_set(world->document, &author) == BLK_OK);
    (void)vim_world_keys(world, vim_writers[index]);
    (void)vim_world_keys(world, "<Esc><Esc>"); // The count of an insert is refused too.
    TEST_CHECK(blk_document_author_set(world->document, NULL) == BLK_OK);
    (void)vim_world_text(world, now, sizeof(now));
    if (self->refused == 0 || strcmp(now, before->text) != 0) return 0;
    marks_read(world, places);
    for (uint32_t mark = 0; mark < 2U * MARKS_COUNT; mark += 1) {
        if (places[mark] == before->places[mark]) continue;
        wrong += 1;
        (void)fprintf(stderr, "%s, refused after %u: `%c is at %u, and not at %u\n",
            vim_writers[index], left, MARKS[mark % MARKS_COUNT], (uint32_t)places[mark],
            (uint32_t)before->places[mark]);
    }
    return wrong;
}

/// The document says that there is room, and refuses the edit a moment later: its author has no
/// more by then, or another editor is in the middle of something. Whatever the command was, if the
/// text is as before, the marks are where they were.
static void refuse_each(const char *text, uint64_t cursor) {
    const test_part part = test_part_asked();
    static marked_text before;
    vim_world world;
    marked_open(&world, text, cursor);
    (void)vim_world_text(&world, before.text, sizeof(before.text));
    marks_read(&world, before.places);
    vim_world_close(&world);
    uint32_t wrong = 0;
    uint32_t refused = 0;
    for (uint32_t index = part.at; index < VIM_WRITERS; index += part.count) {
        for (uint32_t left = 0; left < QUESTIONS_MAX; left += 1) {
            refuser self = {.left = left};
            marked_open(&world, text, cursor);
            wrong += refuse_one(&world, index, &self, &before);
            vim_world_close(&world);
            if (self.refused == 0) break; // It asks no more questions.
            refused += 1;
        }
    }
    TEST_CHECK(wrong == 0);
    TEST_CHECK(refused * part.count > VIM_WRITERS);
}

static void a_refusal_leaves_the_marks_of_a_line(void) {
    refuse_each("one two (oo) end", 10);
}

static void a_refusal_leaves_the_marks_of_a_text(void) {
    refuse_each("one two\nf(oo) bar\none\nend", 10);
}

/// Whether both have the same text.
static bool area_is(vim_world *world, vim_world *other) {
    static char text[NOW_BYTES];
    static char text_other[NOW_BYTES];
    const uint32_t size = vim_world_text(world, text, sizeof(text));
    return size == vim_world_text(other, text_other, sizeof(text_other)) &&
           memcmp(text, text_other, size) == 0;
}

static const char *area_put(test_random *random, bool is_under) {
    static const char *const puts[] = {"p", "p", "P", "3p", "gp", "2gP", "]p", "[p", "2]p", "9]p"};
    static const char *const under[] = {"]p", "3]p", "9]p", "9]p"};
    const uint32_t choice = test_random_next(random);
    return is_under ? under[choice % 4U] : puts[choice % (sizeof(puts) / sizeof(puts[0]))];
}

/// Lines with tabs and of any size, and the last one is long: what goes past it is written with it.
static uint32_t area_text(test_random *random, char *text, uint32_t size) {
    // The deep ones are for `]p`, which writes the indentation again in each line.
    static const char *const lines[] = {"one two three", "", "a", "\tb\tc\td", "    \tfour five",
        "  one\ttwo", "\t\t\t\tdeep", "ab \t cd", "\t\t\t\t\t\t\t\t\t\tx",
        "\t\t\t\t\t\t\t\t\t\t\t\t\t\t\t\t\t\t\t\tdeeper"};
    const uint32_t count = 2U + (test_random_next(random) % AREA_LINES);
    const uint32_t words = test_random_next(random) % 3U == 0 ? 0U : AREA_WORDS;
    uint32_t used = 0;
    for (uint32_t line = 0; line < count; line += 1) {
        used += (uint32_t)snprintf(text + used, size - used, "%s\n",
            lines[test_random_next(random) % (sizeof(lines) / sizeof(lines[0]))]);
    }
    for (uint32_t word = 0; word < words; word += 1) {
        used += (uint32_t)snprintf(text + used, size - used, "long ");
    }
    // The widest line of the block that is copied.
    for (uint32_t word = 0; word < words / 4U; word += 1) {
        used += (uint32_t)snprintf(text + used, size - used, "%swide", word == 0 ? "\n" : " ");
    }
    TEST_CHECK(used < size);
    return used;
}

/// Copies something, and puts it over something else. One of four times they are lines, over a
/// block with the cursor in its first row: they go in under it, with its indentation (#801).
static bool area_keys(test_random *random, char *keys, uint32_t size) {
    static const char *const starts[] = {
        "gg", "gg", "ggl", "G", "ggjj", "Gk", "2G", ":set et sw=4<CR>gg"};
    static const char *const copies[] = {"<C-v>jly", "<C-v>G$y", "<C-v>Gk$y", "yj", "yyyG", "yw",
        "vjy", "vGy", "y$", "<C-v>3jy", "vjjly", "l<C-v>jjy"};
    static const char *const goes[] = {
        "", "gg", "ggj", "G", "G$", "Gk", "ggl", "gg3l", "G20l", "ggjl", "gg$"};
    static const char *const areas[] = {"v", "v", "vl", "v$", "vj", "vG$", "V", "Vj", "VG", "<C-v>",
        "<C-v>j", "<C-v>jl", "<C-v>G", "<C-v>G$", "<C-v>Gl", "Vk", "vk", "vb"};
    static const char *const lines[] = {"yj", "yyyG", "9yy", "yG"};
    static const char *const upwards[] = {"<C-v>k", "<C-v>jo", "<C-v>Go", "<C-v>gg", "<C-v>3kl"};
    const bool is_under = test_random_next(random) % 4U == 0;
    keys[0] = 0;
    test_text_add(keys, size, starts[test_random_next(random) % 8U]);
    test_text_add(keys, size,
        is_under ? lines[test_random_next(random) % 4U] : copies[test_random_next(random) % 12U]);
    test_text_add(keys, size, goes[test_random_next(random) % 11U]);
    test_text_add(keys, size,
        is_under ? upwards[test_random_next(random) % 5U] : areas[test_random_next(random) % 18U]);
    TEST_CHECK(strlen(keys) + 4U < size);
    return is_under;
}

/// The area goes away first, and then nothing may be missing: the text is the one that a document
/// with plenty of room has. If the app gives no room, all is done or nothing is (#790), also while
/// a snapshot has some of the memory.
static void a_put_over_an_area_waits_before_it(void) {
    static char text[AREA_BYTES];
    static char before[NOW_BYTES];
    static char now[NOW_BYTES];
    const test_part part = test_part_asked();
    test_random random = {.state = 790};
    uint32_t rooms = 0;
    uint32_t refused = 0;
    uint32_t wrong = 0;
    for (uint32_t round = 0; round < AREA_ROUNDS; round += 1) {
        char keys[64];
        const uint32_t bytes = area_text(&random, text, sizeof(text));
        const bool is_under = area_keys(&random, keys, sizeof(keys));
        const char *put = area_put(&random, is_under);
        const uint32_t choice = test_random_next(&random);
        const bool is_near = test_random_next(&random) % 2U == 0;
        if (round % part.count != part.at) continue;
        const blk_piece piece = {.text = (const uint8_t *)text, .text_bytes = bytes};
        const bool is_held = round % 3U == 2U;
        vim_world plenty;
        vim_world little;
        vim_world none;
        vim_world_open(&plenty, piece, 0, (vim_world_size){.document_bytes = AREA_PLENTY});
        if (is_held) (void)memory_hold(&plenty, false);
        (void)vim_world_keys(&plenty, keys);
        (void)vim_world_keys(&plenty, put);
        // Little room, or from half of what the put writes to somewhat more than it.
        const uint32_t after = vim_world_text(&plenty, now, sizeof(now));
        const uint32_t grows = after > bytes ? after - bytes : 0U;
        const uint32_t more = is_near ? (grows / 2U) + (choice % (grows + AREA_LITTLE))
                                      : choice % AREA_LITTLE;
        const vim_world_size size = {
            .document_bytes = bytes + 1U + more + (is_held ? HELD_ROOM : 0U)};
        vim_world_open(&little, piece, 0, size);
        vim_world_open(&none, piece, 0, size);
        little.gives_room = true;
        blk_snapshot *const snapshots[] = {
            is_held ? memory_hold(&little, true) : NULL, is_held ? memory_hold(&none, true) : NULL};
        (void)vim_world_keys(&little, keys);
        (void)vim_world_keys(&little, put);
        (void)vim_world_keys(&none, keys);
        const uint32_t size_before = vim_world_text(&none, before, sizeof(before));
        (void)vim_world_keys(&none, put);
        refuse_all(&none);
        TEST_CHECK((vim_world_state(&plenty).flags & BLK_VIM_STATE_WAITING) == 0);
        const bool is_same = area_is(&little, &plenty) &&
                             vim_world_state(&little).cursor == vim_world_state(&plenty).cursor;
        const uint32_t size_now = vim_world_text(&none, now, sizeof(now));
        const bool is_as_before = size_now == size_before && memcmp(now, before, size_now) == 0;
        if (!is_same || (!is_as_before && !area_is(&none, &plenty))) {
            wrong += 1;
            (void)fprintf(stderr, "round %u: %s%s with %u more of %u: %s\n", round, keys, put, more,
                bytes, is_same ? "half done after a refusal" : "not the same");
        }
        rooms += little.rooms_given;
        refused += is_as_before ? 1U : 0U;
        if (snapshots[0] != NULL) blk_snapshot_release(snapshots[0]);
        if (snapshots[1] != NULL) blk_snapshot_release(snapshots[1]);
        vim_world_close(&plenty);
        vim_world_close(&little);
        vim_world_close(&none);
    }
    TEST_CHECK(wrong == 0);
    TEST_CHECK(rooms > AREA_ROUNDS / 8U / part.count);
    TEST_CHECK(refused > AREA_ROUNDS / 8U / part.count);
}

// The first ones are slow, and do only the part that BLINKY_TEST_PART asks for. The other ones are
// in its first part.
#define DIVIDED_CASES 8U

int main(void) {
    static const test_case cases[] = {TEST_CASE(a_command_goes_on_after_the_room),
        TEST_CASE(a_put_over_an_area_waits_before_it), TEST_CASE(an_operator_waits_before_its_line),
        TEST_CASE(an_operator_waits_after_an_undo),
        TEST_CASE(a_refused_command_leaves_nothing_half_done),
        TEST_CASE(a_refusal_leaves_the_marks_of_a_line),
        TEST_CASE(a_refusal_leaves_the_marks_of_a_text),
        TEST_CASE(a_register_that_is_typed_waits_before_its_first_letter),
        TEST_CASE(a_command_that_waits_says_things_once),
        TEST_CASE(a_register_asks_for_about_what_its_letters_need),
        TEST_CASE(a_guess_refuses_nothing), TEST_CASE(the_keys_after_it_wait),
        TEST_CASE(without_more_room_it_says_so), TEST_CASE(a_command_asks_no_more_after_a_refusal),
        TEST_CASE(letters_that_nobody_typed_ask_once), TEST_CASE(a_place_is_the_same_after_a_wait),
        TEST_CASE(a_count_without_end_ends), TEST_CASE(too_many_edits_for_one_step_are_told_apart),
        TEST_CASE(the_keys_around_a_refused_one), TEST_CASE(typing_goes_on_when_its_step_is_full),
        TEST_CASE(a_long_step_stops_and_is_undone_whole),
        TEST_CASE(a_long_step_has_room_for_both_edits_or_for_none),
        TEST_CASE(a_long_step_asks_for_the_room_of_all_its_edits), TEST_CASE(a_text_waits_too),
        TEST_CASE(a_text_of_the_clipboard_waits_twice), TEST_CASE(an_escape_forgets_the_request),
        TEST_CASE(a_click_ends_the_count_that_waits),
        TEST_CASE(any_answer_of_an_author_is_a_refusal)};
    const bool is_first = test_part_asked().at == 0;
    return test_run(cases, is_first ? sizeof(cases) / sizeof(cases[0]) : DIVIDED_CASES);
}

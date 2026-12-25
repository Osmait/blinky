// The functions of `blinky_vim.h` that say how things are, or change what the engine has.
#define BLK_UNSTABLE
#include "base/assert.h"
#include "base/memory.h"
#include "base/utf8.h"

#include "blinky.h"
#include "blinky_vim.h"
#include "vim/app_structs.h"
#include "vim/calls.h"
#include "vim/ex.h"
#include "vim/follow.h"
#include "vim/kept.h"
#include "vim/notation.h"
#include "vim/options.h"
#include "vim/registers.h"
#include "vim/scratch.h"
#include "vim/search.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bool answers_text(blk_piece piece, uint32_t bytes_max, bk_vim_text *text) {
    if (piece.text == NULL && piece.text_bytes > 0) return false;
    if (piece.text_bytes > bytes_max) return false;
    BK_ASSERT(text != NULL);
    BK_ASSERT(bytes_max < UINT32_MAX);
    *text = (bk_vim_text){.bytes = piece.text, .size = (uint32_t)piece.text_bytes};
    return piece.text_bytes == 0 || bk_utf8_is_valid(piece.text, piece.text_bytes);
}

static blk_piece answers_piece(bk_vim_text text) {
    BK_ASSERT(text.bytes != NULL || text.size == 0);
    const blk_piece piece = {.text = text.bytes, .text_bytes = text.size};
    BK_ASSERT(piece.text_bytes == text.size);
    return piece;
}

static uint32_t answers_shape(const bk_vim_window *window) {
    BK_ASSERT(window->mode <= BK_VIM_COMMAND_LINE);
    BK_ASSERT(window->pending.op <= BK_VIM_OP_ACTION);
    if (window->mode == BK_VIM_INSERT) return BLK_VIM_CURSOR_BAR;
    if (window->mode == BK_VIM_REPLACE) return BLK_VIM_CURSOR_UNDER;
    if (window->mode == BK_VIM_COMMAND_LINE) return BLK_VIM_CURSOR_HIDDEN;
    return window->pending.op != BK_VIM_OP_NONE ? BLK_VIM_CURSOR_HALF : BLK_VIM_CURSOR_BLOCK;
}

/// What the last line asks while a letter is awaited.
static bk_vim_text answers_question(const bk_vim_window *window) {
    const bk_vim_pending *pending = &window->pending;
    const struct blk_vim *vim = window->vim;
    BK_ASSERT(vim != NULL);
    if (window->mode == BK_VIM_COMMAND_LINE && window->line.is_confirm) {
        return bk_vim_kept_text(&window->line.text);
    }
    if (pending->await == BK_VIM_AWAIT_SURROUND_NEW) return BK_VIM_TEXT("surround with: ");
    if (pending->await != BK_VIM_AWAIT_LETTER || pending->letter_for != 0) {
        return (bk_vim_text){0};
    }
    BK_ASSERT(pending->letter_action < vim->actions_count);
    const bk_vim_action *action = &vim->actions[pending->letter_action];
    return (bk_vim_text){.bytes = action->question, .size = action->question_bytes};
}

blk_result blk_vim_state_get(blk_vim *vim, uint32_t window_number, blk_vim_state *state) {
    const bk_vim_window *window = bk_vim_call_window(vim, window_number);
    if (window == NULL) return BLK_INVALID;
    if (state == NULL || !bk_app_vim_state_fits(state)) return BLK_INVALID;
    const bool is_line = window->mode == BK_VIM_COMMAND_LINE;
    const bool has_line = is_line && !window->line.is_confirm;
    blk_vim_state own = {.mode = (uint32_t)window->mode,
        .cursor_shape = answers_shape(window),
        .flags = bk_vim_state_flags(window),
        .cursor = window->cursor,
        .anchor = bk_vim_is_visual(window->mode) ? window->anchor : window->cursor,
        .recording = vim->recording,
        .find_letter = window->is_finding ? window->find_letter : 0U,
        .line_kind = has_line ? window->line.kind : 0U,
        .line_cursor = has_line ? window->line.cursor : 0U,
        .question = answers_piece(answers_question(window)),
        .keys = answers_piece(bk_vim_kept_text(&window->shown)),
        .message = answers_piece(bk_vim_kept_text(&window->message)),
        .message_level = window->message_level,
        .missing_bytes = window->missing_bytes};
    if (has_line) own.line = answers_piece(bk_vim_kept_text(&window->line.text));
    BK_ASSERT(own.mode <= BLK_VIM_COMMAND_LINE);
    bk_app_vim_state_write(state, &own);
    return BLK_OK;
}

blk_result blk_vim_event_next(blk_vim *vim, blk_vim_event *event) {
    BK_ASSERT(vim != NULL);
    if (event == NULL || !bk_app_vim_event_fits(event)) return BLK_INVALID;
    bk_vim_events *events = &vim->events;
    if (events->count == 0) return BLK_NOTHING_TO_DO;
    const bk_vim_event *next = &events->all[0];
    blk_vim_event own = {.kind = next->kind,
        .window_number = next->window,
        .request = next->request,
        .request_number = next->number,
        .flags = next->flags,
        .count = next->count,
        .reg = next->reg,
        .letter = next->letter,
        .level = next->level,
        .text_kind = next->text_kind,
        .start = next->start,
        .end = next->end,
        .line_first = next->line_first,
        .line_last = next->line_last,
        .name = {.text = events->bytes + next->name_first, .text_bytes = next->name_bytes},
        .text = {.text = events->bytes + next->text_first, .text_bytes = next->text_bytes},
        .missing_bytes = next->missing_bytes};
    if (next->kind == BLK_VIM_EVENT_REQUEST && next->request == BLK_VIM_REQUEST_CLIPBOARD_WRITE) {
        bk_vim_register_text kept = {0};
        const bool is_there = bk_vim_register_read(&vim->registers, next->reg, &kept);
        BK_ASSERT(is_there);
        own.text = answers_piece(kept.text);
        own.text_kind = (uint32_t)kept.kind;
    }
    // Its texts stay where they are until the next call that changes something.
    events->count -= 1;
    bk_memory_move(
        &events->all[0], &events->all[1], (uint64_t)events->count * sizeof(bk_vim_event));
    BK_ASSERT(own.kind != 0);
    bk_app_vim_event_write(event, &own);
    return BLK_OK;
}

/// Before something that is of no window: the room of the key, if no command has something there.
static bk_vim_scratch answers_scratch(struct blk_vim *vim) {
    const bk_vim_scratch before = vim->scratch;
    BK_ASSERT(vim->scratch.used <= vim->scratch.size);
    vim->scratch.is_full = false;
    BK_ASSERT(before.bytes == vim->scratch.bytes);
    return before;
}

static blk_result answers_done(struct blk_vim *vim, bk_vim_scratch before, blk_result result) {
    const bool is_full = vim->scratch.is_full;
    BK_ASSERT(before.bytes == vim->scratch.bytes);
    vim->scratch = before;
    vim->scratch.is_full = false;
    BK_ASSERT(vim->scratch.used <= vim->scratch.size);
    return is_full ? BLK_LIMIT_REACHED : result;
}

static uint32_t answers_modes(uint32_t flags) {
    BK_ASSERT(BK_VIM_MAP_ALL == 31U);
    const uint32_t modes = flags & BK_VIM_MAP_ALL;
    BK_ASSERT(modes <= BK_VIM_MAP_ALL);
    return modes;
}

blk_result blk_vim_map(blk_vim *vim, uint32_t flags, blk_piece from, blk_piece to) {
    bk_vim_text left = {0};
    bk_vim_text right = {0};
    BK_ASSERT(vim != NULL);
    if (answers_modes(flags) == 0) return BLK_INVALID;
    if ((flags & ~(BK_VIM_MAP_ALL | BLK_VIM_MAP_AGAIN)) != 0) return BLK_INVALID;
    if (!answers_text(from, BK_VIM_LINE_BYTES, &left)) return BLK_INVALID;
    if (!answers_text(to, BK_VIM_LINE_BYTES, &right)) return BLK_INVALID;
    const bk_vim_scratch before = answers_scratch(vim);
    BK_ASSERT(before.used <= before.size);
    return answers_done(vim, before,
        bk_vim_map_text(vim, answers_modes(flags), (flags & BLK_VIM_MAP_AGAIN) != 0, left, right));
}

blk_result blk_vim_unmap(blk_vim *vim, uint32_t flags, blk_piece from) {
    bk_vim_text left = {0};
    const uint32_t modes = answers_modes(flags);
    BK_ASSERT(vim != NULL);
    if (modes == 0 || (flags & ~(BK_VIM_MAP_ALL | BLK_VIM_MAP_OWN)) != 0) return BLK_INVALID;
    if (!answers_text(from, BK_VIM_LINE_BYTES, &left)) return BLK_INVALID;
    const bk_vim_scratch before = answers_scratch(vim);
    BK_ASSERT(before.bytes == vim->scratch.bytes);
    return answers_done(
        vim, before, bk_vim_unmap_text(vim, modes, left, (flags & BLK_VIM_MAP_OWN) != 0));
}

blk_result blk_vim_action_define(blk_vim *vim, blk_piece name, uint32_t flags, blk_piece question) {
    bk_vim_text own = {0};
    bk_vim_text asked = {0};
    BK_ASSERT(vim != NULL);
    if (flags >= 2U * BLK_VIM_ACTION_ENDS_VISUAL) return BLK_INVALID;
    if (!answers_text(name, BK_VIM_NAME_BYTES - 1U, &own) || own.size == 0) return BLK_INVALID;
    if (!answers_text(question, BK_VIM_NAME_BYTES - 1U, &asked)) return BLK_INVALID;
    const uint32_t place = bk_vim_action_place(vim, own);
    if (place == BK_VIM_NOWHERE) return BLK_LIMIT_REACHED;
    BK_ASSERT(place < vim->actions_count);
    bk_vim_action *action = &vim->actions[place];
    action->flags = flags;
    action->is_defined = true;
    action->question_bytes = asked.size;
    bk_memory_copy(action->question, asked.bytes, asked.size);
    return BLK_OK;
}

blk_result blk_vim_command_define(
    blk_vim *vim, blk_piece name, uint32_t name_bytes_min, uint32_t flags) {
    bk_vim_text own = {0};
    BK_ASSERT(vim != NULL);
    if (flags >= 2U * BLK_VIM_COMMAND_WAITS) return BLK_INVALID;
    if (!answers_text(name, BK_VIM_NAME_BYTES - 1U, &own) || own.size == 0) return BLK_INVALID;
    if (name_bytes_min == 0 || name_bytes_min > own.size) return BLK_INVALID;
    uint32_t place = 0;
    while (place < vim->commands_count) {
        const bk_vim_command *other = &vim->commands[place];
        const bk_vim_text text = {.bytes = other->name, .size = other->name_bytes};
        if (bk_vim_text_is(text, own)) break;
        place += 1;
    }
    if (place == vim->commands_max) return BLK_LIMIT_REACHED;
    if (place == vim->commands_count) vim->commands_count += 1;
    bk_vim_command *command = &vim->commands[place];
    *command = (bk_vim_command){.name_bytes = own.size, .name_min = name_bytes_min, .flags = flags};
    bk_memory_copy(command->name, own.bytes, own.size);
    BK_ASSERT(vim->commands_count <= vim->commands_max);
    return BLK_OK;
}

blk_result blk_vim_register_get(blk_vim *vim, uint32_t name, blk_piece *text, uint32_t *text_kind) {
    BK_ASSERT(vim != NULL);
    BK_ASSERT(text != NULL);
    BK_ASSERT(text_kind != NULL);
    bk_vim_register_text read = {0};
    *text = (blk_piece){0};
    *text_kind = BLK_VIM_CHARS;
    if (!bk_vim_register_is_name(name)) return BLK_INVALID;
    if (name == ':' || name == '.' || name == '/') {
        const bk_vim_kept *kept = name == ':'   ? &vim->command_last
                                  : name == '.' ? &vim->insert_last
                                                : &vim->search.pattern;
        *text = answers_piece(bk_vim_kept_text(kept));
        return kept->size == 0 ? BLK_NOTHING_TO_DO : BLK_OK;
    }
    if (!bk_vim_register_read(&vim->registers, name, &read) || read.text.size == 0) {
        return BLK_NOTHING_TO_DO;
    }
    *text = answers_piece(read.text);
    *text_kind = (uint32_t)read.kind;
    return BLK_OK;
}

blk_result blk_vim_register_set(blk_vim *vim, uint32_t name, blk_piece text, uint32_t text_kind) {
    bk_vim_text own = {0};
    BK_ASSERT(vim != NULL);
    if (!bk_vim_register_is_writable(name) || text_kind > BLK_VIM_BLOCK) return BLK_INVALID;
    if (!answers_text(text, vim->registers.room, &own)) return BLK_INVALID;
    // The ones of the clipboard have a text. In another one a `\r` may be the Enter of a macro.
    const bk_vim_scratch before = answers_scratch(vim);
    if (name == '+' || name == '*') own = bk_vim_text_breaks(&vim->scratch, own, false);
    const bk_vim_register_text written = {.text = own, .kind = (bk_vim_kind)text_kind};
    BK_ASSERT(written.kind <= BK_VIM_BLOCK);
    const bool is_written = !vim->scratch.is_full &&
                            bk_vim_register_write(&vim->registers, name, &written);
    return answers_done(vim, before, is_written ? BLK_OK : BLK_LIMIT_REACHED);
}

blk_result blk_vim_option_get(
    blk_vim *vim, uint32_t window_number, blk_piece name, blk_piece *value) {
    const bk_vim_window *window = NULL;
    bk_vim_text own = {0};
    BK_ASSERT(vim != NULL);
    BK_ASSERT(value != NULL);
    if (window_number != 0) {
        window = bk_vim_call_window(vim, window_number);
        if (window == NULL) return BLK_INVALID;
    }
    if (!answers_text(name, BK_VIM_NAME_BYTES, &own) || own.size == 0) return BLK_INVALID;
    const bk_vim_scratch before = answers_scratch(vim);
    const bool is_known = bk_vim_option_read(vim, window, own);
    *value = answers_piece(bk_vim_kept_text(&vim->option_value));
    return answers_done(vim, before, is_known ? BLK_OK : BLK_INVALID);
}

uint32_t blk_vim_matches(blk_vim *vim, uint32_t window_number, uint64_t start, uint64_t end,
    blk_vim_match *matches, uint32_t matches_max) {
    bk_vim_window *window = bk_vim_call_window(vim, window_number);
    BK_ASSERT(matches != NULL || matches_max == 0);
    if (window == NULL || start > end) return 0;
    const bk_vim_scratch before = answers_scratch(vim);
    const bk_vim_matches_asked asked = {
        .start = start, .end = end, .matches = matches, .matches_max = matches_max};
    const uint32_t count = bk_vim_search_matches(window, &asked);
    (void)answers_done(vim, before, BLK_OK);
    return count;
}

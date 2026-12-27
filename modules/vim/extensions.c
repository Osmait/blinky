#define BLK_UNSTABLE
#include "vim/extensions.h"

#include "base/assert.h"

#include "blinky_vim.h"
#include "vim/comments.h"
#include "vim/events.h"
#include "vim/folds.h"
#include "vim/key.h"
#include "vim/lines.h"
#include "vim/normal.h"
#include "vim/notation.h"
#include "vim/operators.h"
#include "vim/pending.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/surround.h"
#include "vim/visual.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// What the engine does for a `<Plug>(name)`.
typedef enum extensions_kind {
    EXTENSION_ACTION, // It is of the app.
    EXTENSION_SURROUND_ADD,
    EXTENSION_SURROUND_LINE,
    EXTENSION_SURROUND_VISUAL,
    EXTENSION_SURROUND_DELETE,
    EXTENSION_SURROUND_CHANGE,
    EXTENSION_COMMENT,
    EXTENSION_COMMENT_LINE,
} extensions_kind;

static extensions_kind extensions_find(bk_vim_text name) {
    const struct {
        bk_vim_text name;
        extensions_kind kind;
    } own[] = {{BK_VIM_TEXT("surround-add"), EXTENSION_SURROUND_ADD},
        {BK_VIM_TEXT("surround-line"), EXTENSION_SURROUND_LINE},
        {BK_VIM_TEXT("surround-visual"), EXTENSION_SURROUND_VISUAL},
        {BK_VIM_TEXT("surround-delete"), EXTENSION_SURROUND_DELETE},
        {BK_VIM_TEXT("surround-change"), EXTENSION_SURROUND_CHANGE},
        {BK_VIM_TEXT("comment"), EXTENSION_COMMENT},
        {BK_VIM_TEXT("comment-line"), EXTENSION_COMMENT_LINE}};
    BK_ASSERT(name.size > 0);
    BK_ASSERT(EXTENSION_ACTION == 0);
    for (uint32_t index = 0; index < sizeof(own) / sizeof(own[0]); index += 1) {
        if (bk_vim_text_is(own[index].name, name)) return own[index].kind;
    }
    return EXTENSION_ACTION;
}

/// An action has the lines of the range, and the app may change the text or not.
static bool extensions_ended(bk_vim_window *window, uint32_t flags, bool is_done) {
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(window->mode <= BK_VIM_VISUAL_BLOCK);
    return (flags & BLK_VIM_ACTION_REPEATS) != 0 ? bk_vim_changed(window, is_done)
                                                 : bk_vim_ended(window, is_done);
}

static bool extensions_action_region(bk_vim_window *window, const bk_vim_region *region) {
    const struct blk_vim *vim = window->vim;
    BK_ASSERT(window->pending.op_action < vim->actions_count);
    const bk_vim_action *action = &vim->actions[window->pending.op_action];
    const bk_vim_text name = {.bytes = action->name, .size = action->name_bytes};
    if (!bk_vim_ask(window, name, region, 0)) return false;
    bk_vim_place cursor = region->start;
    if (region->kind == BK_VIM_LINES) cursor.column = bk_vim_first_column(window, cursor.row);
    window->cursor = bk_vim_byte_on_letter(window, cursor);
    window->wants_again = true;
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return extensions_ended(window, action->flags, true);
}

bool bk_vim_extend_region(bk_vim_window *window, bk_vim_operator op, const bk_vim_region *region) {
    BK_ASSERT(op >= BK_VIM_OP_COMMENT);
    BK_ASSERT(region->start.row <= region->end.row);
    if (op == BK_VIM_OP_COMMENT) return bk_vim_comment_region(window, region);
    if (op == BK_VIM_OP_SURROUND) return bk_vim_surround_region(window, region, false);
    return extensions_action_region(window, region);
}

bool bk_vim_extend_lines(bk_vim_window *window, bk_vim_operator op, uint32_t count) {
    bk_vim_fold lines = {0};
    BK_ASSERT(op >= BK_VIM_OP_COMMENT);
    BK_ASSERT(count > 0);
    if (op == BK_VIM_OP_COMMENT) return bk_vim_comment_lines(window, count);
    if (op == BK_VIM_OP_SURROUND) return bk_vim_surround_lines(window);
    (void)bk_vim_fold_lines(window, count, &lines);
    const bk_vim_region region = bk_vim_region_lines(lines.first, lines.last);
    return extensions_action_region(window, &region);
}

bool bk_vim_extend_letter(bk_vim_window *window, uint32_t key) {
    BK_ASSERT(window->buffer != NULL);
    if (window->pending.await != BK_VIM_AWAIT_NONE) return bk_vim_surround_letter(window, key);
    if (!bk_vim_key_is_letter(key)) return false;
    if (!bk_vim_pending_add(window, key, true)) return false;
    BK_ASSERT(window->pending.letter_action < window->vim->actions_count);
    const bk_vim_action *action = &window->vim->actions[window->pending.letter_action];
    const bk_vim_text name = {.bytes = action->name, .size = action->name_bytes};
    return extensions_ended(window, action->flags, bk_vim_ask(window, name, NULL, key));
}

/// An action that the app defined, or one that it only knows by its name.
static bool extensions_action(bk_vim_window *window, uint32_t key, bk_vim_text name) {
    const uint32_t place = key - BK_VIM_KEY_PLUG;
    const bool is_visual = bk_vim_is_visual(window->mode);
    BK_ASSERT(place < window->vim->actions_count);
    const bk_vim_action *action = &window->vim->actions[place];
    const bool is_format = !action->is_defined && bk_vim_text_is(name, BK_VIM_TEXT("format"));
    if (is_format || (action->flags & BLK_VIM_ACTION_OPERATOR) != 0) {
        window->pending.op_action = place;
        if (is_visual) {
            const bk_vim_region region = bk_vim_visual_region(window);
            bk_vim_visual_leave(window);
            return extensions_action_region(window, &region);
        }
        bk_vim_pending_operator(window, BK_VIM_OP_ACTION, key);
        return true;
    }
    if ((action->flags & BLK_VIM_ACTION_LETTER) != 0) {
        window->pending.await = BK_VIM_AWAIT_LETTER;
        window->pending.letter_action = place;
        BK_ASSERT(window->pending.letter_for == 0);
        return true;
    }
    if (!is_visual) {
        return extensions_ended(window, action->flags, bk_vim_ask(window, name, NULL, 0));
    }
    const bk_vim_region region = bk_vim_visual_region(window);
    if ((action->flags & BLK_VIM_ACTION_ENDS_VISUAL) != 0) bk_vim_visual_leave(window);
    return extensions_ended(window, action->flags, bk_vim_ask(window, name, &region, 0));
}

/// What the engine does with the area.
static bool extensions_area(bk_vim_window *window, extensions_kind kind) {
    const bk_vim_region region = bk_vim_visual_region(window);
    const bool is_lines = window->mode == BK_VIM_VISUAL_LINE;
    BK_ASSERT(region.is_visual);
    // `surround.vim` alone repeats nothing over an area: that needs one more plugin.
    if (kind != EXTENSION_COMMENT && window->vim->options.surround_vim) {
        bk_vim_visual_close(window);
    } else {
        bk_vim_visual_leave(window);
    }
    BK_ASSERT(window->mode == BK_VIM_NORMAL);
    if (kind == EXTENSION_COMMENT) return bk_vim_comment_region(window, &region);
    return bk_vim_surround_region(window, &region, is_lines);
}

bool bk_vim_plug_key(bk_vim_window *window, uint32_t key) {
    const bk_vim_text name = bk_vim_plug_name(window->vim, key);
    BK_ASSERT(bk_vim_key_is_plug(key));
    BK_ASSERT(window->buffer != NULL);
    if (name.size == 0 || window->pending.op != BK_VIM_OP_NONE) return false;
    if (!bk_vim_pending_add(window, key, true)) return false;
    const bool is_visual = bk_vim_is_visual(window->mode);
    const extensions_kind kind = extensions_find(name);
    switch (kind) {
    case EXTENSION_SURROUND_VISUAL:
        return is_visual && extensions_area(window, kind);
    case EXTENSION_SURROUND_ADD:
    case EXTENSION_COMMENT:
        if (is_visual) return extensions_area(window, kind);
        bk_vim_pending_operator(
            window, kind == EXTENSION_COMMENT ? BK_VIM_OP_COMMENT : BK_VIM_OP_SURROUND, key);
        return true;
    case EXTENSION_SURROUND_LINE:
        return bk_vim_surround_lines(window);
    case EXTENSION_SURROUND_DELETE:
    case EXTENSION_SURROUND_CHANGE:
        window->pending.await = BK_VIM_AWAIT_SURROUND_OLD;
        window->pending.letter_for = kind == EXTENSION_SURROUND_CHANGE ? 'c' : 'd';
        return true;
    case EXTENSION_COMMENT_LINE:
        return bk_vim_comment_lines(window, bk_vim_count(window));
    case EXTENSION_ACTION:
        break;
    }
    return extensions_action(window, key, name);
}

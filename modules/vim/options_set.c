// `:set`: the items of a line, with what goes after each name.
#define BLK_UNSTABLE
#include "base/assert.h"

#include "vim/events.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/options.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum options_set_what {
    OPTIONS_SET,
    OPTIONS_SAY,
    OPTIONS_TURN, // `!`, or `inv` before.
    OPTIONS_OFF,  // `no` before.
    OPTIONS_FIRST,
    OPTIONS_ADD,
    OPTIONS_TAKE,
    OPTIONS_ADD_BEFORE,
} options_set_what;

typedef struct options_set_item {
    bk_vim_option option;
    options_set_what what;
    bk_vim_text value;
    bool has_value;
} options_set_item;

/// What goes after the name. False if it is none of them.
static bool options_set_sign(options_set_item *item, bk_vim_text sign) {
    BK_ASSERT(sign.bytes != NULL || sign.size == 0);
    BK_ASSERT(!item->has_value);
    if (sign.size == 0) return true;
    if (sign.bytes[0] == '=' || sign.bytes[0] == ':') {
        item->has_value = true;
        item->value = bk_vim_text_part(sign, 1, sign.size);
        return true;
    }
    if (sign.size >= 2 && sign.bytes[1] == '=') {
        item->has_value = true;
        item->value = bk_vim_text_part(sign, 2, sign.size);
        item->what = sign.bytes[0] == '+'   ? OPTIONS_ADD
                     : sign.bytes[0] == '-' ? OPTIONS_TAKE
                                            : OPTIONS_ADD_BEFORE;
        return sign.bytes[0] == '+' || sign.bytes[0] == '-' || sign.bytes[0] == '^';
    }
    if (bk_vim_text_is(sign, BK_VIM_TEXT("?"))) {
        item->what = OPTIONS_SAY;
        return true;
    }
    if (bk_vim_text_is(sign, BK_VIM_TEXT("!"))) {
        item->what = OPTIONS_TURN;
        return true;
    }
    item->what = OPTIONS_FIRST;
    return bk_vim_text_is(sign, BK_VIM_TEXT("&")) || bk_vim_text_is(sign, BK_VIM_TEXT("&vim")) ||
           bk_vim_text_is(sign, BK_VIM_TEXT("&vi"));
}

/// The option of a name, which may have `no` or `inv` before.
static bool options_set_name(options_set_item *item, bk_vim_text name) {
    BK_ASSERT(name.bytes != NULL || name.size == 0);
    if (bk_vim_option_find(name, &item->option)) return true;
    uint32_t before = 0;
    options_set_what what = item->what;
    if (bk_vim_text_starts(name, BK_VIM_TEXT("no"))) {
        before = 2;
        what = OPTIONS_OFF;
    } else if (bk_vim_text_starts(name, BK_VIM_TEXT("inv"))) {
        before = 3;
        what = OPTIONS_TURN;
    }
    if (before == 0) return false;
    if (item->what == OPTIONS_SET) item->what = what;
    BK_ASSERT(before < 4);
    return bk_vim_option_find(bk_vim_text_part(name, before, name.size), &item->option) &&
           item->option.kind == BK_VIM_OPTION_IS;
}

/// What `:set name?` says.
static void options_set_say(bk_vim_window *window, const bk_vim_option *option,
    bk_vim_option_scope scope, bk_vim_build *message) {
    const bk_vim_text value = bk_vim_option_value(window, option, scope);
    BK_ASSERT(option->name.size > 0);
    if (message->size > 0) bk_vim_build_letter(message, '\n');
    const bool is_off = option->kind == BK_VIM_OPTION_IS && value.bytes[0] == '0';
    bk_vim_build_add(message, is_off ? BK_VIM_TEXT("no") : BK_VIM_TEXT("  "));
    bk_vim_build_add(message, option->name);
    BK_ASSERT(option->kind != BK_VIM_OPTION_IS || value.size == 1);
    if (option->kind == BK_VIM_OPTION_IS) return;
    bk_vim_build_letter(message, '=');
    bk_vim_build_add(message, value);
}

/// A number, which may have a sign. False if it is not one.
static bool options_set_number(bk_vim_text text, int64_t *number) {
    const bool is_less = text.size > 0 && text.bytes[0] == '-';
    uint32_t at = is_less ? 1U : 0U;
    const uint32_t read = bk_vim_number_read(text, &at);
    BK_ASSERT(number != NULL);
    BK_ASSERT(at <= text.size);
    if (read == BK_VIM_NOWHERE || at < text.size) return false;
    *number = is_less ? -(int64_t)read : (int64_t)read;
    return true;
}

/// A number and another one, as text. False if one of them is not a number.
static bool options_set_count(bk_vim_window *window, options_set_what what, bk_vim_text value,
    bk_vim_text other, bk_vim_text *sum) {
    int64_t first = 0;
    int64_t second = 0;
    if (!options_set_number(value, &first) || !options_set_number(other, &second)) return false;
    // None of both is so large that this goes round.
    const int64_t total = what == OPTIONS_TAKE  ? first - second
                          : what == OPTIONS_ADD ? first + second
                                                : first * second;
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    if (total < 0) bk_vim_build_letter(&build, '-');
    bk_vim_build_number(&build, (uint64_t)(total < 0 ? -total : total), 10);
    *sum = bk_vim_build_text(&build);
    BK_ASSERT(what >= OPTIONS_ADD);
    BK_ASSERT(sum->size > 0 || window->vim->scratch.is_full);
    return true;
}

/// `+=`, `-=` and `^=` of a list with commas.
static bk_vim_text options_set_list(
    bk_vim_window *window, options_set_what what, bk_vim_text value, bk_vim_text other) {
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    BK_ASSERT(what >= OPTIONS_ADD);
    if (what != OPTIONS_TAKE) {
        bk_vim_build_add(&build, what == OPTIONS_ADD ? value : other);
        if (value.size > 0) bk_vim_build_letter(&build, ',');
        bk_vim_build_add(&build, what == OPTIONS_ADD ? other : value);
        return bk_vim_build_text(&build);
    }
    for (uint32_t at = 0; at < value.size; at += 1) {
        const uint32_t end = bk_vim_text_find(value, at, ',');
        const bk_vim_text item = bk_vim_text_part(value, at, end);
        BK_ASSERT(end >= at);
        at = end;
        if (bk_vim_text_is(item, other)) continue;
        if (build.size > 0) bk_vim_build_letter(&build, ',');
        bk_vim_build_add(&build, item);
    }
    return bk_vim_build_text(&build);
}

/// `+=`, `-=` and `^=` of letters. Only what is there in one piece goes away, and what goes in
/// twice stays once when it is written.
static bk_vim_text options_set_letters(
    bk_vim_window *window, options_set_what what, bk_vim_text value, bk_vim_text other) {
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    uint32_t at = 0;
    BK_ASSERT(what >= OPTIONS_ADD);
    if (what != OPTIONS_TAKE) {
        bk_vim_build_add(&build, what == OPTIONS_ADD ? value : other);
        bk_vim_build_add(&build, what == OPTIONS_ADD ? other : value);
        return bk_vim_build_text(&build);
    }
    while (at < value.size && !bk_vim_text_starts(bk_vim_text_part(value, at, value.size), other)) {
        at += 1;
    }
    if (at == value.size) return value;
    BK_ASSERT(at + other.size <= value.size);
    bk_vim_build_add(&build, bk_vim_text_part(value, 0, at));
    bk_vim_build_add(&build, bk_vim_text_part(value, at + other.size, value.size));
    return bk_vim_build_text(&build);
}

/// The value that an item writes. False if it makes no sense.
static bool options_set_value(bk_vim_window *window, const options_set_item *item,
    bk_vim_option_scope scope, bk_vim_text *value) {
    const bk_vim_option *option = &item->option;
    const bk_vim_text now = bk_vim_option_value(window, option, scope);
    BK_ASSERT(item->what != OPTIONS_SAY);
    if (item->what == OPTIONS_FIRST) {
        *value = bk_vim_option_first(window, option);
        return true;
    }
    if (option->kind == BK_VIM_OPTION_IS) {
        const bool is_on = item->what == OPTIONS_TURN ? now.bytes[0] == '0'
                                                      : item->what != OPTIONS_OFF;
        *value = is_on ? BK_VIM_TEXT("1") : BK_VIM_TEXT("0");
        return !item->has_value;
    }
    *value = item->value;
    if (item->what < OPTIONS_ADD) return true;
    BK_ASSERT(item->has_value);
    if (option->kind == BK_VIM_OPTION_NUMBER) {
        return options_set_count(window, item->what, now, item->value, value);
    }
    *value = bk_vim_option_is_letters(option)
                 ? options_set_letters(window, item->what, now, item->value)
                 : options_set_list(window, item->what, now, item->value);
    return true;
}

/// The value stays, for who asks for it, but nobody should think that it works.
static void options_set_warn(bk_vim_window *window, const bk_vim_option *option) {
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    BK_ASSERT(option->name.size > 0);
    bk_vim_build_letter(&build, '\'');
    bk_vim_build_add(&build, option->name);
    bk_vim_build_letter(&build, '=');
    bk_vim_build_add(&build, bk_vim_option_value(window, option, BK_VIM_SCOPE_LOCAL));
    bk_vim_build_add(&build, BK_VIM_TEXT("' does nothing here"));
    bk_vim_say(window, BK_VIM_WARNS, bk_vim_build_text(&build));
    BK_ASSERT(window->message_level == BK_VIM_WARNS);
}

static bool options_set_one(
    bk_vim_window *window, bk_vim_text text, bk_vim_option_scope scope, bk_vim_build *message) {
    options_set_item item = {.what = OPTIONS_SET};
    uint32_t size = 0;
    BK_ASSERT(text.size > 0);
    while (size < text.size && (bk_vim_is_alpha(text.bytes[size]) || text.bytes[size] == '_' ||
                                   bk_vim_is_digit(text.bytes[size]))) {
        size += 1;
    }
    const bk_vim_text name = bk_vim_text_part(text, 0, size);
    if (!options_set_sign(&item, bk_vim_text_part(text, size, text.size)) ||
        !options_set_name(&item, name)) {
        bk_vim_fail(window, BK_VIM_TEXT("E518: Unknown option: "), text);
        return false;
    }
    const bool is_text = item.option.kind != BK_VIM_OPTION_IS;
    if (item.what == OPTIONS_SAY || (is_text && item.what == OPTIONS_SET && !item.has_value)) {
        options_set_say(window, &item.option, scope, message);
        return true;
    }
    if (is_text && item.what == OPTIONS_TURN) {
        bk_vim_fail(window, BK_VIM_TEXT("E488: Trailing characters: "), text);
        return false;
    }
    // The command of another window goes on as if nobody had said anything here.
    const struct blk_vim *vim = window->vim;
    const bool is_apart = vim->blocked.number != 0 ||
                          (vim->keys_window != 0 && vim->keys_window != window->id);
    if (is_apart && !bk_vim_option_is_local(&item.option)) {
        bk_vim_fail(
            window, BK_VIM_TEXT("Another window waits, and this is of all of them: "), text);
        return false;
    }
    bk_vim_text value = {0};
    if (!options_set_value(window, &item, scope, &value)) {
        bk_vim_fail(window, BK_VIM_TEXT("E474: Invalid argument: "), text);
        return false;
    }
    BK_ASSERT(value.bytes != NULL || value.size == 0);
    if (!bk_vim_option_write(window, &item.option, value, scope)) return false;
    // After `$` it stays at the end of the lines.
    if (bk_vim_option_is_measured(&item.option) && window->want != BK_VIM_COLUMN_MAX) {
        window->wants_again = true;
    }
    if (bk_vim_option_is_idle(window, &item.option)) options_set_warn(window, &item.option);
    return true;
}

/// `:set all`.
static void options_set_all(
    bk_vim_window *window, bk_vim_option_scope scope, bk_vim_build *message) {
    BK_ASSERT(window->buffer != NULL);
    for (uint32_t place = 0; place < BK_VIM_OPTIONS_COUNT; place += 1) {
        const bk_vim_option option = bk_vim_option_at(place);
        options_set_say(window, &option, scope, message);
    }
    BK_ASSERT(message->size > 0 || window->vim->scratch.is_full);
}

bool bk_vim_options_set(bk_vim_window *window, bk_vim_text items, bk_vim_option_scope scope) {
    bk_vim_build message = bk_vim_build_open(&window->vim->scratch);
    uint32_t at = 0;
    BK_ASSERT(scope <= BK_VIM_SCOPE_GLOBAL);
    while (true) {
        while (bk_vim_is_blank_at(items, at)) at += 1;
        if (at >= items.size) break;
        bk_vim_build item = bk_vim_build_open(&window->vim->scratch);
        for (; at < items.size && !bk_vim_is_blank_at(items, at); at += 1) {
            if (items.bytes[at] == '\\' && at + 1U < items.size) at += 1;
            bk_vim_build_fill(&item, items.bytes[at], 1);
        }
        const bk_vim_text text = bk_vim_build_text(&item);
        if (text.size == 0) return false; // There was no room for it.
        if (bk_vim_text_is(text, BK_VIM_TEXT("all"))) {
            options_set_all(window, scope, &message);
        } else if (!options_set_one(window, text, scope, &message)) {
            return false;
        }
    }
    BK_ASSERT(at >= items.size);
    if (message.size > 0) bk_vim_say(window, BK_VIM_SAYS, bk_vim_build_text(&message));
    return true;
}

#define BLK_UNSTABLE
#include "vim/events.h"

#include "base/assert.h"
#include "base/memory.h"

#include "blinky_vim.h"
#include "vim/kept.h"
#include "vim/lines.h"
#include "vim/operators.h"
#include "vim/pending.h"
#include "vim/room.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void bk_vim_events_clean(bk_vim_events *events) {
    BK_ASSERT(events->count <= events->max);
    uint32_t used = 0;
    for (uint32_t index = 0; index < events->count; index += 1) {
        bk_vim_event *event = &events->all[index];
        const uint32_t size = event->name_bytes + event->text_bytes;
        BK_ASSERT(event->name_first >= used);
        BK_ASSERT(event->text_first == event->name_first + event->name_bytes);
        bk_memory_move(events->bytes + used, events->bytes + event->name_first, size);
        event->name_first = used;
        event->text_first = used + event->name_bytes;
        used += size;
    }
    events->bytes_used = used;
}

static void events_remove(bk_vim_events *events, uint32_t index) {
    BK_ASSERT(index < events->count);
    BK_ASSERT(events->count <= events->max);
    const uint32_t after = events->count - index - 1U;
    const uint32_t size = events->all[index].name_bytes + events->all[index].text_bytes;
    BK_ASSERT(size <= events->bytes_used);
    events->bytes_used -= size;
    bk_memory_move(
        &events->all[index], &events->all[index + 1U], (uint64_t)after * sizeof(bk_vim_event));
    events->count -= 1;
}

void bk_vim_events_take_back(bk_vim_events *events) {
    const uint32_t first = events->unit_count < events->count ? events->count - events->unit_count
                                                              : 0;
    BK_ASSERT(events->count <= events->max);
    for (uint32_t index = events->count; index > first; index -= 1) {
        const uint32_t kind = events->all[index - 1U].kind;
        const bool is_said = kind == BLK_VIM_EVENT_MESSAGE || kind == BLK_VIM_EVENT_BELL;
        if (is_said) events_remove(events, index - 1U);
    }
    bk_vim_events_clean(events);
    events->unit_count = 0;
    BK_ASSERT(events->bytes_used <= events->bytes_max);
}

/// The oldest one that is not a request goes away. False if there is none. The bytes of the others
/// stay where they were: `bk_vim_events_clean` puts them together.
static bool events_drop(bk_vim_events *events) {
    BK_ASSERT(events->count <= events->max);
    uint32_t oldest = 0;
    while (oldest < events->count && events->all[oldest].kind == BLK_VIM_EVENT_REQUEST) oldest += 1;
    if (oldest == events->count) return false;
    events_remove(events, oldest);
    BK_ASSERT(oldest <= events->count);
    return true;
}

bool bk_vim_event_add(
    struct blk_vim *vim, const bk_vim_event *event, bk_vim_text name, bk_vim_text text) {
    bk_vim_events *events = &vim->events;
    BK_ASSERT(event->kind >= BLK_VIM_EVENT_MODE);
    BK_ASSERT(event->kind <= BLK_VIM_EVENT_REQUEST);
    const uint64_t size = (uint64_t)name.size + text.size;
    if (size > events->bytes_max) return false;
    if (events->count == events->max || size > events->bytes_max - events->bytes_used) {
        bk_vim_events_clean(events);
    }
    bool has_dropped = false;
    bool has_room = true;
    while (events->count == events->max || size > events->bytes_max - events->bytes_used) {
        has_room = events_drop(events);
        if (!has_room) break;
        has_dropped = true;
    }
    if (has_dropped) bk_vim_events_clean(events);
    if (!has_room) return false;
    bk_vim_event *added = &events->all[events->count];
    *added = *event;
    added->name_first = events->bytes_used;
    added->name_bytes = name.size;
    added->text_first = events->bytes_used + name.size;
    added->text_bytes = text.size;
    bk_memory_copy(events->bytes + added->name_first, name.bytes, name.size);
    bk_memory_copy(events->bytes + added->text_first, text.bytes, text.size);
    events->bytes_used += (uint32_t)size;
    events->count += 1;
    events->unit_count += 1;
    BK_ASSERT(events->bytes_used <= events->bytes_max);
    return true;
}

void bk_vim_say(bk_vim_window *window, uint32_t level, bk_vim_text text) {
    BK_ASSERT(level <= BK_VIM_FAILS);
    BK_ASSERT(window->message.room > 0);
    // One that is too long loses its end, at a letter.
    uint32_t size = text.size < window->message.room ? text.size : window->message.room;
    while (size < text.size && size > 0 && (text.bytes[size] & 0xC0U) == 0x80U) size -= 1;
    const bk_vim_text shown = bk_vim_text_part(text, 0, size);
    (void)bk_vim_kept_set(&window->message, shown);
    window->message_level = level;
    window->message_stays = true;
    window->vim->room.has_said = true;
    const bk_vim_event event = {
        .kind = BLK_VIM_EVENT_MESSAGE, .window = window->id, .level = level, .count = 1};
    (void)bk_vim_event_add(window->vim, &event, (bk_vim_text){0}, shown);
}

void bk_vim_fail(bk_vim_window *window, bk_vim_text text, bk_vim_text after) {
    BK_ASSERT(text.size > 0);
    BK_ASSERT(after.bytes != NULL || after.size == 0);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_build_add(&build, text);
    bk_vim_build_add(&build, after);
    bk_vim_say(window, BK_VIM_FAILS, bk_vim_build_text(&build));
}

void bk_vim_say_lines(
    bk_vim_window *window, bk_vim_text before, uint32_t count, bk_vim_text after) {
    BK_ASSERT(count > 0);
    BK_ASSERT(after.size > 0);
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    bk_vim_build_add(&build, before);
    bk_vim_build_number(&build, count, 10);
    bk_vim_build_add(&build, count == 1 ? BK_VIM_TEXT(" line ") : BK_VIM_TEXT(" lines "));
    bk_vim_build_add(&build, after);
    bk_vim_say(window, BK_VIM_SAYS, bk_vim_build_text(&build));
}

void bk_vim_ring(bk_vim_window *window) {
    BK_ASSERT(window->vim != NULL);
    BK_ASSERT(window->id > 0);
    const bk_vim_event event = {.kind = BLK_VIM_EVENT_BELL, .window = window->id, .count = 1};
    (void)bk_vim_event_add(window->vim, &event, (bk_vim_text){0}, (bk_vim_text){0});
}

void bk_vim_message_pass(bk_vim_window *window) {
    BK_ASSERT(window->message.size <= window->message.room);
    BK_ASSERT(window->message_level <= BK_VIM_FAILS);
    if (window->message_stays) {
        window->message_stays = false;
    } else {
        window->message.size = 0;
    }
}

bool bk_vim_request(bk_vim_window *window, const bk_vim_event *event, bk_vim_text name,
    bk_vim_text text, bool is_blocking) {
    struct blk_vim *vim = window->vim;
    BK_ASSERT(event->request >= BLK_VIM_REQUEST_CLIPBOARD_READ);
    BK_ASSERT(event->request <= BLK_VIM_REQUEST_ROOM);
    if (is_blocking && vim->blocked.number != 0) return false;
    bk_vim_event asked = *event;
    asked.kind = BLK_VIM_EVENT_REQUEST;
    asked.window = window->id;
    asked.number = vim->request_next;
    if (asked.count == 0) asked.count = 1;
    if (is_blocking) asked.flags |= BLK_VIM_EVENT_WAITS;
    if (!bk_vim_event_add(vim, &asked, name, text)) return false;
    vim->asked[asked.number % BK_VIM_ASKED] = (bk_vim_asked){
        .number = asked.number, .window = window->id};
    vim->request_next = vim->request_next == UINT32_MAX ? 1U : vim->request_next + 1U;
    if (is_blocking) {
        vim->blocked = (bk_vim_blocked){.number = asked.number,
            .window = window->id,
            .request = asked.request,
            .reg = asked.reg,
            .is_line = asked.request == BLK_VIM_REQUEST_COMMAND &&
                       (asked.flags & BLK_VIM_EVENT_OF_KEYS) == 0,
            .is_quiet = vim->is_quiet};
    }
    return true;
}

bool bk_vim_request_clipboard(bk_vim_window *window, uint32_t reg) {
    bk_vim_events *events = &window->vim->events;
    const bk_vim_event event = {.request = BLK_VIM_REQUEST_CLIPBOARD_WRITE, .reg = reg};
    BK_ASSERT(reg == '+' || reg == '*');
    BK_ASSERT(events->count <= events->max);
    for (uint32_t index = 0; index < events->count; index += 1) {
        const bk_vim_event *other = &events->all[index];
        if (other->kind != BLK_VIM_EVENT_REQUEST || other->request != event.request) continue;
        if (other->reg != reg) continue;
        events_remove(events, index);
        break;
    }
    return bk_vim_request(window, &event, (bk_vim_text){0}, (bk_vim_text){0}, false);
}

void bk_vim_event_region(
    const bk_vim_window *window, const bk_vim_region *region, bk_vim_event *event) {
    BK_ASSERT(region->start.row <= region->end.row);
    BK_ASSERT(region->kind <= BK_VIM_BLOCK);
    event->flags |= BLK_VIM_EVENT_HAS_RANGE;
    event->text_kind = region->kind;
    event->line_first = region->start.row;
    event->line_last = region->end.row;
    if (region->kind == BK_VIM_CHARS) {
        bk_vim_region_bytes(window, region, &event->start, &event->end);
        return;
    }
    event->start = bk_vim_line_start(window, region->start.row);
    event->end = bk_vim_line_next(window, region->end.row);
}

/// Whether the keys wait for the answer of an action.
static bool events_waits(const struct blk_vim *vim, bk_vim_text name) {
    BK_ASSERT(name.size > 0);
    BK_ASSERT(vim->actions_count <= vim->actions_max);
    for (uint32_t index = 0; index < vim->actions_count; index += 1) {
        const bk_vim_action *action = &vim->actions[index];
        const bk_vim_text own = {.bytes = action->name, .size = action->name_bytes};
        if (bk_vim_text_is(own, name)) return (action->flags & BLK_VIM_ACTION_WAITS) != 0;
    }
    return false;
}

bool bk_vim_ask(
    bk_vim_window *window, bk_vim_text name, const bk_vim_region *region, uint32_t letter) {
    const uint32_t row = bk_vim_place_of(window, window->cursor).row;
    BK_ASSERT(name.size > 0);
    BK_ASSERT(window->buffer != NULL);
    // What the app does for `gq` is a change of Vim. In the other ones it knows what it does.
    if (bk_vim_text_is(name, BK_VIM_TEXT("format")) && !bk_vim_room_may_write(window)) return false;
    bk_vim_event event = {.request = BLK_VIM_REQUEST_ACTION,
        .count = bk_vim_count(window),
        .reg = window->pending.reg,
        .letter = letter,
        .start = window->cursor,
        .end = window->cursor,
        .line_first = row,
        .line_last = row};
    if (bk_vim_count_typed(window) > 0) event.flags |= BLK_VIM_EVENT_HAS_COUNT;
    if (region != NULL) bk_vim_event_region(window, region, &event);
    return bk_vim_request(window, &event, name, (bk_vim_text){0}, events_waits(window->vim, name));
}

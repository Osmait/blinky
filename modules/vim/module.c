// The functions of `blinky_vim.h` that make things: the engine, and its windows.
#define BLK_UNSTABLE
#include "blinky_vim.h"

#include "base/app_memory.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"

#include "blinky.h"
#include "vim/app_structs.h"
#include "vim/calls.h"
#include "vim/edits.h"
#include "vim/far_marks.h"
#include "vim/follow.h"
#include "vim/jumps.h"
#include "vim/letters.h"
#include "vim/options.h"
#include "vim/scratch.h"
#include "vim/structs.h"
#include "vim/typeahead.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BYTES_MAX (1U << 30U) // Of each room of bytes.
#define ITEMS_MAX (1U << 24U) // Of each table.
#define WORK_BYTES_MIN (1U << 16U)
#define KEYS_BUDGET 1000000U
#define REPLACED_MIN 64U

static uint32_t module_or(uint32_t value, uint32_t instead) {
    BK_ASSERT(instead > 0);
    const uint32_t chosen = value == 0 ? instead : value;
    BK_ASSERT(chosen > 0);
    return chosen;
}

static blk_vim_options module_limits(const blk_vim_options *options) {
    blk_vim_options own = *options;
    own.work_bytes_max = module_or(own.work_bytes_max, 1U << 28U);
    own.text_bytes_max = module_or(own.text_bytes_max, 1U << 26U);
    own.keys_max = module_or(own.keys_max, 1U << 16U);
    own.repeat_keys_max = module_or(own.repeat_keys_max, 1U << 14U);
    own.mappings_max = module_or(own.mappings_max, 512);
    own.mapping_keys_max = module_or(own.mapping_keys_max, 1U << 14U);
    own.insert_bytes_max = module_or(own.insert_bytes_max, 1U << 16U);
    own.block_rows_max = module_or(own.block_rows_max, 1000000);
    own.windows_max = module_or(own.windows_max, 16);
    own.events_max = module_or(own.events_max, 256);
    own.event_bytes_max = module_or(own.event_bytes_max, 1U << 16U);
    own.actions_max = module_or(own.actions_max, 128);
    own.commands_max = module_or(own.commands_max, 64);
    own.history_bytes_max = module_or(own.history_bytes_max, 1U << 16U);
    BK_ASSERT(own.windows_max > 0);
    BK_ASSERT(own.work_bytes_max > 0);
    return own;
}

static bool module_limits_are_good(const blk_vim_options *limits) {
    const uint32_t rooms[] = {limits->work_bytes_max, limits->text_bytes_max,
        limits->insert_bytes_max, limits->event_bytes_max, limits->history_bytes_max};
    const uint32_t tables[] = {limits->keys_max, limits->repeat_keys_max, limits->mappings_max,
        limits->mapping_keys_max, limits->block_rows_max, limits->windows_max, limits->events_max,
        limits->actions_max, limits->commands_max};
    BK_ASSERT(limits->windows_max > 0);
    for (uint32_t index = 0; index < sizeof(rooms) / sizeof(rooms[0]); index += 1) {
        if (rooms[index] > BYTES_MAX) return false;
    }
    for (uint32_t index = 0; index < sizeof(tables) / sizeof(tables[0]); index += 1) {
        if (tables[index] > ITEMS_MAX) return false;
    }
    BK_ASSERT(limits->keys_max > 0);
    // A message, a line of `:` and a few lines of text have to fit. In an insert, the letter of
    // `r`.
    return limits->work_bytes_max >= WORK_BYTES_MIN && limits->event_bytes_max >= 1024U &&
           limits->history_bytes_max >= 2048U && limits->insert_bytes_max >= 16U;
}

static bk_vim_kept module_kept(bk_arena *arena, uint32_t room) {
    BK_ASSERT(room > 0);
    const bk_vim_kept kept = {.bytes = bk_arena_take(arena, room, 1), .room = room};
    BK_ASSERT(bk_arena_is_measuring(arena) || kept.bytes != NULL);
    return kept;
}

static bk_vim_repeat module_record(bk_arena *arena, uint32_t max) {
    BK_ASSERT(max > 0);
    const bk_vim_repeat record = {
        .keys = bk_arena_take(arena, (uint64_t)max * sizeof(uint32_t), alignof(uint32_t)),
        .max = max};
    BK_ASSERT(bk_arena_is_measuring(arena) || record.keys != NULL);
    return record;
}

/// The rooms of a window. They stay when it closes, and the next one has them.
static void module_window(bk_arena *arena, const blk_vim_options *limits, bk_vim_window *window) {
    const uint32_t replaced = limits->insert_bytes_max / 4U + REPLACED_MIN;
    bk_vim_window rooms = {
        .insert = {.raw = module_kept(arena, limits->insert_bytes_max),
            .replaced_text = module_kept(arena, limits->insert_bytes_max),
            .replaced = bk_arena_take(
                arena, (uint64_t)replaced * sizeof(bk_vim_replaced), alignof(bk_vim_replaced)),
            .replaced_max = replaced},
        .line = {.text = module_kept(arena, BK_VIM_LINE_BYTES),
            .history_start = module_kept(arena, BK_VIM_LINE_BYTES)},
        .confirm = {.pattern = module_kept(arena, BK_VIM_LINE_BYTES),
            .replacement = module_kept(arena, BK_VIM_LINE_BYTES)},
        .shown = module_kept(arena, BK_VIM_LINE_BYTES),
        .message = module_kept(arena, BK_VIM_LINE_BYTES)};
    BK_ASSERT(replaced > 0);
    if (window != NULL) *window = rooms;
    BK_ASSERT(window == NULL || window->buffer == NULL);
}

/// The tables and the rooms that are of the engine.
static struct blk_vim module_rooms(bk_arena *arena, const blk_vim_options *limits) {
    const uint32_t bytes = limits->history_bytes_max;
    BK_ASSERT(bytes > 0);
    BK_ASSERT(limits->keys_max > 0);
    struct blk_vim rooms = {.scratch = {.bytes = bk_arena_take(arena, limits->work_bytes_max, 16),
                                .size = limits->work_bytes_max},
        .registers = {.bytes = bk_arena_take(arena, limits->text_bytes_max, 1),
            .room = limits->text_bytes_max},
        .mappings = {.all = bk_arena_take(arena,
                         (uint64_t)limits->mappings_max * sizeof(bk_vim_mapping),
                         alignof(bk_vim_mapping)),
            .max = limits->mappings_max,
            .keys = bk_arena_take(
                arena, (uint64_t)limits->mapping_keys_max * sizeof(uint32_t), alignof(uint32_t)),
            .keys_max = limits->mapping_keys_max},
        .typeahead = {.keys = bk_arena_take(arena,
                          (uint64_t)limits->keys_max * sizeof(bk_vim_typed), alignof(bk_vim_typed)),
            .max = limits->keys_max},
        .commands_done = {.text = module_kept(arena, bytes)},
        .searches_done = {.text = module_kept(arena, bytes)},
        .events = {.all = bk_arena_take(arena, (uint64_t)limits->events_max * sizeof(bk_vim_event),
                       alignof(bk_vim_event)),
            .max = limits->events_max,
            .bytes = bk_arena_take(arena, limits->event_bytes_max, 1),
            .bytes_max = limits->event_bytes_max},
        .recorded = module_record(arena, limits->repeat_keys_max),
        .repeat = module_record(arena, limits->repeat_keys_max),
        .repeat_next = module_record(arena, limits->repeat_keys_max),
        .area_keys = {.record = module_record(arena, limits->repeat_keys_max)},
        .search = {.pattern = module_kept(arena, BK_VIM_LINE_BYTES),
            .typing = module_kept(arena, BK_VIM_LINE_BYTES),
            .sub_pattern = module_kept(arena, BK_VIM_LINE_BYTES),
            .slash = module_kept(arena, BK_VIM_LINE_BYTES),
            .sub_replacement = module_kept(arena, BK_VIM_LINE_BYTES),
            .sub_text = module_kept(arena, BK_VIM_LINE_BYTES),
            .sub_flags = module_kept(arena, BK_VIM_NAME_BYTES)},
        .option_value = module_kept(arena, BK_VIM_LINE_BYTES),
        .insert_last = module_kept(arena, limits->insert_bytes_max),
        .command_last = module_kept(arena, BK_VIM_LINE_BYTES),
        .command_next = module_kept(arena, BK_VIM_LINE_BYTES)};
    return rooms;
}

static struct blk_vim *module_layout(bk_arena *arena, const blk_vim_options *limits) {
    struct blk_vim *self = bk_arena_take(arena, sizeof(struct blk_vim), alignof(struct blk_vim));
    const uint32_t windows = limits->windows_max;
    BK_ASSERT(windows > 0);
    struct blk_vim rooms = module_rooms(arena, limits);
    rooms.windows = bk_arena_take(
        arena, (uint64_t)windows * sizeof(bk_vim_window), alignof(bk_vim_window));
    rooms.buffers = bk_arena_take(
        arena, (uint64_t)windows * sizeof(bk_vim_buffer), alignof(bk_vim_buffer));
    rooms.windows_max = windows;
    rooms.actions = bk_arena_take(
        arena, (uint64_t)limits->actions_max * sizeof(bk_vim_action), alignof(bk_vim_action));
    rooms.actions_max = limits->actions_max;
    rooms.commands = bk_arena_take(
        arena, (uint64_t)limits->commands_max * sizeof(bk_vim_command), alignof(bk_vim_command));
    rooms.commands_max = limits->commands_max;
    rooms.block_places = bk_arena_take(
        arena, (uint64_t)limits->block_rows_max * sizeof(uint32_t), alignof(uint32_t));
    rooms.block_places_max = limits->block_rows_max;
    for (uint32_t index = 0; index < windows; index += 1) {
        bk_vim_window *window = rooms.windows == NULL ? NULL : &rooms.windows[index];
        module_window(arena, limits, window);
        if (window != NULL) window->id = index + 1U;
    }
    if (bk_arena_is_measuring(arena)) return NULL;
    BK_ASSERT(self != NULL);
    bk_memory_forbid(rooms.scratch.bytes, rooms.scratch.size);
    *self = rooms;
    return self;
}

blk_result blk_vim_create(const blk_vim_options *options, blk_vim **vim) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(vim != NULL);
    blk_vim_options given;
    const blk_result known = bk_app_vim_options_read(&given, options);
    if (known != BLK_OK) return known;
    if ((given.flags & ~(BLK_VIM_CLOSES_PAIRS | BLK_VIM_FINDS_LINES)) != 0) return BLK_UNSUPPORTED;
    const blk_vim_options limits = module_limits(&given);
    if (!module_limits_are_good(&limits)) return BLK_INVALID;
    blk_pattern *compiled = NULL;
    const blk_result made = blk_pattern_create(&limits.allocator, &compiled);
    if (made != BLK_OK) return made;
    bk_arena arena = bk_arena_measure();
    (void)module_layout(&arena, &limits);
    const bk_result taken = bk_app_memory_take(&limits.allocator, &arena);
    if (taken != BK_OK) {
        blk_pattern_destroy(compiled);
        return taken == BK_INVALID ? BLK_INVALID : BLK_OUT_OF_MEMORY;
    }
    struct blk_vim *self = module_layout(&arena, &limits);
    bk_arena_seal(&arena);
    self->allocator = limits.allocator;
    self->size_bytes = arena.size_bytes;
    self->search.compiled = compiled;
    blk_pattern_words_set(compiled, bk_vim_word_kind, &self->search.compiled_keywords);
    self->request_next = 1;
    self->search.is_forward = true;
    self->keys_budget = KEYS_BUDGET;
    self->closes_pairs = (limits.flags & BLK_VIM_CLOSES_PAIRS) != 0;
    self->finds_lines = (limits.flags & BLK_VIM_FINDS_LINES) != 0;
    bk_vim_options_usual(self);
    for (uint32_t index = 0; index < self->windows_max; index += 1) {
        self->buffers[index].document = NULL;
        self->windows[index].vim = self;
    }
    *vim = self;
    return BLK_OK;
}

void blk_vim_destroy(blk_vim *vim) {
    if (vim == NULL) return;
    BK_ASSERT(vim->size_bytes >= sizeof(*vim));
    for (uint32_t index = 0; index < vim->windows_max; index += 1) {
        if (vim->windows[index].buffer != NULL) {
            (void)blk_vim_window_close(vim, vim->windows[index].id);
        }
    }
    blk_pattern_destroy(vim->search.compiled);
    bk_app_memory_release(&vim->allocator, vim, vim->size_bytes);
}

/// An engine that was here before left its tags in the history of the document, and the cursor of
/// undo is found by them. Each change of that engine made the version go up, so the tags of this
/// one start after them, also if the last step is of the app.
static void module_tags_start(struct blk_vim *vim, const blk_document *document) {
    blk_document_info info = {.size = sizeof(info)};
    const blk_result known = blk_document_info_get(document, &info);
    BK_ASSERT(known == BLK_OK);
    uint32_t next = BLK_VIM_TAG_FIRST + (uint32_t)(info.version % (BLK_VIM_TAG_FIRST / 2U));
    for (uint32_t is_redo = 0; is_redo < 2; is_redo += 1) {
        uint32_t tag = 0;
        const blk_result found = blk_document_undo_tag(document, is_redo, &tag);
        if (found == BLK_OK && tag > next) next = tag;
    }
    if (vim->tag_next < next) vim->tag_next = next;
    BK_ASSERT(vim->tag_next >= BLK_VIM_TAG_FIRST);
}

/// The buffer of a document, or a new one. There is always a place, as there is a window for each.
static bk_vim_buffer *module_buffer(struct blk_vim *vim, blk_document *document) {
    bk_vim_buffer *free = NULL;
    BK_ASSERT(document != NULL);
    for (uint32_t index = 0; index < vim->windows_max; index += 1) {
        bk_vim_buffer *buffer = &vim->buffers[index];
        if (buffer->document == document) return buffer;
        if (buffer->document == NULL && free == NULL) free = buffer;
    }
    BK_ASSERT(free != NULL);
    bk_memory_zero(free, sizeof(*free));
    free->document = document;
    free->options = vim->buffer_options;
    free->version_emptied = UINT64_MAX;
    if (blk_text_end(blk_document_text(document)).byte == 0) bk_vim_lines_none_set(free);
    module_tags_start(vim, document);
    return free;
}

/// A window without anything of the one that was there before, but for its rooms.
static void module_window_clear(bk_vim_window *window) {
    const bk_vim_insert insert = {
        .raw = {.bytes = window->insert.raw.bytes, .room = window->insert.raw.room},
        .replaced_text = {.bytes = window->insert.replaced_text.bytes,
            .room = window->insert.replaced_text.room},
        .replaced = window->insert.replaced,
        .replaced_max = window->insert.replaced_max,
        .indent_row = BK_VIM_NOWHERE,
        .left_row = BK_VIM_NOWHERE,
        .indent_next = BK_VIM_NOWHERE};
    bk_vim_kept texts[] = {window->line.text, window->line.history_start, window->confirm.pattern,
        window->confirm.replacement, window->shown, window->message};
    for (uint32_t index = 0; index < sizeof(texts) / sizeof(texts[0]); index += 1) {
        texts[index].size = 0;
    }
    struct blk_vim *vim = window->vim;
    const uint32_t id = window->id;
    bk_memory_zero(window, sizeof(*window));
    window->vim = vim;
    window->id = id;
    window->insert = insert;
    window->line.text = texts[0];
    window->line.history_start = texts[1];
    window->confirm.pattern = texts[2];
    window->confirm.replacement = texts[3];
    window->shown = texts[4];
    window->message = texts[5];
    window->options = vim->window_options;
    window->change_next_cursor = BK_VIM_NOWHERE;
    window->change_mark = BK_VIM_NOWHERE;
    window->change_next_mark = BK_VIM_NOWHERE;
    window->wants_again = true;
    BK_ASSERT(window->insert.raw.room > 0);
    BK_ASSERT(window->buffer == NULL);
}

blk_result blk_vim_window_open(blk_vim *vim, blk_document *document, blk_editor *editor,
    blk_view *view, uint32_t *window_number) {
    BK_ASSERT(vim != NULL);
    BK_ASSERT(window_number != NULL);
    if (document == NULL || editor == NULL) return BLK_INVALID;
    if (blk_editor_document(editor) != document) return BLK_INVALID;
    if (view != NULL && blk_view_editor(view) != editor) return BLK_INVALID;
    bk_vim_window *window = NULL;
    for (uint32_t index = 0; index < vim->windows_max && window == NULL; index += 1) {
        if (vim->windows[index].buffer == NULL) window = &vim->windows[index];
    }
    if (window == NULL) return BLK_LIMIT_REACHED;
    module_window_clear(window);
    window->buffer = module_buffer(vim, document);
    window->buffer->windows += 1;
    window->change_at = window->buffer->changes_count;
    window->editor = editor;
    window->view = view;
    blk_editor_use_start(editor); // Until it closes, so neither may go before.
    if (view != NULL) blk_view_use_start(view);
    window->version = bk_vim_version(window);
    blk_selection main = {0};
    (void)blk_editor_selections(editor, &main, 1);
    window->selected_count = 1;
    window->selected_anchor = (uint32_t)main.cursor;
    window->selected_cursor = (uint32_t)main.cursor;
    window->cursor = (uint32_t)main.cursor;
    // Until the first jump, the place before is the first line, and it goes with it as any mark.
    bk_vim_mark_set(window, &window->jump_mark, 0);
    bk_vim_follow(window, (bk_vim_told){0});
    *window_number = window->id;
    return bk_vim_call_end(window);
}

blk_result blk_vim_window_close(blk_vim *vim, uint32_t window_number) {
    bk_vim_window *window = bk_vim_call_window(vim, window_number);
    if (window == NULL) return BLK_INVALID;
    if (vim->blocked.window == window->id) {
        vim->blocked = (bk_vim_blocked){0};
        vim->room.is_last_next = false;
    }
    if (vim->keys_window == window->id) {
        bk_vim_type_clear(vim);
        vim->frames_count = 0;
        vim->keys_window = 0;
        vim->waits_mapping = false;
    }
    if (vim->block_window == window->id) vim->block_window = 0;
    // Another window may have this number later.
    for (uint32_t index = 0; index < BK_VIM_ASKED; index += 1) {
        if (vim->asked[index].window == window->id) vim->asked[index] = (bk_vim_asked){0};
    }
    bk_vim_jumps_clear(window);
    bk_vim_follow_leave(window);
    bk_vim_buffer *buffer = window->buffer;
    if (buffer->windows == 1) bk_vim_far_leave(window);
    bk_vim_scratch_forget(&vim->scratch);
    BK_ASSERT(buffer->windows > 0);
    buffer->windows -= 1;
    if (buffer->windows == 0) {
        bk_vim_marks_clear(window);
        buffer->document = NULL;
    }
    window->buffer = NULL;
    blk_editor_use_end(window->editor);
    if (window->view != NULL) blk_view_use_end(window->view);
    BK_ASSERT(vim->keys_window != window->id);
    return BLK_OK;
}

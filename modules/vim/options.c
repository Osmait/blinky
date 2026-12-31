#define BLK_UNSTABLE
#include "vim/options.h"

#include "base/assert.h"
#include "base/memory.h"

#include "blinky_vim.h"
#include "vim/events.h"
#include "vim/kept.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define INDENT_MAX 65535U // The columns of one step, which Vim does not limit.
#define KEYWORDS_USUAL BK_VIM_TEXT("@,48-57,_,192-255")
#define FORMATS_KEPT BK_VIM_TEXT("awn2vbmMB1]p") // These do nothing here. `q` is of the app.
#define FORMATS_ALL BK_VIM_TEXT("tcroqlj/,awn2vbmMB1]p")

enum {
    OPTION_IGNORE_CASE,
    OPTION_SMART_CASE,
    OPTION_HIGHLIGHT,
    OPTION_SEARCH_TYPING,
    OPTION_WRAP_SCAN,
    OPTION_JAVASCRIPT,
    OPTION_MAGIC,
    OPTION_TIMEOUT,
    OPTION_TIMEOUT_MS,
    OPTION_INSERT_TIMEOUT_MS,
    OPTION_JOIN_SPACES,
    OPTION_START_OF_LINE,
    OPTION_NUMBER_FORMATS,
    OPTION_WHICH_WRAP,
    OPTION_CLIPBOARD,
    OPTION_MAP_DEPTH,
    OPTION_REPORT,
    OPTION_SHOW_COMMAND,
    OPTION_SHIFT_ROUND,
    OPTION_SMART_TAB,
    OPTION_UNDO_LEVELS,
    OPTION_SURROUND_STYLE,
    OPTION_TILDE_OPERATOR,
    OPTION_GLOBAL_DEFAULT,
    OPTION_SELECTION,
    OPTION_LEADER,
    OPTION_HISTORY,
    OPTION_SCROLL_OFF, // From here on, of a window.
    OPTION_NUMBERS,
    OPTION_RELATIVE_NUMBERS,
    OPTION_WRAP,
    OPTION_LIST,
    OPTION_CURSOR_LINE,
    OPTION_COLOR_COLUMN,
    OPTION_SIGN_COLUMN,
    OPTION_SCROLL,
    OPTION_TAB_SIZE, // From here on, of a buffer.
    OPTION_SHIFT_WIDTH,
    OPTION_SOFT_TAB,
    OPTION_EXPAND_TAB,
    OPTION_AUTO_INDENT,
    OPTION_SMART_INDENT,
    OPTION_KEYWORDS,
    OPTION_FILE_TYPE,
    OPTION_COMMENT,
    OPTION_TEXT_WIDTH,
    OPTION_FORMATS,
};

typedef struct options_known {
    char name[26];
    char short_name[4];
    uint8_t kind;
    bool is_drawn; // By the app, which is told when it changes.
} options_known;

static const options_known options_table[] = {
    [OPTION_IGNORE_CASE] = {"ignorecase", "ic", BK_VIM_OPTION_IS, false},
    [OPTION_SMART_CASE] = {"smartcase", "scs", BK_VIM_OPTION_IS, false},
    [OPTION_HIGHLIGHT] = {"hlsearch", "hls", BK_VIM_OPTION_IS, false},
    [OPTION_SEARCH_TYPING] = {"incsearch", "is", BK_VIM_OPTION_IS, false},
    [OPTION_WRAP_SCAN] = {"wrapscan", "ws", BK_VIM_OPTION_IS, false},
    [OPTION_JAVASCRIPT] = {"pcre", "", BK_VIM_OPTION_IS, false},
    [OPTION_MAGIC] = {"magic", "", BK_VIM_OPTION_IS, false},
    [OPTION_TIMEOUT] = {"timeout", "to", BK_VIM_OPTION_IS, false},
    [OPTION_TIMEOUT_MS] = {"timeoutlen", "tm", BK_VIM_OPTION_NUMBER, false},
    [OPTION_INSERT_TIMEOUT_MS] = {"insertModeEscKeysTimeout", "", BK_VIM_OPTION_NUMBER, false},
    [OPTION_JOIN_SPACES] = {"joinspaces", "js", BK_VIM_OPTION_IS, false},
    [OPTION_START_OF_LINE] = {"startofline", "sol", BK_VIM_OPTION_IS, false},
    [OPTION_NUMBER_FORMATS] = {"nrformats", "nf", BK_VIM_OPTION_TEXT, false},
    [OPTION_WHICH_WRAP] = {"whichwrap", "ww", BK_VIM_OPTION_TEXT, false},
    [OPTION_CLIPBOARD] = {"clipboard", "cb", BK_VIM_OPTION_TEXT, false},
    [OPTION_MAP_DEPTH] = {"maxmapdepth", "mmd", BK_VIM_OPTION_NUMBER, false},
    [OPTION_REPORT] = {"report", "", BK_VIM_OPTION_NUMBER, false},
    [OPTION_SHOW_COMMAND] = {"showcmd", "sc", BK_VIM_OPTION_IS, true},
    [OPTION_SHIFT_ROUND] = {"shiftround", "sr", BK_VIM_OPTION_IS, false},
    [OPTION_SMART_TAB] = {"smarttab", "sta", BK_VIM_OPTION_IS, false},
    [OPTION_UNDO_LEVELS] = {"undolevels", "ul", BK_VIM_OPTION_NUMBER, false},
    [OPTION_SURROUND_STYLE] = {"surroundstyle", "", BK_VIM_OPTION_TEXT, false},
    [OPTION_TILDE_OPERATOR] = {"tildeop", "top", BK_VIM_OPTION_IS, false},
    [OPTION_GLOBAL_DEFAULT] = {"gdefault", "gd", BK_VIM_OPTION_IS, false},
    [OPTION_SELECTION] = {"selection", "sel", BK_VIM_OPTION_TEXT, false},
    [OPTION_LEADER] = {"mapleader", "", BK_VIM_OPTION_TEXT, false},
    [OPTION_HISTORY] = {"history", "hi", BK_VIM_OPTION_NUMBER, false},
    [OPTION_SCROLL_OFF] = {"scrolloff", "so", BK_VIM_OPTION_NUMBER, false},
    [OPTION_NUMBERS] = {"number", "nu", BK_VIM_OPTION_IS, true},
    [OPTION_RELATIVE_NUMBERS] = {"relativenumber", "rnu", BK_VIM_OPTION_IS, true},
    [OPTION_WRAP] = {"wrap", "", BK_VIM_OPTION_IS, true},
    [OPTION_LIST] = {"list", "", BK_VIM_OPTION_IS, true},
    [OPTION_CURSOR_LINE] = {"cursorline", "cul", BK_VIM_OPTION_IS, true},
    [OPTION_COLOR_COLUMN] = {"colorcolumn", "cc", BK_VIM_OPTION_TEXT, true},
    [OPTION_SIGN_COLUMN] = {"signcolumn", "scl", BK_VIM_OPTION_TEXT, true},
    [OPTION_SCROLL] = {"scroll", "scr", BK_VIM_OPTION_NUMBER, false},
    [OPTION_TAB_SIZE] = {"tabstop", "ts", BK_VIM_OPTION_NUMBER, true},
    [OPTION_SHIFT_WIDTH] = {"shiftwidth", "sw", BK_VIM_OPTION_NUMBER, false},
    [OPTION_SOFT_TAB] = {"softtabstop", "sts", BK_VIM_OPTION_NUMBER, false},
    [OPTION_EXPAND_TAB] = {"expandtab", "et", BK_VIM_OPTION_IS, false},
    [OPTION_AUTO_INDENT] = {"autoindent", "ai", BK_VIM_OPTION_IS, false},
    [OPTION_SMART_INDENT] = {"smartindent", "si", BK_VIM_OPTION_IS, false},
    [OPTION_KEYWORDS] = {"iskeyword", "isk", BK_VIM_OPTION_TEXT, false},
    [OPTION_FILE_TYPE] = {"filetype", "ft", BK_VIM_OPTION_TEXT, true},
    [OPTION_COMMENT] = {"commentstring", "cms", BK_VIM_OPTION_TEXT, false},
    [OPTION_TEXT_WIDTH] = {"textwidth", "tw", BK_VIM_OPTION_NUMBER, false},
    [OPTION_FORMATS] = {"formatoptions", "fo", BK_VIM_OPTION_TEXT, false},
};
_Static_assert(
    sizeof(options_table) / sizeof(options_table[0]) == BK_VIM_OPTIONS_COUNT, "all of them");

/// The three groups that a value may be in: the ones of a window, or the ones for the next.
typedef struct options_place {
    bk_vim_options *all;
    bk_vim_window_options *window;
    bk_vim_buffer_options *buffer;
} options_place;

static bk_vim_options options_first(void) {
    const bk_vim_options first = {.wraps_scan = true,
        .magic = true,
        .has_timeout = true,
        .shows_command = true,
        .timeout_ms = 1000,
        .numbers = BK_VIM_NUMBER_BIN | BK_VIM_NUMBER_HEX,
        .wraps = BK_VIM_WRAP_BACKSPACE | BK_VIM_WRAP_SPACE,
        .map_depth_max = 1000,
        .report = 2,
        .undo_levels = 1000,
        .history = 50};
    BK_ASSERT(first.map_depth_max > 0);
    BK_ASSERT(first.magic);
    return first;
}

static bk_vim_buffer_options options_first_buffer(void) {
    const bk_vim_buffer_options first = {.tab_size = 8,
        .shift_width = 8,
        .indents = true,
        .indents_smartly = true,
        .formats = {'t', 'c', 'q', 'j'},
        .keywords = bk_vim_keywords_usual()};
    BK_ASSERT(first.tab_size > 0);
    BK_ASSERT(first.keywords_text[0] == 0);
    return first;
}

void bk_vim_options_usual(struct blk_vim *vim) {
    BK_ASSERT(vim != NULL);
    vim->options = options_first();
    vim->window_options = (bk_vim_window_options){.wraps = true};
    vim->buffer_options = options_first_buffer();
    BK_ASSERT(vim->options.map_depth_max > 0);
}

/// A name of the table, which ends with a zero.
static bk_vim_text options_name(const char *name) {
    uint32_t size = 0;
    BK_ASSERT(name != NULL);
    while (name[size] != 0) size += 1;
    BK_ASSERT(size < sizeof(options_table[0].name));
    return (bk_vim_text){.bytes = (const uint8_t *)name, .size = size};
}

/// A text of an option, which ends with a zero too.
static bk_vim_text options_text(const uint8_t *bytes, uint32_t room) {
    uint32_t size = 0;
    BK_ASSERT(room > 0);
    BK_ASSERT(bytes[room - 1U] == 0);
    while (bytes[size] != 0) size += 1;
    return (bk_vim_text){.bytes = bytes, .size = size};
}

bk_vim_option bk_vim_option_at(uint32_t place) {
    BK_ASSERT(place < BK_VIM_OPTIONS_COUNT);
    const options_known *known = &options_table[place];
    BK_ASSERT(known->name[0] != 0);
    return (bk_vim_option){
        .place = place, .kind = (bk_vim_option_kind)known->kind, .name = options_name(known->name)};
}

bool bk_vim_option_find(bk_vim_text name, bk_vim_option *option) {
    BK_ASSERT(name.bytes != NULL || name.size == 0);
    BK_ASSERT(option != NULL);
    if (name.size == 0) return false;
    for (uint32_t place = 0; place < BK_VIM_OPTIONS_COUNT; place += 1) {
        const options_known *known = &options_table[place];
        if (bk_vim_text_is(name, options_name(known->name)) ||
            bk_vim_text_is(name, options_name(known->short_name))) {
            *option = bk_vim_option_at(place);
            return true;
        }
    }
    return false;
}

static bool *options_is(const options_place *from, uint32_t place) {
    BK_ASSERT(options_table[place].kind == BK_VIM_OPTION_IS);
    switch (place) {
    case OPTION_IGNORE_CASE:
        return &from->all->ignores_case;
    case OPTION_SMART_CASE:
        return &from->all->smart_case;
    case OPTION_HIGHLIGHT:
        return &from->all->highlights;
    case OPTION_SEARCH_TYPING:
        return &from->all->searches_typing;
    case OPTION_WRAP_SCAN:
        return &from->all->wraps_scan;
    case OPTION_JAVASCRIPT:
        return &from->all->is_javascript;
    case OPTION_MAGIC:
        return &from->all->magic;
    case OPTION_TIMEOUT:
        return &from->all->has_timeout;
    case OPTION_JOIN_SPACES:
        return &from->all->joins_spaces;
    case OPTION_START_OF_LINE:
        return &from->all->starts_line;
    case OPTION_SHOW_COMMAND:
        return &from->all->shows_command;
    case OPTION_SHIFT_ROUND:
        return &from->all->shift_round;
    case OPTION_SMART_TAB:
        return &from->all->smart_tab;
    case OPTION_TILDE_OPERATOR:
        return &from->all->tilde_operator;
    case OPTION_GLOBAL_DEFAULT:
        return &from->all->global_default;
    case OPTION_NUMBERS:
        return &from->window->has_numbers;
    case OPTION_RELATIVE_NUMBERS:
        return &from->window->has_relative_numbers;
    case OPTION_WRAP:
        return &from->window->wraps;
    case OPTION_LIST:
        return &from->window->shows_blanks;
    case OPTION_CURSOR_LINE:
        return &from->window->shows_cursor_line;
    case OPTION_EXPAND_TAB:
        return &from->buffer->expands_tab;
    case OPTION_SMART_INDENT:
        return &from->buffer->indents_smartly;
    default:
        break;
    }
    BK_ASSERT(place == OPTION_AUTO_INDENT);
    return &from->buffer->indents;
}

/// The numbers without a sign: all of them but `'softtabstop'`.
static uint32_t *options_number(const options_place *from, uint32_t place) {
    BK_ASSERT(options_table[place].kind == BK_VIM_OPTION_NUMBER);
    switch (place) {
    case OPTION_TIMEOUT_MS:
        return &from->all->timeout_ms;
    case OPTION_INSERT_TIMEOUT_MS:
        return &from->all->insert_timeout_ms;
    case OPTION_MAP_DEPTH:
        return &from->all->map_depth_max;
    case OPTION_REPORT:
        return &from->all->report;
    case OPTION_UNDO_LEVELS:
        return &from->all->undo_levels;
    case OPTION_HISTORY:
        return &from->all->history;
    case OPTION_SCROLL_OFF:
        return &from->window->scroll_off;
    case OPTION_SCROLL:
        return &from->window->scroll;
    case OPTION_TAB_SIZE:
        return &from->buffer->tab_size;
    case OPTION_SHIFT_WIDTH:
        return &from->buffer->shift_width;
    default:
        break;
    }
    BK_ASSERT(place == OPTION_TEXT_WIDTH);
    return &from->buffer->text_width;
}

/// The items of a list with commas, each one a bit.
typedef struct options_item {
    char name[12];
    uint32_t bit;
} options_item;

static const options_item options_numbers[] = {{"bin", BK_VIM_NUMBER_BIN},
    {"octal", BK_VIM_NUMBER_OCTAL}, {"hex", BK_VIM_NUMBER_HEX}, {"alpha", BK_VIM_NUMBER_ALPHA},
    {"unsigned", BK_VIM_NUMBER_UNSIGNED}, {"blank", BK_VIM_NUMBER_BLANK}, {"", 0}};
static const options_item options_wraps[] = {{"b", BK_VIM_WRAP_BACKSPACE}, {"s", BK_VIM_WRAP_SPACE},
    {"h", BK_VIM_WRAP_H}, {"l", BK_VIM_WRAP_L}, {"<", BK_VIM_WRAP_LEFT}, {">", BK_VIM_WRAP_RIGHT},
    {"~", BK_VIM_WRAP_TILDE}, {"[", BK_VIM_WRAP_INSERT_LEFT}, {"]", BK_VIM_WRAP_INSERT_RIGHT},
    {"", 0}};
static const options_item options_clipboards[] = {
    {"unnamed", BK_VIM_CLIPBOARD_STAR}, {"unnamedplus", BK_VIM_CLIPBOARD_PLUS}, {"", 0}};

/// The list of an option and where its bits are, or NULL.
static const options_item *options_list(
    const options_place *from, uint32_t place, uint32_t **bits) {
    BK_ASSERT(place < BK_VIM_OPTIONS_COUNT);
    BK_ASSERT(from->all != NULL);
    if (place == OPTION_NUMBER_FORMATS) {
        *bits = &from->all->numbers;
        return options_numbers;
    }
    if (place == OPTION_WHICH_WRAP) {
        *bits = &from->all->wraps;
        return options_wraps;
    }
    if (place == OPTION_CLIPBOARD) {
        *bits = &from->all->clipboard;
        return options_clipboards;
    }
    return NULL;
}

static bk_vim_text options_list_write(
    bk_vim_scratch *scratch, const options_item *items, uint32_t bits) {
    bk_vim_build build = bk_vim_build_open(scratch);
    BK_ASSERT(items[0].name[0] != 0);
    for (uint32_t index = 0; items[index].name[0] != 0; index += 1) {
        if ((bits & items[index].bit) == 0) continue;
        if (build.size > 0) bk_vim_build_letter(&build, ',');
        bk_vim_build_add(&build, options_name(items[index].name));
    }
    BK_ASSERT(bits != 0 || build.size == 0);
    return bk_vim_build_text(&build);
}

/// False if one of the items is not known.
static bool options_list_read(const options_item *items, bk_vim_text value, uint32_t *bits) {
    uint32_t found = 0;
    uint32_t at = 0;
    BK_ASSERT(items[0].name[0] != 0);
    while (at < value.size) {
        const uint32_t end = bk_vim_text_find(value, at, ',');
        const bk_vim_text name = bk_vim_text_part(value, at, end);
        uint32_t index = 0;
        while (
            items[index].name[0] != 0 && !bk_vim_text_is(name, options_name(items[index].name))) {
            index += 1;
        }
        if (name.size > 0 && items[index].name[0] == 0) return false;
        found |= items[index].bit;
        at = end + 1U;
    }
    *bits = found;
    BK_ASSERT(at >= value.size);
    return true;
}

/// The options that are a text as it is, or NULL.
static uint8_t *options_bytes(const options_place *from, uint32_t place, uint32_t *room) {
    BK_ASSERT(place < BK_VIM_OPTIONS_COUNT);
    *room = BK_VIM_NAME_BYTES;
    if (place == OPTION_LEADER) return from->all->leader;
    if (place == OPTION_COLOR_COLUMN) return from->window->color_column;
    if (place == OPTION_SIGN_COLUMN) return from->window->sign_column;
    if (place == OPTION_FILE_TYPE) return from->buffer->file_type;
    if (place == OPTION_COMMENT) return from->buffer->comment;
    if (place == OPTION_FORMATS) return from->buffer->formats;
    *room = sizeof(from->buffer->keywords_text);
    BK_ASSERT(*room > BK_VIM_NAME_BYTES);
    return place == OPTION_KEYWORDS ? from->buffer->keywords_text : NULL;
}

static bk_vim_text options_value(
    bk_vim_scratch *scratch, const options_place *from, uint32_t place) {
    const uint32_t kind = options_table[place].kind;
    bk_vim_build build = bk_vim_build_open(scratch);
    BK_ASSERT(kind <= BK_VIM_OPTION_TEXT);
    if (kind == BK_VIM_OPTION_IS) {
        return *options_is(from, place) ? BK_VIM_TEXT("1") : BK_VIM_TEXT("0");
    }
    if (place == OPTION_SOFT_TAB) {
        const int64_t value = from->buffer->soft_tab;
        if (value < 0) bk_vim_build_letter(&build, '-');
        bk_vim_build_number(&build, (uint64_t)(value < 0 ? -value : value), 10);
        return bk_vim_build_text(&build);
    }
    if (kind == BK_VIM_OPTION_NUMBER) {
        uint32_t value = *options_number(from, place);
        if (place == OPTION_INSERT_TIMEOUT_MS && value == 0) value = from->all->timeout_ms;
        bk_vim_build_number(&build, value, 10);
        return bk_vim_build_text(&build);
    }
    if (place == OPTION_SURROUND_STYLE) {
        return from->all->surround_vim ? BK_VIM_TEXT("vim") : BK_VIM_TEXT("atomis");
    }
    if (place == OPTION_SELECTION) {
        return from->all->selects_exclusive ? BK_VIM_TEXT("exclusive") : BK_VIM_TEXT("inclusive");
    }
    uint32_t *bits = NULL;
    const options_item *items = options_list(from, place, &bits);
    if (items != NULL) return options_list_write(scratch, items, *bits);
    uint32_t room = 0;
    const uint8_t *bytes = options_bytes(from, place, &room);
    BK_ASSERT(bytes != NULL);
    if (place == OPTION_KEYWORDS && bytes[0] == 0) return KEYWORDS_USUAL;
    return options_text(bytes, room);
}

static options_place options_of(bk_vim_window *window, bk_vim_option_scope scope) {
    struct blk_vim *vim = window->vim;
    const bool is_global = scope == BK_VIM_SCOPE_GLOBAL;
    BK_ASSERT(vim != NULL);
    BK_ASSERT(window->buffer != NULL);
    return (options_place){.all = &vim->options,
        .window = is_global ? &vim->window_options : &window->options,
        .buffer = is_global ? &vim->buffer_options : &window->buffer->options};
}

bk_vim_text bk_vim_option_value(
    bk_vim_window *window, const bk_vim_option *option, bk_vim_option_scope scope) {
    const options_place from = options_of(window, scope);
    BK_ASSERT(option->place < BK_VIM_OPTIONS_COUNT);
    BK_ASSERT(from.all != NULL);
    return options_value(&window->vim->scratch, &from, option->place);
}

bk_vim_text bk_vim_option_first(bk_vim_window *window, const bk_vim_option *option) {
    bk_vim_options all = options_first();
    bk_vim_window_options own = {.wraps = true};
    bk_vim_buffer_options buffer = options_first_buffer();
    const options_place from = {.all = &all, .window = &own, .buffer = &buffer};
    BK_ASSERT(option->place < BK_VIM_OPTIONS_COUNT);
    if (option->place == OPTION_INSERT_TIMEOUT_MS) return BK_VIM_TEXT("0");
    const bk_vim_text value = options_value(&window->vim->scratch, &from, option->place);
    BK_ASSERT(value.bytes != NULL || value.size == 0);
    return bk_vim_text_keep(&window->vim->scratch, value);
}

bool bk_vim_option_read(struct blk_vim *vim, const bk_vim_window *window, bk_vim_text name) {
    bk_vim_option option = {0};
    BK_ASSERT(vim != NULL);
    BK_ASSERT(name.size > 0);
    vim->option_value.size = 0;
    if (!bk_vim_option_find(name, &option)) return false;
    options_place from = {
        .all = &vim->options, .window = &vim->window_options, .buffer = &vim->buffer_options};
    if (window != NULL) {
        from.window = &vim->windows[window->id - 1U].options;
        from.buffer = &window->buffer->options;
    }
    return bk_vim_kept_set(&vim->option_value, options_value(&vim->scratch, &from, option.place));
}

bool bk_vim_option_is_local(const bk_vim_option *option) {
    BK_ASSERT(option->place < BK_VIM_OPTIONS_COUNT);
    BK_ASSERT(option->name.size > 0);
    return option->place >= OPTION_SCROLL_OFF;
}

bool bk_vim_option_is_measured(const bk_vim_option *option) {
    const uint32_t place = option->place;
    BK_ASSERT(place < BK_VIM_OPTIONS_COUNT);
    BK_ASSERT(option->name.size > 0);
    return place == OPTION_NUMBERS || place == OPTION_RELATIVE_NUMBERS || place == OPTION_WRAP ||
           place == OPTION_LIST || place == OPTION_SIGN_COLUMN || place == OPTION_TAB_SIZE;
}

bool bk_vim_option_is_letters(const bk_vim_option *option) {
    BK_ASSERT(option->place < BK_VIM_OPTIONS_COUNT);
    BK_ASSERT(option->name.size > 0);
    return option->place == OPTION_FORMATS;
}

bool bk_vim_option_formats(const bk_vim_window *window, char letter) {
    const uint8_t *formats = window->buffer->options.formats;
    BK_ASSERT(letter != 0);
    BK_ASSERT(formats[BK_VIM_NAME_BYTES - 1U] == 0);
    for (uint32_t at = 0; formats[at] != 0; at += 1) {
        if (formats[at] == (uint8_t)letter) return true;
    }
    return false;
}

bool bk_vim_option_is_idle(const bk_vim_window *window, const bk_vim_option *option) {
    const bk_vim_options *all = &window->vim->options;
    BK_ASSERT(option->place < BK_VIM_OPTIONS_COUNT);
    BK_ASSERT(window->buffer != NULL);
    switch (option->place) {
    case OPTION_FORMATS:
        for (uint32_t at = 0; at < FORMATS_KEPT.size; at += 1) {
            if (bk_vim_option_formats(window, (char)FORMATS_KEPT.bytes[at])) return true;
        }
        return false;
    case OPTION_UNDO_LEVELS:
        return all->undo_levels != options_first().undo_levels;
    case OPTION_SELECTION:
        return all->selects_exclusive;
    case OPTION_NUMBER_FORMATS:
        return (all->numbers & (BK_VIM_NUMBER_UNSIGNED | BK_VIM_NUMBER_BLANK)) != 0;
    default:
        return false;
    }
}

static bool options_fail(
    bk_vim_window *window, bk_vim_text error, uint32_t place, bk_vim_text value) {
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    BK_ASSERT(place < BK_VIM_OPTIONS_COUNT);
    bk_vim_build_add(&build, options_name(options_table[place].name));
    bk_vim_build_letter(&build, '=');
    bk_vim_build_add(&build, value);
    bk_vim_fail(window, error, bk_vim_build_text(&build));
    BK_ASSERT(window->message_level == BK_VIM_FAILS);
    return false;
}

static bool options_refuse(bk_vim_window *window, uint32_t place, bk_vim_text value) {
    BK_ASSERT(place < BK_VIM_OPTIONS_COUNT);
    BK_ASSERT(value.bytes != NULL || value.size == 0);
    return options_fail(window, BK_VIM_TEXT("E474: Invalid argument: "), place, value);
}

/// The largest number that an option takes.
static uint32_t options_most(uint32_t place) {
    BK_ASSERT(place < BK_VIM_OPTIONS_COUNT);
    BK_ASSERT(options_table[place].kind == BK_VIM_OPTION_NUMBER);
    if (place == OPTION_TAB_SIZE) return BK_VIM_TAB_SIZE_MAX;
    return place == OPTION_SHIFT_WIDTH || place == OPTION_SOFT_TAB ? INDENT_MAX : UINT32_MAX;
}

static bool options_write_number(
    bk_vim_window *window, const options_place *to, uint32_t place, bk_vim_text value) {
    const bool is_soft = place == OPTION_SOFT_TAB;
    const bool is_less = value.size > 0 && value.bytes[0] == '-';
    uint32_t at = is_less ? 1U : 0U;
    const uint32_t number = bk_vim_number_read(value, &at);
    if (number == BK_VIM_NOWHERE || at < value.size) {
        bk_vim_fail(window, BK_VIM_TEXT("E521: Number required after =: "), value);
        return false;
    }
    if ((is_less && number > 0 && !is_soft) || (place == OPTION_TAB_SIZE && number == 0)) {
        return options_fail(window, BK_VIM_TEXT("E487: Argument must be positive: "), place, value);
    }
    if (number > options_most(place)) return options_refuse(window, place, value);
    if (is_soft) {
        to->buffer->soft_tab = is_less ? -(int32_t)number : (int32_t)number;
    } else {
        *options_number(to, place) = number;
    }
    BK_ASSERT(to->buffer->tab_size > 0);
    BK_ASSERT(to->buffer->shift_width <= INDENT_MAX);
    return true;
}

/// The letters of `'formatoptions'`, each one where it is the last time. False if one is none.
static bool options_letters(
    bk_vim_window *window, uint32_t place, bk_vim_text value, bk_vim_text *letters) {
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    BK_ASSERT(place == OPTION_FORMATS);
    for (uint32_t at = 0; at < value.size; at += 1) {
        const uint8_t letter = value.bytes[at];
        if (bk_vim_text_find(FORMATS_ALL, 0, letter) == FORMATS_ALL.size) {
            bk_vim_build error = bk_vim_build_open(&window->vim->scratch);
            bk_vim_build_add(&error, BK_VIM_TEXT("E539: Illegal character <"));
            bk_vim_build_add(&error, bk_vim_text_part(value, at, bk_vim_step_after(value, at)));
            bk_vim_build_add(&error, BK_VIM_TEXT(">: "));
            return options_fail(window, bk_vim_build_text(&error), place, value);
        }
        if (bk_vim_text_find(value, at + 1U, letter) == value.size) {
            bk_vim_build_letter(&build, letter);
        }
    }
    *letters = bk_vim_build_text(&build);
    BK_ASSERT(letters->size < BK_VIM_NAME_BYTES);
    return true;
}

static bool options_write_text(
    bk_vim_window *window, const options_place *to, uint32_t place, bk_vim_text value) {
    uint32_t *bits = NULL;
    BK_ASSERT(options_table[place].kind == BK_VIM_OPTION_TEXT);
    if (place == OPTION_SURROUND_STYLE) {
        const bool is_vim = bk_vim_text_is(value, BK_VIM_TEXT("vim"));
        if (!is_vim && !bk_vim_text_is(value, BK_VIM_TEXT("atomis"))) {
            return options_refuse(window, place, value);
        }
        to->all->surround_vim = is_vim;
        return true;
    }
    if (place == OPTION_SELECTION) {
        const bool is_exclusive = bk_vim_text_is(value, BK_VIM_TEXT("exclusive"));
        if (!is_exclusive && !bk_vim_text_is(value, BK_VIM_TEXT("inclusive")) &&
            !bk_vim_text_is(value, BK_VIM_TEXT("old"))) {
            return options_refuse(window, place, value);
        }
        to->all->selects_exclusive = is_exclusive;
        return true;
    }
    const options_item *items = options_list(to, place, &bits);
    if (items != NULL) {
        return options_list_read(items, value, bits) || options_refuse(window, place, value);
    }
    if (place == OPTION_FORMATS && !options_letters(window, place, value, &value)) return false;
    uint32_t room = 0;
    uint8_t *bytes = options_bytes(to, place, &room);
    BK_ASSERT(bytes != NULL);
    if (value.size >= room || bk_vim_text_find(value, 0, 0) < value.size) {
        return options_refuse(window, place, value);
    }
    if (place == OPTION_KEYWORDS && !bk_vim_keywords_read(&to->buffer->keywords, value)) {
        return options_refuse(window, place, value);
    }
    const bk_vim_text own = bk_vim_text_keep(&window->vim->scratch, value);
    bk_memory_zero(bytes, room);
    if (own.size > 0) bk_memory_copy(bytes, own.bytes, own.size);
    return true;
}

static bool options_write(
    bk_vim_window *window, const options_place *to, uint32_t place, bk_vim_text value) {
    const uint32_t kind = options_table[place].kind;
    BK_ASSERT(place < BK_VIM_OPTIONS_COUNT);
    BK_ASSERT(kind <= BK_VIM_OPTION_TEXT);
    if (kind == BK_VIM_OPTION_NUMBER) return options_write_number(window, to, place, value);
    if (kind == BK_VIM_OPTION_TEXT) return options_write_text(window, to, place, value);
    *options_is(to, place) = bk_vim_text_is(value, BK_VIM_TEXT("1"));
    return true;
}

bool bk_vim_option_write(bk_vim_window *window, const bk_vim_option *option, bk_vim_text value,
    bk_vim_option_scope scope) {
    struct blk_vim *vim = window->vim;
    const uint32_t place = option->place;
    BK_ASSERT(place < BK_VIM_OPTIONS_COUNT);
    if (scope != BK_VIM_SCOPE_GLOBAL) {
        const options_place to = options_of(window, BK_VIM_SCOPE_LOCAL);
        if (!options_write(window, &to, place, value)) return false;
    }
    if (scope != BK_VIM_SCOPE_LOCAL) {
        const options_place to = options_of(window, BK_VIM_SCOPE_GLOBAL);
        if (!options_write(window, &to, place, value)) return false;
    }
    bk_vim_event event = {.kind = BLK_VIM_EVENT_SEARCH, .window = window->id, .count = 1};
    if (place == OPTION_HIGHLIGHT) {
        if (vim->options.highlights) vim->search.is_shown = true;
        (void)bk_vim_event_add(vim, &event, (bk_vim_text){0}, (bk_vim_text){0});
    }
    if (options_table[place].is_drawn && scope != BK_VIM_SCOPE_GLOBAL) {
        event.kind = BLK_VIM_EVENT_OPTION;
        (void)bk_vim_event_add(
            vim, &event, option->name, bk_vim_option_value(window, option, BK_VIM_SCOPE_LOCAL));
    }
    BK_ASSERT(window->buffer->options.tab_size > 0);
    return true;
}

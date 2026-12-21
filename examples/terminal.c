// A code editor in a terminal, in one file, with only `blinky.h`: what an app does with Blinky.
//
//     blinky_terminal FILE
//
// Ctrl+S saves and Ctrl+Q quits. The keys of the editor are the usual ones: the arrows with Shift
// select, with Ctrl they go by words, Alt+Up and Alt+Down move lines, Ctrl+Alt+Up and Ctrl+Alt+Down
// add cursors, and Alt with the mouse adds one too. Ctrl+Z, Ctrl+Y, Ctrl+A, Ctrl+C, Ctrl+X, Ctrl+V,
// Ctrl+K deletes lines, Ctrl+L selects them, Ctrl+J joins them, Ctrl+/ comments them, Ctrl+U goes
// back to the cursors before, Ctrl+D adds the next match of the selection or of the word, and
// Escape leaves one cursor.
//
// Lines do not wrap: the view goes sideways. Without a terminal it reads the keys from its input
// and draws nothing, which is how its test drives it.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_grammars.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>

#define CURSORS_MAX 1024U
#define GRAMMARS_MAX 128U
#define TOKENS_MAX 1024U
#define TYPES_MAX 65536U
#define TAB_SIZE 4U
#define COLOUR_LINES_WAITED 100000U // That a key may colour before it goes on without tokens.
#define GUTTER 7U                   // The number of a line, and a space.
#define GUTTER_BYTES 24U
#define INPUT_BYTES 65536U

// Memory -----------------------------------------------------------------------------------------

static void *memory_take(void *context, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    const uint64_t rounded = (size_bytes + alignment_bytes - 1U) / alignment_bytes *
                             alignment_bytes;
    return aligned_alloc((size_t)alignment_bytes, (size_t)rounded);
}

static void memory_give(
    void *context, void *memory, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    (void)size_bytes;
    (void)alignment_bytes;
    free(memory);
}

static const blk_allocator allocator = {.allocate = memory_take, .release = memory_give};

static void *grow(void *memory, uint64_t size_bytes) {
    void *grown = realloc(memory, (size_t)size_bytes);
    if (grown == NULL) {
        (void)fprintf(stderr, "blinky_terminal: out of memory\n");
        exit(1);
    }
    return grown;
}

// Bytes that grow, for the screen, a line and the clipboard.
typedef struct bytes {
    uint8_t *data;
    uint64_t count;
    uint64_t max;
} bytes;

static void bytes_put(bytes *to, const void *data, uint64_t count) {
    if (to->count + count > to->max) {
        to->max = (to->count + count) * 2U + 64U;
        to->data = grow(to->data, to->max);
    }
    if (count > 0) memcpy(&to->data[to->count], data, (size_t)count);
    to->count += count;
}

static void bytes_text(bytes *to, const char *text) {
    bytes_put(to, text, strlen(text));
}

static void bytes_number(bytes *to, uint64_t number) {
    char digits[24];
    const int count = snprintf(digits, sizeof(digits), "%llu", (unsigned long long)number);
    bytes_put(to, digits, (uint64_t)count);
}

// The editor -------------------------------------------------------------------------------------

typedef struct app {
    const char *path;
    blk_document *document;
    blk_editor *editor;
    blk_languages *languages;
    blk_lexer *lexer;
    blk_document_colours *colours; // That the commands read. NULL without a language.
    uint32_t language;             // BLK_LANGUAGE_UNKNOWN for none.
    uint32_t saved_content;
    // The state before each line, good up to `states_good`.
    uint32_t *states;
    uint64_t states_max;
    uint64_t states_good;
    uint8_t type_colours[TYPES_MAX]; // One of `colours`, plus one. Zero is not known yet.
    blk_selection selections[CURSORS_MAX];
    uint32_t selections_count;
    // The view.
    bool is_terminal;
    uint32_t rows;
    uint32_t columns;
    uint64_t top;  // The first line on the screen.
    uint64_t left; // The first column.
    bytes screen;
    bytes line;
    char message[128];
    // The clipboard of the app: one piece for each cursor that copied.
    bytes clipboard;
    uint64_t pieces_end[CURSORS_MAX];
    uint32_t pieces_count;
    bool clipboard_is_lines;
    bool is_quitting;
    bool quit_asked;
    bool is_dragging;
    // Keys that came in two reads, and a paste that goes on.
    uint8_t input[INPUT_BYTES];
    uint64_t input_count;
    bool is_pasting;
    bytes paste;
} app;

static const blk_text *app_text(const app *self) {
    return blk_document_text(self->document);
}

static uint64_t line_count(const app *self) {
    return blk_text_end(app_text(self)).line + 1U;
}

static uint64_t line_of(const app *self, uint64_t byte) {
    blk_place place;
    if (blk_text_place(app_text(self), byte, &place) != BLK_OK) return 0;
    return place.line;
}

static void line_range(const app *self, uint64_t line, uint64_t *start, uint64_t *end) {
    if (blk_text_line(app_text(self), line, start, end) != BLK_OK) *start = *end = 0;
}

// Reads a whole line into `self->line`.
static void line_read(app *self, uint64_t line) {
    uint64_t start = 0;
    uint64_t end = 0;
    line_range(self, line, &start, &end);
    self->line.count = 0;
    while (start < end) {
        const uint8_t *letters = NULL;
        uint64_t count = 0;
        if (blk_text_chunk(app_text(self), start, &letters, &count) != BLK_OK || count == 0) break;
        if (count > end - start) count = end - start;
        bytes_put(&self->line, letters, count);
        start += count;
    }
}

static void selections_read(app *self) {
    self->selections_count = blk_editor_selections(self->editor, self->selections, CURSORS_MAX);
    if (self->selections_count > CURSORS_MAX) self->selections_count = CURSORS_MAX;
}

static uint64_t selections_first_line(app *self) {
    uint64_t first = UINT64_MAX;
    for (uint32_t index = 0; index < self->selections_count; index += 1) {
        const blk_selection *one = &self->selections[index];
        const uint64_t start = one->anchor < one->cursor ? one->anchor : one->cursor;
        const uint64_t line = line_of(self, start);
        if (line < first) first = line;
    }
    return first;
}

static uint32_t content_now(const app *self) {
    blk_document_info info = {.size = sizeof(info)};
    (void)blk_document_info_get(self->document, &info);
    return info.content;
}

// Runs a command. The lines from the first one of a cursor, before or after, need colours again.
static blk_result run(app *self, const blk_editor_command *command) {
    selections_read(self);
    uint64_t first = selections_first_line(self);
    const uint32_t content = content_now(self);
    blk_editor_answer answer = {.size = sizeof(answer)};
    blk_result result = blk_editor_do(self->editor, command, &answer);
    if (result == BLK_NEEDS_TOKENS) {
        // The line colours go on, as far as a key may wait, and else the key goes on without them.
        // A sequence that stays open, as a paste with its indentation, goes on from where it is.
        blk_editor_command again = *command;
        if (answer.is_open == 1U) {
            again = (blk_editor_command){.size = sizeof(again), .kind = BLK_DO_SEQUENCE_CONTINUE};
        }
        if (blk_document_colours_run(self->colours, COLOUR_LINES_WAITED) == 0) {
            again.flags |= BLK_HOW_WITHOUT_TOKENS;
        }
        answer = (blk_editor_answer){.size = sizeof(answer)};
        result = blk_editor_do(self->editor, &again, &answer);
        if (result == BLK_NEEDS_TOKENS) {
            again.flags |= BLK_HOW_WITHOUT_TOKENS;
            result = blk_editor_do(self->editor, &again, &answer);
        }
    }
    if (result == BLK_LIMIT_REACHED && answer.missing_bytes > 0) {
        if (blk_document_reserve(self->document, answer.missing_bytes * 2U) == BLK_OK) {
            answer = (blk_editor_answer){.size = sizeof(answer)};
            result = blk_editor_do(self->editor, command, &answer);
        }
    }
    if (result == BLK_LIMIT_REACHED)
        (void)snprintf(self->message, sizeof(self->message), "Too much");
    selections_read(self);
    const uint64_t after = selections_first_line(self);
    if (after < first) first = after;
    if (content_now(self) != content) {
        // A line that changed may change the state at the end of the one before it.
        const uint64_t from = first > 0 ? first - 1U : 0;
        if (from < self->states_good) self->states_good = from;
        self->quit_asked = false;
    }
    return result;
}

static void run_kind(app *self, uint32_t kind, uint32_t flags) {
    const blk_editor_command command = {.size = sizeof(command), .kind = kind, .flags = flags};
    (void)run(self, &command);
}

static void run_way(app *self, uint32_t kind, uint32_t flags, uint32_t way) {
    const blk_editor_command command = {
        .size = sizeof(command), .kind = kind, .flags = flags, .way = way};
    (void)run(self, &command);
}

static void run_text(app *self, uint32_t kind, uint32_t flags, const uint8_t *text, uint64_t size) {
    const blk_editor_command command = {
        .size = sizeof(command), .kind = kind, .flags = flags, .text = text, .text_bytes = size};
    (void)run(self, &command);
}

// Colours ----------------------------------------------------------------------------------------

// Catppuccin Mocha, by the start of the name of a type, the longest first.
typedef struct colour {
    const char *start;
    const char *ansi;
} colour;

static const colour colours[] = {
    {"comment", "38;2;108;112;134"},
    {"string.escape", "38;2;245;194;231"},
    {"string", "38;2;166;227;161"},
    {"keyword", "38;2;203;166;247"},
    {"number", "38;2;250;179;135"},
    {"constant", "38;2;250;179;135"},
    {"type", "38;2;249;226;175"},
    {"regexp", "38;2;245;194;231"},
    {"annotation", "38;2;249;226;175"},
    {"tag", "38;2;137;180;250"},
    {"attribute.name", "38;2;148;226;213"},
    {"attribute.value", "38;2;166;227;161"},
    {"metatag", "38;2;242;205;205"},
    {"variable", "38;2;242;205;205"},
    {"delimiter", "38;2;147;153;178"},
    {"operator", "38;2;137;220;235"},
    {"predefined", "38;2;137;180;250"},
    {"invalid", "38;2;243;139;168"},
};
#define COLOURS_COUNT (sizeof(colours) / sizeof(colours[0]))
#define TEXT_COLOUR "38;2;205;214;244"

// The one of `colours` whose start is the longest start of the name of a type, plus one, or past
// the end for none.
static uint8_t colour_find(const uint8_t *name, uint64_t name_bytes) {
    uint8_t found = COLOURS_COUNT + 1U;
    uint64_t found_bytes = 0;
    for (uint32_t index = 0; index < COLOURS_COUNT; index += 1) {
        const size_t size = strlen(colours[index].start);
        const bool is_start = size <= name_bytes && memcmp(name, colours[index].start, size) == 0;
        if (is_start && size > found_bytes) {
            found = (uint8_t)(index + 1U);
            found_bytes = size;
        }
    }
    return found;
}

static const char *colour_of(app *self, uint32_t type) {
    if (type >= TYPES_MAX) return TEXT_COLOUR;
    if (self->type_colours[type] == 0) {
        const uint8_t *name = NULL;
        uint64_t name_bytes = 0;
        const bool has_name = blk_lexer_type(self->lexer, type, &name, &name_bytes) == BLK_OK;
        self->type_colours[type] = has_name ? colour_find(name, name_bytes) : COLOURS_COUNT + 1U;
    }
    const uint8_t index = self->type_colours[type];
    return index <= COLOURS_COUNT ? colours[index - 1U].ansi : TEXT_COLOUR;
}

// Colours the line in `self->line`, from `state`, and answers the state after it.
static uint32_t line_colour(app *self, uint32_t state, blk_token *tokens, uint32_t *count) {
    blk_line_colours line = {.size = sizeof(line),
        .state = state,
        .text_bytes = self->line.count,
        .text = self->line.data,
        .tokens = tokens,
        .tokens_max = TOKENS_MAX};
    if (blk_lexer_line(self->lexer, &line) != BLK_OK) {
        // No room for more states: the lexer starts again, and so do the lines.
        blk_lexer_clear(self->lexer);
        memset(self->type_colours, 0, sizeof(self->type_colours));
        self->states_good = 0;
        (void)blk_lexer_start(self->lexer, self->language, &self->states[0]);
        *count = 0;
        return state;
    }
    *count = line.tokens_count;
    return line.state;
}

// The state before a line, colouring the ones above it that changed.
static uint32_t state_before(app *self, uint64_t line) {
    if (line + 2U > self->states_max) {
        self->states_max = (line + 2U) * 2U;
        self->states = grow(self->states, self->states_max * sizeof(uint32_t));
    }
    static blk_token tokens[TOKENS_MAX];
    for (uint32_t tries = 0; self->states_good < line && tries < 2U;) {
        const uint64_t at = self->states_good;
        line_read(self, at);
        uint32_t count = 0;
        const uint32_t after = line_colour(self, self->states[at], tokens, &count);
        if (self->states_good != at) {
            tries += 1U;
            continue;
        }
        self->states[at + 1U] = after;
        self->states_good = at + 1U;
    }
    return self->states[line < self->states_good ? line : self->states_good];
}

// Drawing ----------------------------------------------------------------------------------------

static void screen_size(app *self) {
    struct winsize size;
    if (self->is_terminal && ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 && size.ws_row > 2U) {
        self->rows = size.ws_row;
        self->columns = size.ws_col;
    } else {
        self->rows = 24;
        self->columns = 80;
    }
}

// The column on the screen after a letter of a line.
static uint64_t column_after(uint64_t column, uint8_t letter) {
    if (letter == '\t') return (column / TAB_SIZE + 1U) * TAB_SIZE;
    if ((letter & 0xC0U) == 0x80U) return column; // Inside of a letter.
    return column + 1U;
}

static uint64_t column_of(app *self, uint64_t byte) {
    const uint64_t line = line_of(self, byte);
    uint64_t start = 0;
    uint64_t end = 0;
    line_range(self, line, &start, &end);
    line_read(self, line);
    uint64_t column = 0;
    for (uint64_t at = 0; at < byte - start && at < self->line.count; at += 1) {
        column = column_after(column, self->line.data[at]);
    }
    return column;
}

// The place of a column of a line on the screen.
static uint64_t place_of(app *self, uint64_t line, uint64_t wanted) {
    if (line >= line_count(self)) return blk_text_end(app_text(self)).byte;
    uint64_t start = 0;
    uint64_t end = 0;
    line_range(self, line, &start, &end);
    line_read(self, line);
    uint64_t column = 0;
    uint64_t at = 0;
    while (at < self->line.count) {
        const uint64_t next = column_after(column, self->line.data[at]);
        if (next > wanted && (self->line.data[at] & 0xC0U) != 0x80U) break;
        column = next;
        at += 1;
    }
    while (at < self->line.count && (self->line.data[at] & 0xC0U) == 0x80U) at += 1;
    return start + at;
}

static void view_follow(app *self) {
    const uint64_t cursor = self->selections[0].cursor;
    const uint64_t line = line_of(self, cursor);
    const uint64_t height = self->rows - 1U;
    if (line < self->top) self->top = line;
    if (line >= self->top + height) self->top = line - height + 1U;
    const uint64_t column = column_of(self, cursor);
    const uint64_t width = self->columns > GUTTER + 1U ? self->columns - GUTTER : 1U;
    if (column < self->left) self->left = column;
    if (column >= self->left + width) self->left = column - width + 1U;
}

// Whether a byte is selected, and whether a cursor other than the first is on it.
static void marks_of(const app *self, uint64_t byte, bool *is_selected, bool *is_cursor) {
    *is_selected = false;
    *is_cursor = false;
    for (uint32_t index = 0; index < self->selections_count; index += 1) {
        const blk_selection *one = &self->selections[index];
        const uint64_t start = one->anchor < one->cursor ? one->anchor : one->cursor;
        const uint64_t end = one->anchor < one->cursor ? one->cursor : one->anchor;
        if (start <= byte && byte < end) *is_selected = true;
        if (index > 0 && one->cursor == byte) *is_cursor = true;
    }
}

static void draw_style(app *self, const char *ansi, bool is_selected, bool is_cursor) {
    bytes_text(&self->screen, "\x1b[0;");
    bytes_text(&self->screen, ansi);
    if (is_selected) bytes_text(&self->screen, ";48;2;69;71;90");
    if (is_cursor) bytes_text(&self->screen, ";7");
    bytes_text(&self->screen, "m");
}

static void draw_line(app *self, uint64_t line) {
    static blk_token tokens[TOKENS_MAX];
    uint32_t count = 0;
    uint64_t start = 0;
    uint64_t end = 0;
    if (self->lexer != NULL && self->language != BLK_LANGUAGE_UNKNOWN) {
        const uint32_t state = state_before(self, line);
        line_read(self, line);
        (void)line_colour(self, state, tokens, &count);
    } else {
        line_read(self, line);
    }
    line_range(self, line, &start, &end);
    uint64_t column = 0;
    uint32_t token = 0;
    const uint64_t width = self->columns - GUTTER;
    for (uint64_t at = 0; at <= self->line.count && column < self->left + width; at += 1) {
        while (token + 1U < count && tokens[token + 1U].start <= at) token += 1U;
        bool is_selected = false;
        bool is_cursor = false;
        marks_of(self, start + at, &is_selected, &is_cursor);
        const char *ansi = count > 0 ? colour_of(self, tokens[token].type) : TEXT_COLOUR;
        if (at == self->line.count) {
            // After the end, a cursor or the line break of a selection.
            if ((is_cursor || is_selected) && column >= self->left) {
                draw_style(self, ansi, is_selected, is_cursor);
                bytes_text(&self->screen, " ");
            }
            break;
        }
        const uint8_t letter = self->line.data[at];
        const uint64_t next = column_after(column, letter);
        draw_style(self, ansi, is_selected, is_cursor);
        if (letter == '\t') {
            for (uint64_t one = column; one < next; one += 1) {
                if (one >= self->left && one < self->left + width) bytes_text(&self->screen, " ");
            }
        } else if (column >= self->left) {
            const uint8_t shown = letter < 0x20U || letter == 0x7FU ? (uint8_t)'?' : letter;
            bytes_put(&self->screen, &shown, 1);
        }
        column = next;
    }
}

static void draw(app *self) {
    if (!self->is_terminal) return;
    screen_size(self);
    selections_read(self);
    view_follow(self);
    self->screen.count = 0;
    bytes_text(&self->screen, "\x1b[?25l\x1b[H");
    const uint64_t lines = line_count(self);
    for (uint32_t row = 0; row + 1U < self->rows; row += 1) {
        const uint64_t line = self->top + row;
        bytes_text(&self->screen, "\x1b[0;38;2;88;91;112m");
        if (line < lines) {
            char number[GUTTER_BYTES];
            const unsigned long long shown = line + 1U;
            (void)snprintf(number, sizeof(number), "%6llu ", shown);
            bytes_text(&self->screen, number);
            draw_line(self, line);
        }
        bytes_text(&self->screen, "\x1b[0m\x1b[K\r\n");
    }
    // The line of state.
    const uint64_t cursor = self->selections[0].cursor;
    blk_place place = {.byte = 0};
    (void)blk_text_place(app_text(self), cursor, &place);
    bytes_text(&self->screen, "\x1b[0;48;2;49;50;68;38;2;205;214;244m ");
    bytes_text(&self->screen, self->path);
    bytes_text(&self->screen, content_now(self) != self->saved_content ? " +  " : "    ");
    bytes_number(&self->screen, place.line + 1U);
    bytes_text(&self->screen, ":");
    bytes_number(&self->screen, place.unit + 1U);
    if (self->selections_count > 1U) {
        bytes_text(&self->screen, "  ");
        bytes_number(&self->screen, self->selections_count);
        bytes_text(&self->screen, " cursors");
    }
    bytes_text(&self->screen, "  ");
    bytes_text(&self->screen, self->message);
    bytes_text(&self->screen, "\x1b[K\x1b[0m");
    // The terminal shows the first cursor.
    const uint64_t row = line_of(self, cursor) - self->top + 1U;
    const uint64_t column = column_of(self, cursor) - self->left + GUTTER + 1U;
    bytes_text(&self->screen, "\x1b[");
    bytes_number(&self->screen, row);
    bytes_text(&self->screen, ";");
    bytes_number(&self->screen, column);
    bytes_text(&self->screen, "H\x1b[?25h");
    for (uint64_t written = 0; written < self->screen.count;) {
        const ssize_t now = write(
            STDOUT_FILENO, &self->screen.data[written], (size_t)(self->screen.count - written));
        if (now <= 0 && errno != EINTR) break;
        if (now > 0) written += (uint64_t)now;
    }
}

// Files ------------------------------------------------------------------------------------------

static bool file_read(const char *path, bytes *into) {
    const int file = open(path, O_RDONLY);
    if (file < 0) return errno == ENOENT; // A new file.
    uint8_t buffer[65536];
    for (;;) {
        const ssize_t count = read(file, buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        bytes_put(into, buffer, (uint64_t)count);
    }
    close(file);
    return true;
}

// Writes beside the file, and then puts it in its place.
static void file_save(app *self) {
    char temporary[4096];
    (void)snprintf(temporary, sizeof(temporary), "%s.blinky-save", self->path);
    const int file = open(temporary, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (file < 0) {
        (void)snprintf(self->message, sizeof(self->message), "Cannot save: %s", strerror(errno));
        return;
    }
    blk_document_info info = {.size = sizeof(info)};
    (void)blk_document_info_get(self->document, &info);
    blk_save save = {.size = sizeof(save),
        .newline = info.newline,
        .flags = info.has_mark != 0 ? BLK_SAVE_MARK : 0U};
    static uint8_t buffer[65536];
    bool is_good = true;
    for (;;) {
        uint64_t count = 0;
        if (blk_text_save(app_text(self), &save, buffer, sizeof(buffer), &count) != BLK_OK) break;
        if (count == 0) break;
        if (write(file, buffer, (size_t)count) != (ssize_t)count) is_good = false;
    }
    if (close(file) != 0) is_good = false;
    struct stat old;
    if (is_good && stat(self->path, &old) == 0) (void)chmod(temporary, old.st_mode & 07777U);
    if (!is_good || rename(temporary, self->path) != 0) {
        (void)snprintf(self->message, sizeof(self->message), "Cannot save: %s", strerror(errno));
        (void)unlink(temporary);
        return;
    }
    self->saved_content = info.content;
    (void)snprintf(self->message, sizeof(self->message), "Saved");
}

// The clipboard ----------------------------------------------------------------------------------

// Copies the text of each selection, or its line when every selection is empty.
static void copy(app *self) {
    selections_read(self);
    self->clipboard.count = 0;
    self->pieces_count = 0;
    bool are_empty = true;
    for (uint32_t index = 0; index < self->selections_count; index += 1) {
        if (self->selections[index].anchor != self->selections[index].cursor) are_empty = false;
    }
    self->clipboard_is_lines = are_empty;
    for (uint32_t index = 0; index < self->selections_count; index += 1) {
        const blk_selection *one = &self->selections[index];
        uint64_t start = one->anchor < one->cursor ? one->anchor : one->cursor;
        uint64_t end = one->anchor < one->cursor ? one->cursor : one->anchor;
        if (are_empty) {
            const uint64_t line = line_of(self, start);
            line_range(self, line, &start, &end);
        }
        if (index > 0) bytes_put(&self->clipboard, "\n", 1);
        const uint64_t from = self->clipboard.count;
        for (uint64_t at = start; at < end;) {
            const uint8_t *letters = NULL;
            uint64_t count = 0;
            if (blk_text_chunk(app_text(self), at, &letters, &count) != BLK_OK || count == 0) break;
            if (count > end - at) count = end - at;
            bytes_put(&self->clipboard, letters, count);
            at += count;
        }
        if (are_empty) bytes_put(&self->clipboard, "\n", 1);
        self->pieces_end[index] = self->clipboard.count - (are_empty ? 1U : 0U);
        (void)from;
        self->pieces_count = index + 1U;
    }
}

static void paste_clipboard(app *self) {
    static blk_piece pieces[CURSORS_MAX];
    uint64_t from = 0;
    for (uint32_t index = 0; index < self->pieces_count; index += 1) {
        pieces[index] = (blk_piece){
            .text = &self->clipboard.data[from], .text_bytes = self->pieces_end[index] - from};
        from = self->pieces_end[index] + 1U;
    }
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_PASTE,
        .flags = self->clipboard_is_lines ? BLK_HOW_WHOLE_LINE_TEXT : 0U,
        .text = self->clipboard.data,
        .text_bytes = self->clipboard.count,
        .texts = self->pieces_count > 1U ? pieces : NULL,
        .texts_count = self->pieces_count > 1U ? self->pieces_count : 0U};
    (void)run(self, &command);
}

// A paste of the terminal, with its line breaks as `\n`.
static void paste_terminal(app *self) {
    uint64_t kept = 0;
    for (uint64_t at = 0; at < self->paste.count; at += 1) {
        uint8_t letter = self->paste.data[at];
        if (letter == '\r') {
            if (at + 1U < self->paste.count && self->paste.data[at + 1U] == '\n') continue;
            letter = '\n';
        }
        self->paste.data[kept] = letter;
        kept += 1;
    }
    run_text(self, BLK_DO_PASTE, 0, self->paste.data, kept);
    self->paste.count = 0;
}

// Keys -------------------------------------------------------------------------------------------

// The modifiers of a key of the terminal, as in `ESC [ 1 ; 5 A`.
#define MOD_SHIFT 1U
#define MOD_ALT 2U
#define MOD_CTRL 4U

static void key_arrow(app *self, uint8_t final, uint32_t mods) {
    const uint32_t selecting = (mods & MOD_SHIFT) != 0 ? BLK_HOW_SELECTING : 0U;
    const bool is_down = final == 'B';
    if (final == 'A' || final == 'B') {
        if ((mods & MOD_CTRL) != 0 && (mods & (MOD_ALT | MOD_SHIFT)) != 0) {
            run_kind(self, is_down ? BLK_DO_ADD_DOWN : BLK_DO_ADD_UP, 0);
        } else if ((mods & MOD_ALT) != 0 && (mods & MOD_SHIFT) != 0) {
            run_kind(self, BLK_DO_COPY_LINES, is_down ? BLK_HOW_DOWN : 0U);
        } else if ((mods & MOD_ALT) != 0) {
            run_kind(self, BLK_DO_MOVE_LINES, is_down ? BLK_HOW_DOWN : 0U);
        } else {
            run_kind(self, is_down ? BLK_DO_DOWN : BLK_DO_UP, selecting);
        }
    } else if (final == 'C' || final == 'D') {
        const bool is_right = final == 'C';
        if ((mods & MOD_CTRL) != 0) {
            run_way(self, is_right ? BLK_DO_WORD_RIGHT : BLK_DO_WORD_LEFT, selecting,
                is_right ? BLK_WORD_END : BLK_WORD_START);
        } else {
            run_kind(self, is_right ? BLK_DO_RIGHT : BLK_DO_LEFT, selecting);
        }
    } else if (final == 'H') {
        run_kind(self, (mods & MOD_CTRL) != 0 ? BLK_DO_TOP : BLK_DO_HOME, selecting);
    } else if (final == 'F') {
        run_kind(self, (mods & MOD_CTRL) != 0 ? BLK_DO_BOTTOM : BLK_DO_END, selecting);
    }
}

static void key_tilde(app *self, uint32_t code, uint32_t mods) {
    const uint32_t selecting = (mods & MOD_SHIFT) != 0 ? BLK_HOW_SELECTING : 0U;
    const uint32_t page = self->rows > 2U ? self->rows - 2U : 1U;
    if (code == 1 || code == 7) run_kind(self, BLK_DO_HOME, selecting);
    if (code == 4 || code == 8) run_kind(self, BLK_DO_END, selecting);
    if (code == 3) {
        if ((mods & MOD_CTRL) != 0) {
            run_way(self, BLK_DO_WORD_DELETE_RIGHT, 0, BLK_WORD_END);
        } else {
            run_kind(self, BLK_DO_DELETE_RIGHT, 0);
        }
    }
    if (code == 5 || code == 6) {
        const blk_editor_command command = {.size = sizeof(command),
            .kind = code == 5 ? BLK_DO_UP : BLK_DO_DOWN,
            .flags = selecting,
            .count = page};
        (void)run(self, &command);
        if (code == 5) self->top = self->top > page ? self->top - page : 0;
        if (code == 6) self->top += page;
    }
    if (code == 200) self->is_pasting = true;
}

// A click, a drag or the wheel, as `ESC [ < button ; x ; y M`.
static void key_mouse(app *self, uint32_t button, uint32_t x, uint32_t y, bool is_press) {
    if (button == 64U || button == 65U) {
        if (button == 64U) self->top = self->top > 3U ? self->top - 3U : 0;
        if (button == 65U && self->top + 3U < line_count(self)) self->top += 3U;
        return;
    }
    if ((button & 3U) != 0 || y < 1U || y >= self->rows) return;
    if (!is_press) {
        self->is_dragging = false;
        return;
    }
    const uint64_t line = self->top + y - 1U;
    const uint64_t column = x > GUTTER ? x - GUTTER - 1U + self->left : self->left;
    const uint64_t place = place_of(self, line, column);
    const bool is_drag = (button & 32U) != 0;
    const bool is_alt = (button & 8U) != 0;
    const bool is_shift = (button & 4U) != 0;
    blk_editor_command command = {.size = sizeof(command), .kind = BLK_DO_MOVE_TO, .place = place};
    if (is_alt && !is_drag) command.kind = BLK_DO_CREATE_CURSOR;
    if (is_drag && self->is_dragging) command.kind = BLK_DO_LAST_MOVE_TO;
    if (is_shift || is_drag) command.flags = BLK_HOW_SELECTING;
    (void)run(self, &command);
    self->is_dragging = true;
}

static void key_control(app *self, uint8_t key) {
    switch (key) {
    case 0x01:
        run_kind(self, BLK_DO_SELECT_ALL, 0);
        break;
    case 0x03:
        copy(self);
        break;
    case 0x04:
        run_kind(self, BLK_DO_ADD_NEXT_MATCH, 0);
        break;
    case 0x08:
        run_way(self, BLK_DO_WORD_DELETE_LEFT, 0, BLK_WORD_START);
        break;
    case 0x09:
        run_kind(self, BLK_DO_TAB, 0);
        break;
    case 0x0A:
        run_kind(self, BLK_DO_JOIN_LINES, 0);
        break;
    case 0x0B:
        run_kind(self, BLK_DO_DELETE_LINES, 0);
        break;
    case 0x0C:
        run_kind(self, BLK_DO_EXPAND_LINE, 0);
        break;
    case 0x0D:
        run_text(self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, (const uint8_t *)"\n", 1);
        break;
    case 0x11:
        if (content_now(self) == self->saved_content || self->quit_asked) {
            self->is_quitting = true;
        } else {
            self->quit_asked = true;
            (void)snprintf(self->message, sizeof(self->message), "Not saved: Ctrl+Q again to quit");
        }
        break;
    case 0x13:
        file_save(self);
        break;
    case 0x15:
        run_kind(self, BLK_DO_CURSOR_UNDO, 0);
        break;
    case 0x16:
        paste_clipboard(self);
        break;
    case 0x18:
        copy(self);
        run_kind(self, BLK_DO_CUT, 0);
        break;
    case 0x19:
        run_kind(self, BLK_DO_REDO, 0);
        break;
    case 0x1A:
        run_kind(self, BLK_DO_UNDO, 0);
        break;
    case 0x1F:
        run_way(self, BLK_DO_LINE_COMMENT, 0, BLK_COMMENT_TOGGLE);
        break;
    case 0x7F:
        run_kind(self, BLK_DO_DELETE_LEFT, 0);
        break;
    default:
        break;
    }
}

// Reads the numbers of a sequence `ESC [ ...`, and answers how long it is, or zero if it is not
// whole yet.
static uint64_t sequence_read(const uint8_t *in, uint64_t count, uint32_t numbers[4],
    uint32_t *numbers_count, uint8_t *final, bool *is_mouse) {
    uint64_t at = 2;
    *is_mouse = at < count && in[at] == '<';
    if (*is_mouse) at += 1;
    *numbers_count = 0;
    uint32_t number = 0;
    bool has_number = false;
    for (; at < count; at += 1) {
        const uint8_t letter = in[at];
        if (letter >= '0' && letter <= '9') {
            number = number * 10U + (uint32_t)(letter - '0');
            has_number = true;
        } else if (letter == ';') {
            if (*numbers_count < 4U) numbers[*numbers_count] = number;
            *numbers_count += 1U;
            number = 0;
            has_number = false;
        } else if (letter >= 0x40U && letter <= 0x7EU) {
            if (has_number && *numbers_count < 4U) numbers[*numbers_count] = number;
            if (has_number) *numbers_count += 1U;
            *final = letter;
            return at + 1U;
        }
    }
    return 0;
}

// Handles one key, or a paste, and answers how many bytes it took. Zero if it is not whole yet.
static uint64_t key(app *self, const uint8_t *in, uint64_t count, bool is_last) {
    if (self->is_pasting) {
        static const uint8_t end[] = "\x1b[201~";
        for (uint64_t at = 0; at < count; at += 1) {
            if (in[at] == 0x1BU && count - at >= 6U && memcmp(&in[at], end, 6) == 0) {
                bytes_put(&self->paste, in, at);
                self->is_pasting = false;
                paste_terminal(self);
                return at + 6U;
            }
            if (in[at] == 0x1BU && count - at < 6U && !is_last) {
                bytes_put(&self->paste, in, at);
                return at;
            }
        }
        bytes_put(&self->paste, in, count);
        return count;
    }
    const uint8_t first = in[0];
    if (first == 0x1BU) {
        if (count == 1U) {
            if (!is_last) return 0;
            run_kind(self, BLK_DO_ONE_CURSOR, 0);
            run_kind(self, BLK_DO_CANCEL, 0);
            return 1;
        }
        if (in[1] == '[' || in[1] == 'O') {
            uint32_t numbers[4] = {0, 0, 0, 0};
            uint32_t numbers_count = 0;
            uint8_t final = 0;
            bool is_mouse = false;
            const uint64_t size = sequence_read(
                in, count, numbers, &numbers_count, &final, &is_mouse);
            if (size == 0) return is_last ? count : 0;
            const uint32_t mods = numbers_count >= 2U && numbers[1] > 0 ? numbers[1] - 1U : 0U;
            if (is_mouse && numbers_count >= 3U) {
                key_mouse(self, numbers[0], numbers[1], numbers[2], final == 'M');
            } else if (final == '~') {
                key_tilde(self, numbers[0], mods);
            } else if (final == 'Z') {
                run_kind(self, BLK_DO_OUTDENT, 0);
            } else {
                key_arrow(self, final, mods);
            }
            return size;
        }
        return 2; // Alt with a letter: nothing.
    }
    if (first < 0x20U || first == 0x7FU) {
        key_control(self, first);
        return 1;
    }
    // Letters, as many as come in a row.
    uint64_t size = 0;
    while (size < count && in[size] >= 0x20U && in[size] != 0x7FU) size += 1;
    if (!is_last && (in[size - 1U] & 0x80U) != 0) {
        // The last letter may not be whole.
        while (size > 0 && (in[size - 1U] & 0xC0U) == 0x80U) size -= 1;
        if (size > 0 && (in[size - 1U] & 0x80U) != 0) size -= 1;
        if (size == 0) return 0;
    }
    run_text(self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, in, size);
    return size;
}

static void keys(app *self, bool is_last) {
    uint64_t at = 0;
    while (at < self->input_count && !self->is_quitting) {
        const uint64_t size = key(self, &self->input[at], self->input_count - at, is_last);
        if (size == 0) break;
        at += size;
    }
    memmove(self->input, &self->input[at], (size_t)(self->input_count - at));
    self->input_count -= at;
}

// The terminal -----------------------------------------------------------------------------------

static struct termios terminal_before;

static void terminal_restore(void) {
    static const char leave[] = "\x1b[?2004l\x1b[?1006l\x1b[?1002l\x1b[?1000l\x1b[?1049l";
    (void)write(STDOUT_FILENO, leave, sizeof(leave) - 1U);
    (void)tcsetattr(STDIN_FILENO, TCSAFLUSH, &terminal_before);
}

static void terminal_raw(void) {
    (void)tcgetattr(STDIN_FILENO, &terminal_before);
    struct termios raw = terminal_before;
    raw.c_iflag &= ~(tcflag_t)(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
    raw.c_oflag &= ~(tcflag_t)OPOST;
    raw.c_cflag |= (tcflag_t)CS8;
    raw.c_lflag &= ~(tcflag_t)(ECHO | ICANON | IEXTEN | ISIG);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    (void)tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
    (void)atexit(terminal_restore);
    static const char enter[] = "\x1b[?1049h\x1b[?1000h\x1b[?1002h\x1b[?1006h\x1b[?2004h";
    (void)write(STDOUT_FILENO, enter, sizeof(enter) - 1U);
}

// Whether more keys come soon, so that a sequence cut in two reads is not taken for Escape.
static bool keys_wait(void) {
    struct pollfd input = {.fd = STDIN_FILENO, .events = POLLIN};
    return poll(&input, 1, 30) > 0;
}

// Starting ---------------------------------------------------------------------------------------

_Noreturn static void fail(const char *what, blk_result result) {
    (void)fprintf(stderr, "blinky_terminal: %s (%d)\n", what, result);
    exit(1);
}

static void app_open(app *self, const char *path) {
    *self = (app){.path = path, .language = BLK_LANGUAGE_UNKNOWN};
    bytes text = {.data = NULL};
    if (!file_read(path, &text)) {
        (void)fprintf(stderr, "blinky_terminal: cannot read %s: %s\n", path, strerror(errno));
        exit(1);
    }
    const blk_document_options document = {.size = sizeof(document),
        .flags = BLK_DOCUMENT_REPLACES_INVALID,
        .allocator = allocator,
        .text = text.data,
        .text_bytes = text.count,
        .text_bytes_max = text.count + 1048576U,
        .edits_max = 2U * CURSORS_MAX + 64U,
        .anchors_max = 4U * CURSORS_MAX + 64U};
    blk_result result = blk_document_create(&document, &self->document);
    if (result != BLK_OK) fail("cannot make the document", result);
    self->saved_content = content_now(self);
    const blk_editor_options options = {.size = sizeof(options),
        .cursors_max = CURSORS_MAX,
        .allocator = allocator,
        .document = self->document,
        .settings = {.size = sizeof(blk_editor_settings), .tab_size = TAB_SIZE}};
    result = blk_editor_create(&options, &self->editor);
    if (result != BLK_OK) fail("cannot make the editor", result);
    blk_editor_focus_set(self->editor, 1);
    const blk_grammar *grammars[GRAMMARS_MAX];
    const uint32_t count = blk_grammars_all(grammars, GRAMMARS_MAX);
    result = blk_languages_create(&allocator, grammars, count, &self->languages);
    if (result != BLK_OK) fail("cannot make the languages", result);
    result = blk_lexer_create(&allocator, self->languages, &self->lexer);
    if (result != BLK_OK) fail("cannot make the lexer", result);
    uint64_t first_end = 0;
    while (first_end < text.count && text.data[first_end] != '\n') first_end += 1;
    uint32_t language = BLK_LANGUAGE_UNKNOWN;
    if (blk_lexer_language_of_file(self->lexer, (const uint8_t *)path, strlen(path), text.data,
            first_end, &language) == BLK_OK) {
        self->language = language;
        (void)blk_editor_language_set(self->editor, self->languages, language);
        const blk_document_colours_options line_colours = {.size = sizeof(line_colours),
            .language = language,
            .allocator = allocator,
            .languages = self->languages,
            .document = self->document};
        result = blk_document_colours_create(&line_colours, &self->colours);
        if (result != BLK_OK) fail("cannot make the line colours", result);
        (void)blk_editor_colours_set(self->editor, self->colours);
        self->states_max = 1024;
        self->states = grow(NULL, self->states_max * sizeof(uint32_t));
        (void)blk_lexer_start(self->lexer, language, &self->states[0]);
    }
    free(text.data);
    selections_read(self);
}

static void app_close(app *self) {
    blk_editor_destroy(self->editor);
    if (self->colours != NULL) blk_document_colours_destroy(self->colours);
    if (blk_document_destroy(self->document) != BLK_OK) fail("the document is busy", BLK_BUSY);
    blk_lexer_destroy(self->lexer);
    blk_languages_destroy(self->languages);
    free(self->states);
    free(self->screen.data);
    free(self->line.data);
    free(self->clipboard.data);
    free(self->paste.data);
}

int main(int count, char **arguments) {
    if (count != 2) {
        (void)fprintf(stderr, "usage: blinky_terminal FILE\n");
        return 2;
    }
    static app self;
    app_open(&self, arguments[1]);
    self.is_terminal = isatty(STDIN_FILENO) != 0 && isatty(STDOUT_FILENO) != 0;
    if (self.is_terminal) terminal_raw();
    draw(&self);
    while (!self.is_quitting) {
        const ssize_t got = read(
            STDIN_FILENO, &self.input[self.input_count], (size_t)(INPUT_BYTES - self.input_count));
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) {
            keys(&self, true); // The end of the input: what is left goes as it is.
            break;
        }
        self.input_count += (uint64_t)got;
        self.message[0] = '\0';
        keys(&self, !self.is_terminal || !keys_wait());
        draw(&self);
    }
    app_close(&self);
    return 0;
}

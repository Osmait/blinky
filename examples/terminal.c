// A code editor in a terminal, in one file, with only `blinky.h`: what an app does with Blinky.
//
//     blinky_terminal FILE
//     blinky_terminal --show COLUMNSxROWS FILE
//
// Ctrl+S saves and Ctrl+Q quits. The keys of the editor are the usual ones: the arrows with Shift
// select, with Ctrl they go by words, Alt+Up and Alt+Down move lines, Ctrl+Alt+Up and Ctrl+Alt+Down
// add cursors, and Alt with the mouse adds one too. Ctrl+Z, Ctrl+Y, Ctrl+A, Ctrl+C, Ctrl+X, Ctrl+V,
// Ctrl+K deletes lines, Ctrl+L selects them, Ctrl+J joins them, Ctrl+/ comments them, Ctrl+U goes
// back to the cursors before, Ctrl+D adds the next match of the selection or of the word, and
// Escape leaves one cursor.
//
// Lines wrap, and Alt+Z changes it. Alt+F folds what is around the cursor or opens it, Alt+0 folds
// everything, Alt+J opens everything, and so does a click on the arrow next to a number. Without a
// terminal it reads the keys from its input and draws nothing, or with `--show` it prints the last
// screen without colours. That is how its test drives it.

// `wcwidth` is only there with this name, which POSIX gives, and any other name would do nothing.
// NOLINTNEXTLINE(bugprone-reserved-*,cert-dcl*,readability-identifier-naming)
#define _XOPEN_SOURCE 700
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_grammars.h"

#include <errno.h>
#include <fcntl.h>
#include <locale.h>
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
#include <wchar.h>

#define CURSORS_MAX 1024U
#define GRAMMARS_MAX 128U
#define TAB_SIZE 4U
#define COLOUR_LINES_WAITED 100000U // That a key may colour before it goes on without tokens.
#define GUTTER 7U                   // The number of a line, and the arrow of a fold.
#define GUTTER_BYTES 24U
#define INPUT_BYTES 65536U
#define GUIDES_MAX 4096U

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
    blk_document_colours *colours; // NULL without a language.
    blk_document_indents *indents;
    blk_folds *folds;
    blk_view *view;
    uint32_t language;
    uint32_t saved_content;
    blk_selection selections[CURSORS_MAX];
    uint32_t selections_count;
    // The screen.
    bool is_terminal;
    bool is_shown; // Without a terminal, at the end.
    bool is_wrapping;
    bool is_late; // Some colours are not there yet.
    uint32_t rows;
    uint32_t columns;
    bytes screen;
    blk_guide guides[GUIDES_MAX]; // The ones of the last frame.
    uint32_t guides_count;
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

static void widths_give(app *self);

static const blk_text *app_text(const app *self) {
    return blk_document_text(self->document);
}

static uint64_t line_of(const app *self, uint64_t byte) {
    blk_place place;
    if (blk_text_place(app_text(self), byte, &place) != BLK_OK) return 0;
    return place.line;
}

static void line_range(const app *self, uint64_t line, uint64_t *start, uint64_t *end) {
    if (blk_text_line(app_text(self), line, start, end) != BLK_OK) *start = *end = 0;
}

static void selections_read(app *self) {
    self->selections_count = blk_editor_selections(self->editor, self->selections, CURSORS_MAX);
    if (self->selections_count > CURSORS_MAX) self->selections_count = CURSORS_MAX;
}

static uint32_t content_now(const app *self) {
    blk_document_info info = {.size = sizeof(info)};
    (void)blk_document_info_get(self->document, &info);
    return info.content;
}

// Runs a command, and gives the widths that it needs to know where a cursor goes.
static blk_result run_once(
    app *self, const blk_editor_command *command, blk_editor_answer *answer) {
    *answer = (blk_editor_answer){.size = sizeof(*answer)};
    blk_result result = blk_editor_do(self->editor, command, answer);
    while (result == BLK_NEEDS_WIDTHS) {
        widths_give(self);
        result = blk_editor_do(self->editor, command, answer);
    }
    return result;
}

static blk_result run(app *self, const blk_editor_command *command) {
    const uint32_t content = content_now(self);
    blk_editor_answer answer;
    blk_result result = run_once(self, command, &answer);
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
        result = run_once(self, &again, &answer);
        if (result == BLK_NEEDS_TOKENS) {
            again.flags |= BLK_HOW_WITHOUT_TOKENS;
            result = run_once(self, &again, &answer);
        }
    }
    if (result == BLK_LIMIT_REACHED && answer.missing_bytes > 0) {
        if (blk_document_reserve(self->document, answer.missing_bytes * 2U) == BLK_OK) {
            result = run_once(self, command, &answer);
        }
    }
    if (result == BLK_LIMIT_REACHED) {
        (void)snprintf(self->message, sizeof(self->message), "Too much");
    }
    selections_read(self);
    if (content_now(self) != content) self->quit_asked = false;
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
#define NUMBER_COLOUR "38;2;88;91;112"
#define GUIDE_COLOUR "38;2;69;71;90"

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

static const char *colour_of(const app *self, uint32_t type) {
    const uint8_t *name = NULL;
    uint64_t name_bytes = 0;
    if (type == BLK_PIECE_NO_TYPE || self->colours == NULL) return TEXT_COLOUR;
    if (blk_document_colours_type(self->colours, type, &name, &name_bytes) != BLK_OK) {
        return TEXT_COLOUR;
    }
    const uint8_t index = colour_find(name, name_bytes);
    return index <= COLOURS_COUNT ? colours[index - 1U].ansi : TEXT_COLOUR;
}

// Letters ----------------------------------------------------------------------------------------

// Goes over the characters of some letters, and says how many cells each one adds. What is joined
// to the one before adds none, which is what most terminals do.
typedef struct cells {
    bool is_joined; // After U+200D.
    bool is_flag;   // After the first half of a flag.
} cells;

static uint32_t cells_next(cells *self, const uint8_t *text, uint64_t text_bytes, uint32_t *size) {
    const uint8_t first = text[0];
    uint32_t count = 1;
    if (first >= 0xC0U) count = first >= 0xF0U ? 4 : first >= 0xE0U ? 3 : 2;
    if (count > text_bytes) count = (uint32_t)text_bytes;
    uint32_t point = count == 1 ? first : first & (0x7FU >> count);
    for (uint32_t at = 1; at < count; at += 1) point = (point << 6U) | (text[at] & 0x3FU);
    *size = count;
    const bool is_half = point >= 0x1F1E6U && point <= 0x1F1FFU;
    const bool is_tone = point >= 0x1F3FBU && point <= 0x1F3FFU;
    const bool adds_none = self->is_joined || is_tone || (is_half && self->is_flag);
    self->is_joined = point == 0x200DU;
    self->is_flag = is_half && !self->is_flag;
    if (adds_none) return 0;
    if (is_half) return 2;
    const int width = wcwidth((int)point);
    return width > 0 ? (uint32_t)width : 0;
}

// Gives the view the letters whose width it asked for.
static void widths_give(app *self) {
    blk_letter_width letters[64];
    uint32_t count = blk_view_widths_missing(self->view, letters, 64);
    if (count == 0) blk_view_widths_clear(self->view); // There was no room for more.
    if (count > 64) count = 64;
    for (uint32_t index = 0; index < count; index += 1) {
        blk_letter_width *letter = &letters[index];
        cells walk = {.is_joined = false};
        letter->width = 0;
        for (uint32_t at = 0; at < letter->text_bytes;) {
            uint32_t size = 0;
            letter->width += cells_next(&walk, &letter->text[at], letter->text_bytes - at, &size);
            at += size;
        }
    }
    (void)blk_view_widths_set(self->view, letters, count);
}

// Folds ------------------------------------------------------------------------------------------

// Whether there are steps left. The ranges are found again after an edit, a part each time.
static bool folds_step(app *self) {
    uint32_t state = BLK_FOLDS_DONE;
    return blk_folds_step(self->folds, &state) == BLK_OK && state == BLK_FOLDS_MORE;
}

static bool folds_are_stale(const app *self) {
    blk_folds_info info = {.size = sizeof(info)};
    (void)blk_folds_info_get(self->folds, &info);
    return info.is_stale == 1;
}

static void folds_run(app *self, uint32_t kind) {
    while (folds_step(self)) continue;
    const blk_folds_command command = {.size = sizeof(command), .kind = kind};
    (void)blk_folds_do(self->folds, &command);
}

// The fold that starts in a line. False if there is none.
static bool fold_of(const app *self, uint32_t line, blk_fold *fold) {
    const uint32_t at = blk_folds_from(self->folds, line);
    return blk_folds_get(self->folds, at, fold) == BLK_OK && fold->start_line == line;
}

// Drawing ----------------------------------------------------------------------------------------

// A cell is a pixel of the view, and a row is one too.
static void view_settings_give(app *self) {
    blk_view_settings settings;
    blk_view_settings_usual(&settings);
    settings.flags |= BLK_VIEW_MEASURES_LETTERS;
    settings.width = self->columns > GUTTER + 1U ? self->columns - GUTTER : 1U;
    if (self->is_wrapping) settings.width += 2U; // That the view leaves free, as Monaco does.
    settings.height = self->rows - 1U;
    settings.row_height = 1;
    settings.narrow = 1;
    settings.wide = 2;
    settings.control = 1;
    settings.wrap = self->is_wrapping ? BLK_WRAP_ON : BLK_WRAP_OFF;
    settings.columns_after = 1;
    settings.reveal_left = 1;
    settings.reveal_right = 1;
    (void)blk_view_settings_set(self->view, &settings);
}

static void screen_size(app *self) {
    struct winsize size;
    uint32_t rows = self->rows;
    uint32_t columns = self->columns;
    if (self->is_terminal && ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 && size.ws_row > 2U) {
        rows = size.ws_row;
        columns = size.ws_col;
    }
    if (rows == self->rows && columns == self->columns) return;
    self->rows = rows;
    self->columns = columns;
    view_settings_give(self);
}

static void draw_code(app *self, const char *code) {
    if (self->is_terminal) bytes_text(&self->screen, code);
}

static void draw_style(app *self, const char *ansi, bool is_selected, bool is_cursor) {
    draw_code(self, "\x1b[0;");
    draw_code(self, ansi);
    if (is_selected) draw_code(self, ";48;2;69;71;90");
    if (is_cursor) draw_code(self, ";7");
    draw_code(self, "m");
}

static void screen_write(const app *self) {
    for (uint64_t written = 0; written < self->screen.count;) {
        const ssize_t now = write(
            STDOUT_FILENO, &self->screen.data[written], (size_t)(self->screen.count - written));
        if (now <= 0 && errno != EINTR) break;
        if (now > 0) written += (uint64_t)now;
    }
}

// The row that is being drawn. The columns count from the start of the row.
typedef struct drawing {
    const blk_frame *frame;
    uint32_t row;
    uint64_t column;
    uint64_t first; // The first column on the screen, and the one after the last.
    uint64_t end;
    uint64_t cursor; // Where the main cursor is, or UINT64_MAX.
    uint32_t guide;  // The first one of the row, and the one after its last one.
    uint32_t guide_end;
} drawing;

// Whether a byte is selected, and whether a cursor other than the first is on it.
static void marks_of(drawing *now, uint32_t at, bool *is_selected, bool *is_cursor) {
    const blk_frame *frame = now->frame;
    const blk_frame_row *row = &frame->rows[now->row];
    *is_selected = false;
    *is_cursor = false;
    for (uint32_t index = 0; index < frame->selections_count; index += 1) {
        const blk_frame_selection *one = &frame->selections[index];
        if (one->row != now->row) continue;
        if (one->range.start <= at && at < one->range.end) *is_selected = true;
        // The line break is selected too.
        const bool goes_on = (one->row_flags & BLK_ROW_ENDS) == 0;
        const bool is_last = (row->flags & BLK_FRAME_ROW_IS_LAST) != 0;
        if (at == row->bytes && goes_on && is_last) *is_selected = true;
    }
    for (uint32_t index = 0; index < frame->cursors_count; index += 1) {
        const blk_frame_cursor *one = &frame->cursors[index];
        if (one->row != now->row || one->at != at) continue;
        if (one->selection == 0) {
            now->cursor = now->column;
        } else {
            *is_cursor = true;
        }
    }
}

// Writes letters that take so many cells. One that is cut by a side of the screen is blank.
static void draw_cells(
    app *self, drawing *now, const uint8_t *text, uint32_t size, uint32_t count) {
    const uint64_t end = now->column + count;
    if (now->column >= now->first && end <= now->end) {
        bytes_put(&self->screen, text, size);
    } else {
        for (uint64_t at = now->column; at < end; at += 1) {
            if (at >= now->first && at < now->end) bytes_text(&self->screen, " ");
        }
    }
    now->column = end;
}

// A cell without a letter, which may have a guide.
static void draw_blank(
    app *self, drawing *now, const char *ansi, bool is_selected, bool is_cursor) {
    const char *shown = " ";
    for (uint32_t index = now->guide; index < now->guide_end; index += 1) {
        if (self->guides[index].x != now->column) continue;
        shown = "\xE2\x94\x82"; // A line down.
        ansi = self->guides[index].is_active == 1 ? NUMBER_COLOUR : GUIDE_COLOUR;
    }
    draw_style(self, ansi, is_selected, is_cursor);
    draw_cells(self, now, (const uint8_t *)shown, (uint32_t)strlen(shown), 1);
}

static void draw_tab(app *self, drawing *now, bool is_shown, bool is_selected, bool is_cursor) {
    const blk_frame_row *row = &now->frame->rows[now->row];
    const uint64_t visible = row->width_before + now->column - row->start_width;
    const uint64_t count = TAB_SIZE - (visible % TAB_SIZE);
    for (uint64_t at = 0; at < count; at += 1) {
        if (is_shown && at == 0) {
            draw_cells(self, now, (const uint8_t *)"\xE2\x86\x92", 3, 1); // An arrow.
        } else {
            draw_blank(self, now, NUMBER_COLOUR, is_selected, is_cursor);
        }
    }
}

static void draw_piece(app *self, drawing *now, const blk_row_piece *piece) {
    const blk_frame_row *row = &now->frame->rows[now->row];
    const uint8_t *text = &now->frame->text[row->text];
    const bool is_blanks = (piece->flags & BLK_PIECE_BLANKS) != 0;
    const char *ansi = is_blanks ? NUMBER_COLOUR : colour_of(self, piece->token);
    cells walk = {.is_joined = false};
    for (uint32_t at = piece->range.start; at < piece->range.end;) {
        bool is_selected = false;
        bool is_cursor = false;
        marks_of(now, at, &is_selected, &is_cursor);
        if (now->column >= now->end) return;
        draw_style(self, ansi, is_selected, is_cursor);
        uint32_t size = 1;
        if (text[at] == '\t') {
            draw_tab(self, now, is_blanks, is_selected, is_cursor);
        } else if (text[at] == ' ' && !is_blanks) {
            draw_blank(self, now, ansi, is_selected, is_cursor);
        } else if (text[at] == ' ' && is_blanks) {
            draw_cells(self, now, (const uint8_t *)"\xC2\xB7", 2, 1); // A dot in the middle.
        } else if (text[at] < 0x20U || text[at] == 0x7FU) {
            draw_cells(self, now, (const uint8_t *)"?", 1, 1);
        } else {
            const uint32_t count = cells_next(&walk, &text[at], piece->range.end - at, &size);
            draw_cells(self, now, &text[at], size, count);
        }
        at += size;
    }
}

static void draw_row(app *self, drawing *now) {
    const blk_frame_row *row = &now->frame->rows[now->row];
    char number[GUTTER_BYTES] = "       ";
    blk_fold fold = {.is_collapsed = 0};
    const bool has_fold = fold_of(self, row->line, &fold);
    if (row->row_in_line == 0) {
        const char *arrow = fold.is_collapsed == 1 ? "\xE2\x96\xB8" : "\xE2\x96\xBE";
        (void)snprintf(number, sizeof(number), "%6u%s", row->line + 1U, has_fold ? arrow : " ");
    }
    now->guide = now->guide_end;
    while (now->guide_end < self->guides_count && self->guides[now->guide_end].row <= row->row) {
        now->guide_end += 1;
    }
    draw_style(self, NUMBER_COLOUR, false, false);
    bytes_text(&self->screen, number);
    now->column = 0;
    for (uint64_t blank = 0; blank < row->start_width; blank += 1) {
        draw_blank(self, now, TEXT_COLOUR, false, false);
    }
    for (uint32_t index = 0; index < row->pieces_count; index += 1) {
        draw_piece(self, now, &now->frame->pieces[row->pieces + index]);
    }
    // After the end, a cursor or the line break of a selection.
    bool is_selected = false;
    bool is_cursor = false;
    marks_of(now, row->bytes, &is_selected, &is_cursor);
    if (is_selected || is_cursor) {
        draw_blank(self, now, TEXT_COLOUR, is_selected, is_cursor);
    }
    if (has_fold && fold.is_collapsed == 1 && (row->flags & BLK_FRAME_ROW_IS_LAST) != 0) {
        draw_style(self, NUMBER_COLOUR, false, false);
        draw_cells(self, now, (const uint8_t *)" ", 1, 1);
        draw_cells(self, now, (const uint8_t *)"\xE2\x8B\xAF", 3, 1); // What is hidden.
    }
    // A line that is blank has the guides of the ones around it.
    while (now->guide < now->guide_end && self->guides[now->guide_end - 1U].x >= now->column) {
        draw_blank(self, now, TEXT_COLOUR, false, false);
    }
}

static void draw_state(app *self) {
    blk_place place = {.byte = 0};
    blk_place start = {.byte = 0};
    uint64_t line_start = 0;
    uint64_t line_end = 0;
    (void)blk_text_place(app_text(self), self->selections[0].cursor, &place);
    line_range(self, place.line, &line_start, &line_end);
    (void)blk_text_place(app_text(self), line_start, &start);
    draw_code(self, "\x1b[0;48;2;49;50;68;38;2;205;214;244m ");
    bytes_text(&self->screen, self->path);
    bytes_text(&self->screen, content_now(self) != self->saved_content ? " +  " : "    ");
    bytes_number(&self->screen, place.line + 1U);
    bytes_text(&self->screen, ":");
    bytes_number(&self->screen, place.unit - start.unit + 1U);
    if (self->selections_count > 1U) {
        bytes_text(&self->screen, "  ");
        bytes_number(&self->screen, self->selections_count);
        bytes_text(&self->screen, " cursors");
    }
    bytes_text(&self->screen, "  ");
    bytes_text(&self->screen, self->message);
    draw_code(self, "\x1b[K\x1b[0m");
}

// The guides of the rows of a frame.
static void guides_read(app *self, const blk_frame *frame) {
    self->guides_count = 0;
    if (frame->rows_count == 0) return;
    blk_guides guides = {.size = sizeof(guides),
        .flags = BLK_GUIDES_INDENTS | BLK_GUIDES_LIGHT_INDENT,
        .row_first = frame->rows[0].row,
        .rows_count = frame->rows_count,
        .guides = self->guides,
        .guides_max = GUIDES_MAX};
    if (blk_view_guides(self->view, &guides) == BLK_OK) self->guides_count = guides.guides_count;
}

static void draw(app *self) {
    screen_size(self);
    selections_read(self);
    blk_frame frame = {.size = sizeof(frame)};
    blk_result result = blk_view_frame(self->view, &frame);
    while (result == BLK_NEEDS_WIDTHS) {
        widths_give(self);
        result = blk_view_frame(self->view, &frame);
    }
    if (result != BLK_OK) return;
    self->is_late = frame.is_late != 0;
    guides_read(self, &frame);
    self->screen.count = 0;
    draw_code(self, "\x1b[?25l\x1b[H");
    uint64_t cursor_row = UINT64_MAX;
    uint64_t cursor_column = 0;
    drawing now = {.frame = &frame,
        .first = frame.scroll_left,
        .end = (uint64_t)frame.scroll_left +
               (self->columns > GUTTER ? self->columns - GUTTER : 1U)};
    for (uint32_t index = 0; index + 1U < self->rows; index += 1) {
        now.row = index;
        now.cursor = UINT64_MAX;
        if (index < frame.rows_count) draw_row(self, &now);
        if (now.cursor >= now.first && now.cursor <= now.end) {
            cursor_row = index;
            cursor_column = now.cursor - now.first;
        }
        draw_code(self, "\x1b[0m\x1b[K\r");
        bytes_text(&self->screen, "\n");
    }
    draw_state(self);
    if (!self->is_terminal) return;
    // The terminal shows the first cursor, if it is on the screen.
    if (cursor_row != UINT64_MAX) {
        bytes_text(&self->screen, "\x1b[");
        bytes_number(&self->screen, cursor_row + 1U);
        bytes_text(&self->screen, ";");
        bytes_number(&self->screen, cursor_column + GUTTER + 1U);
        bytes_text(&self->screen, "H\x1b[?25h");
    }
    screen_write(self);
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
    if (code == 1 || code == 7) run_kind(self, BLK_DO_HOME, selecting);
    if (code == 4 || code == 8) run_kind(self, BLK_DO_END, selecting);
    if (code == 3) {
        if ((mods & MOD_CTRL) != 0) {
            run_way(self, BLK_DO_WORD_DELETE_RIGHT, 0, BLK_WORD_END);
        } else {
            run_kind(self, BLK_DO_DELETE_RIGHT, 0);
        }
    }
    if (code == 5) run_kind(self, BLK_DO_UP, selecting | BLK_HOW_PAGED);
    if (code == 6) run_kind(self, BLK_DO_DOWN, selecting | BLK_HOW_PAGED);
    if (code == 200) self->is_pasting = true;
}

static void wheel(app *self, bool is_up) {
    blk_view_info info = {.size = sizeof(info)};
    while (blk_view_info_get(self->view, &info) == BLK_NEEDS_WIDTHS) widths_give(self);
    const uint64_t before = info.scroll_top > 3U ? info.scroll_top - 3U : 0;
    const uint64_t top = is_up ? before : info.scroll_top + 3U;
    while (blk_view_scroll_set(self->view, top, info.scroll_left) == BLK_NEEDS_WIDTHS) {
        widths_give(self);
    }
}

// A click, a drag or the wheel, as `ESC [ < button ; x ; y M`.
static void key_mouse(app *self, uint32_t button, uint32_t x, uint32_t y, bool is_press) {
    if (button == 64U || button == 65U) {
        wheel(self, button == 64U);
        return;
    }
    if ((button & 3U) != 0 || y < 1U || y >= self->rows) return;
    if (!is_press) {
        self->is_dragging = false;
        return;
    }
    const bool is_gutter = x <= GUTTER;
    const int32_t left = x > GUTTER ? (int32_t)(x - GUTTER - 1U) : 0;
    blk_view_hit hit = {.size = sizeof(hit)};
    while (blk_view_hit_get(self->view, left, (int32_t)(y - 1U), &hit) == BLK_NEEDS_WIDTHS) {
        widths_give(self);
    }
    const bool is_drag = (button & 32U) != 0;
    const bool is_alt = (button & 8U) != 0;
    const bool is_shift = (button & 4U) != 0;
    blk_fold fold;
    const uint32_t line = (uint32_t)line_of(self, hit.place);
    while (is_gutter && folds_step(self)) continue;
    if (is_gutter && !is_drag && fold_of(self, line, &fold)) {
        const blk_folds_press press = {.size = sizeof(press),
            .line = line,
            .where = BLK_FOLDS_PRESS_ICON,
            .is_around = is_alt ? 1U : 0U,
            .is_recursive = is_shift ? 1U : 0U};
        (void)blk_folds_press_do(self->folds, &press);
        return;
    }
    blk_editor_command command = {
        .size = sizeof(command), .kind = BLK_DO_MOVE_TO, .place = hit.place, .aside = hit.aside};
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
        if (in[1] == 'z') {
            self->is_wrapping = !self->is_wrapping;
            view_settings_give(self);
        }
        if (in[1] == 'f') folds_run(self, BLK_FOLDS_DO_TOGGLE);
        if (in[1] == '0') folds_run(self, BLK_FOLDS_DO_FOLD_ALL);
        if (in[1] == 'j') folds_run(self, BLK_FOLDS_DO_UNFOLD_ALL);
        return 2; // Alt with another letter: nothing.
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
    // A command may leave a cursor in something that is folded, as undo does.
    (void)blk_folds_reveal(self->folds);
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

// Whether more keys come before some time.
static bool keys_wait(int milliseconds) {
    struct pollfd input = {.fd = STDIN_FILENO, .events = POLLIN};
    return poll(&input, 1, milliseconds) > 0;
}

// Starting ---------------------------------------------------------------------------------------

_Noreturn static void fail(const char *what, blk_result result) {
    (void)fprintf(stderr, "blinky_terminal: %s (%d)\n", what, result);
    exit(1);
}

// The language of the file, and the colours of its lines.
static void language_open(app *self, const bytes *text) {
    const blk_grammar *grammars[GRAMMARS_MAX];
    const uint32_t count = blk_grammars_all(grammars, GRAMMARS_MAX);
    blk_result result = blk_languages_create(&allocator, grammars, count, &self->languages);
    if (result != BLK_OK) fail("cannot make the languages", result);
    blk_lexer *lexer = NULL;
    result = blk_lexer_create(&allocator, self->languages, &lexer);
    if (result != BLK_OK) fail("cannot make the lexer", result);
    uint64_t first_end = 0;
    while (first_end < text->count && text->data[first_end] != '\n') first_end += 1;
    self->language = BLK_LANGUAGE_UNKNOWN;
    result = blk_lexer_language_of_file(lexer, (const uint8_t *)self->path, strlen(self->path),
        text->data, first_end, &self->language);
    blk_lexer_destroy(lexer);
    if (result != BLK_OK) return;
    (void)blk_editor_language_set(self->editor, self->languages, self->language);
    const blk_document_colours_options line_colours = {.size = sizeof(line_colours),
        .language = self->language,
        .allocator = allocator,
        .languages = self->languages,
        .document = self->document};
    result = blk_document_colours_create(&line_colours, &self->colours);
    if (result != BLK_OK) fail("cannot make the line colours", result);
    (void)blk_editor_colours_set(self->editor, self->colours);
}

// How each line starts, for the guides and the folds.
static void folds_open(app *self) {
    const blk_document_indents_options indents = {.size = sizeof(indents),
        .language = self->language,
        .allocator = allocator,
        .document = self->document,
        .languages = self->languages};
    blk_result result = blk_document_indents_create(&indents, &self->indents);
    if (result != BLK_OK) fail("cannot make the indentation", result);
    (void)blk_editor_indents_set(self->editor, self->indents);
    const blk_folds_options options = {
        .size = sizeof(options), .allocator = allocator, .editor = self->editor};
    result = blk_folds_create(&options, &self->folds);
    if (result != BLK_OK) fail("cannot make the folds", result);
}

static void view_open(app *self) {
    blk_view_options options = {
        .size = sizeof(options), .allocator = allocator, .editor = self->editor};
    blk_view_settings_usual(&options.settings);
    options.settings.width = 1;
    options.settings.height = 1;
    options.settings.row_height = 1;
    options.settings.narrow = 1;
    options.settings.wide = 2;
    options.settings.control = 1;
    const blk_result result = blk_view_create(&options, &self->view);
    if (result != BLK_OK) fail("cannot make the view", result);
    view_settings_give(self);
}

static void app_open(app *self) {
    bytes text = {.data = NULL};
    if (!file_read(self->path, &text)) {
        (void)fprintf(stderr, "blinky_terminal: cannot read %s: %s\n", self->path, strerror(errno));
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
    language_open(self, &text);
    free(text.data);
    folds_open(self);
    view_open(self);
    selections_read(self);
}

static void app_close(app *self) {
    blk_folds_destroy(self->folds);
    blk_view_destroy(self->view);
    blk_editor_destroy(self->editor);
    blk_document_indents_destroy(self->indents);
    if (self->colours != NULL) blk_document_colours_destroy(self->colours);
    if (blk_document_destroy(self->document) != BLK_OK) fail("the document is busy", BLK_BUSY);
    blk_languages_destroy(self->languages);
    free(self->screen.data);
    free(self->clipboard.data);
    free(self->paste.data);
}

// While nobody writes: the colours that are late, the folds after an edit, and the lines that
// nobody saw. Whether there is something new to draw.
static bool rest(app *self) {
    while (!keys_wait(0)) {
        if (self->is_late) return true;
        if (folds_are_stale(self)) {
            if (folds_step(self)) continue;
            (void)blk_folds_reveal(self->folds);
            return true;
        }
        if (blk_view_step(self->view) == 1U) return false;
        blk_letter_width letter;
        if (blk_view_widths_missing(self->view, &letter, 1) > 0) widths_give(self);
    }
    return false;
}

static bool arguments_read(app *self, int count, char **arguments) {
    *self = (app){.rows = 24, .columns = 80, .is_wrapping = true};
    if (count == 4 && strcmp(arguments[1], "--show") == 0) {
        char *rest_of = NULL;
        const unsigned long columns = strtoul(arguments[2], &rest_of, 10);
        const unsigned long rows = *rest_of == 'x' ? strtoul(&rest_of[1], NULL, 10) : 0;
        if (columns < 10 || columns > 1000 || rows < 3 || rows > 500) return false;
        self->is_shown = true;
        self->columns = (uint32_t)columns;
        self->rows = (uint32_t)rows;
    } else if (count != 2) {
        return false;
    }
    self->path = arguments[count - 1];
    return true;
}

int main(int count, char **arguments) {
    static app self;
    if (!arguments_read(&self, count, arguments)) {
        (void)fprintf(stderr, "usage: blinky_terminal [--show COLUMNSxROWS] FILE\n");
        return 2;
    }
    // For the width of the letters.
    if (setlocale(LC_CTYPE, "C.UTF-8") == NULL) (void)setlocale(LC_CTYPE, "");
    app_open(&self);
    self.is_terminal = !self.is_shown && isatty(STDIN_FILENO) != 0 && isatty(STDOUT_FILENO) != 0;
    if (self.is_terminal) terminal_raw();
    if (self.is_terminal || self.is_shown) draw(&self);
    while (!self.is_quitting) {
        while (self.is_terminal && rest(&self)) draw(&self);
        const ssize_t got = read(
            STDIN_FILENO, &self.input[self.input_count], (size_t)(INPUT_BYTES - self.input_count));
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) {
            keys(&self, true); // The end of the input: what is left goes as it is.
            break;
        }
        self.input_count += (uint64_t)got;
        self.message[0] = '\0';
        keys(&self, false);
        // What is left is a sequence that is not whole, or Escape alone.
        if (self.input_count > 0 && !(self.is_terminal && keys_wait(30))) keys(&self, true);
        if (self.is_terminal) draw(&self);
    }
    if (self.is_shown) {
        while (folds_step(&self)) continue;
        draw(&self);
        bytes_text(&self.screen, "\n");
        screen_write(&self);
    }
    app_close(&self);
    return 0;
}

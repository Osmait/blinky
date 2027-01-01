// A code editor in a terminal: what an app does with Blinky. `terminal_server.c` has the process of
// its language server, and an app without one needs only `blinky.h`.
//
//     blinky_terminal [--vim] [--server COMMAND] FILE
//     blinky_terminal [--vim] [--server COMMAND] --show COLUMNSxROWS FILE
//
// Ctrl+S saves and Ctrl+Q quits. The keys of the editor are the usual ones: the arrows with Shift
// select, with Ctrl they go by words, Alt+Up and Alt+Down move lines, Ctrl+Alt+Up and Ctrl+Alt+Down
// add cursors, and Alt with the mouse adds one too. Ctrl+Z, Ctrl+Y, Ctrl+A, Ctrl+C, Ctrl+X, Ctrl+V,
// Ctrl+K deletes lines, Ctrl+L selects them, Ctrl+J joins them, Ctrl+/ comments them, Ctrl+U goes
// back to the cursors before, Ctrl+D adds the next match of the selection or of the word, and
// Escape leaves one cursor.
//
// Ctrl+F finds and Ctrl+R replaces, in the last line of the screen. There Tab goes from one text to
// the other, Enter goes to the next match or replaces it, Up and Down go through the matches, and
// Alt+A replaces all. Alt+C, Alt+W, Alt+R and Alt+P are for the case, whole words, a pattern and
// keeping the case, Alt+L searches only in the selection, and Alt+Enter selects every match. F3
// goes to the next one, also with the line closed.
//
// With clangd, zls, rust-analyzer or gopls, the proposals open while somebody writes: Up and Down
// go through them, Enter or Tab accepts one, and Ctrl+Space asks for them. Tab goes to the next
// place of a snippet. What is wrong is underlined, F8 goes to the next problem, F12 to where a name
// is defined, and Alt+H says what it is. `--server` runs another one, and `--server none` runs
// none.
//
// With `--vim` the keys are the ones of Vim: `:w` and Ctrl+S save, `:q` quits, `gd` and Ctrl+] go
// to a definition, `K` says what a name is, `[d` and `]d` go through the problems, and `zo`, `zc`,
// `za`, `zR` and `zM` are for the folds. The proposals have the same keys as without it.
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
#include "blinky_lsp.h"
#include "blinky_vim.h"
#include "terminal_file.h"
#include "terminal_mode.h"
#include "terminal_server.h"

#include <errno.h>
#include <fcntl.h>
#include <locale.h>
#include <poll.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>

#define CURSORS_MAX 1024U
#define GRAMMARS_MAX 128U
#define ROOM_BYTES 1048576U       // Over the text, and with it what undo keeps, before a reserve.
#define UNDO_BYTES_MAX 268435456U // Of one reserve for undo.
#define EDITS_MIN 16384U          // Of one command, also in a small file: it may change every line.
#define STEPS_LETTERS 1048576U    // Undo has an edit for each letter up to here, of 32 bytes.
#define TAB_SIZE 4U               // Of a file that does not say another one.
#define COLOUR_LINES_WAITED 100000U // That a key may colour before it goes on without tokens.
#define GUTTER 7U                   // The number of a line, and the arrow of a fold.
#define GUTTER_BYTES 24U
#define INPUT_BYTES 65536U
#define GUIDES_MAX 4096U
#define SHOWN_ROWS_MAX 512U
#define FIND_BYTES 4096U
#define FIND_WORK 65536U  // Steps of a search in each frame, which are some milliseconds.
#define FIND_KEY_STEPS 4U // That a key waits for. The others come while nobody writes.

// Memory -----------------------------------------------------------------------------------------

#ifdef __linux__
#define MEMORY_PAGED_MIN (1U << 17U) // Blocks from here on have pages of their own.
#define MEMORY_HUGE_MIN (1U << 26U)  // And from here on, large ones.
#endif

/// Most of a block is never written. With the pages of 2 MB, which Linux gives by itself, one byte
/// of it would take as much. It is only advice, so nothing happens if the system does not take it.
static void memory_small_pages(void *memory, uint64_t size_bytes) {
#ifdef __linux__
    if (size_bytes < MEMORY_PAGED_MIN || size_bytes >= MEMORY_HUGE_MIN) return;
    const uintptr_t page = (uintptr_t)sysconf(_SC_PAGESIZE);
    const uintptr_t skipped = (page - ((uintptr_t)memory % page)) % page;
    const uint64_t whole = (size_bytes - skipped) / page * page;
    (void)madvise((uint8_t *)memory + skipped, (size_t)whole, MADV_NOHUGEPAGE);
#else
    (void)memory;
    (void)size_bytes;
#endif
}

static void *memory_take(void *context, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    // In 32 bits a document may ask for more than what a size can say.
    if (size_bytes > SIZE_MAX - alignment_bytes) return NULL;
    const uint64_t rounded = (size_bytes + alignment_bytes - 1U) / alignment_bytes *
                             alignment_bytes;
    void *memory = aligned_alloc((size_t)alignment_bytes, (size_t)rounded);
    if (memory != NULL) memory_small_pages(memory, rounded);
    return memory;
}

static void memory_give(
    void *context, void *memory, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    (void)size_bytes;
    (void)alignment_bytes;
    free(memory);
}

static const blk_allocator allocator = {.allocate = memory_take, .release = memory_give};

_Noreturn static void fail(const char *what, blk_result result) {
    (void)fprintf(stderr, "blinky_terminal: %s (%s)\n", what, blk_result_name(result));
    exit(1);
}

static void *grow(void *memory, uint64_t size_bytes) {
    void *grown = size_bytes <= SIZE_MAX ? realloc(memory, (size_t)size_bytes) : NULL;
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
    if (count > to->max - to->count) {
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

// One of the two texts of find. The cursor is always at its end.
typedef struct find_field {
    uint8_t text[FIND_BYTES];
    uint32_t count;
    bool is_taken; // All of it is selected: what is written goes instead.
} find_field;

typedef struct find_box {
    blk_finding *finding;
    find_field fields[2]; // What is searched, and what is written instead.
    uint32_t at;          // The one that has the keys.
    uint32_t flags;       // BLK_FINDING_REGEX and the ones after it.
    bool is_open;
    bool is_busy;  // It has steps left.
    bool is_stale; // The text changed, so it has to search again.
} find_box;

#define PROBLEMS_MAX 1024U
#define PROPOSALS_MAX 10000U // The usual limit of the core.
#define POPUP_LINES 10U
#define POPUP_CELLS 60U
#define DOTS "\xE2\x80\xA6" // Three of them in one letter.
#define ANSWER_MS 10000     // That a run without a terminal waits for a server.
#define LOOK_MS 2000        // Between two looks at whether the file is still there.
#define REST_MS 1000U       // That the import of a proposal may take, once it went in.
#define DRAG_ROWS 30U // The fewest that a drag out of the text goes each second, as in Monaco.

// What the server says that is wrong, and where it is now.
typedef struct problem {
    blk_mark mark;
    uint32_t severity;
    uint32_t message; // In `messages`.
    uint32_t message_bytes;
} problem;

// Another edit of a proposal, as the `#include` of a name.
typedef struct extra {
    uint32_t proposal;
    uint32_t text; // In `extras_text`.
    uint32_t text_bytes;
    bool is_wrong; // The server gave edits that cannot be made, and this is instead of them.
    blk_unit_range range;
} extra;

// A proposal as the server said it, to ask for the rest of it. Empty if there is no more to know.
typedef struct offered {
    uint32_t start; // In `items_text`.
    uint32_t bytes;
} offered;

// What the language server is for.
typedef struct assist {
    server link;
    const char *command; // NULL for the usual one of the file.
    const char *language;
    uint32_t document; // Its number in the client, or zero.
    uint64_t version;  // The one that the server has.
    bool waits_problems;
    blk_decorations *marks;
    problem problems[PROBLEMS_MAX];
    uint32_t problems_count;
    bytes messages;
    blk_picks *picks;
    blk_completion *completion;
    uint32_t asked;         // The request of the core that the server has or had.
    uint32_t request;       // The same, as the client counts it, or zero if nobody waits.
    blk_snapshot *snapshot; // The text of when it was asked.
    extra *extras;
    uint32_t extras_count;
    uint32_t extras_max;
    bytes extras_text;
    // What the server has only when it is asked for one proposal, as the edit of its import.
    offered items[PROPOSALS_MAX];
    uint32_t items_count;
    bytes items_text;
    blk_snapshot *items_of; // The text of when they were asked.
    uint32_t rest;          // The request for the rest of one, or zero.
    uint32_t rest_of;       // Which one.
    bool has_rest_failed;
    bool is_rest_late; // That one is in the text already, since this moment.
    uint64_t rest_since;
    uint32_t question; // The definition or the words that somebody waits for, or zero.
    bytes words;       // What Alt+H says, until the next key.
} assist;

// Some lines over the text: the proposals, or what Alt+H says.
typedef struct popup {
    bytes text;
    uint32_t ends[POPUP_LINES];
    uint32_t count;
    uint32_t selected; // Or UINT32_MAX.
} popup;

// What says that a file is the one that was read, without reading it again. Zeros if there is none.
typedef struct file_stamp {
    int64_t seconds; // When it was written.
    int64_t nanoseconds;
    int64_t size_bytes;
} file_stamp;

typedef struct app {
    const char *path;
    blk_document *document;
    blk_editor *editor;
    blk_languages *languages; // NULL without a language, as the next one.
    blk_document_colours *colours;
    blk_document_indents *indents;
    blk_folds *folds;
    blk_view *view;
    find_box find;
    assist help;
    popup popup;
    uint32_t language;
    uint32_t tab_size;
    bool has_tabs; // Tab writes one.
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
    file_stamp stamp; // Of the file, when somebody looked at it the last time.
    bytes screen;
    bytes line;                   // The last line of the screen, until it is known what fits.
    bytes shown[SHOWN_ROWS_MAX];  // What each row of the terminal has. Empty if nobody knows.
    blk_guide guides[GUIDES_MAX]; // The ones of the last frame.
    uint32_t guides_count;
    char message[1024];
    // The clipboard of the app: one piece for each cursor that copied.
    bytes clipboard;
    uint64_t pieces_end[CURSORS_MAX];
    uint32_t pieces_count;
    bool clipboard_is_line; // Copied whole, without a selection.
    // The keys of Vim, or NULL.
    blk_vim *vim;
    uint32_t vim_window;
    uint32_t vim_copied; // BLK_VIM_CHARS and the others, of the clipboard.
    bool has_vim;
    bool is_quitting;
    bool quit_asked;
    bool is_replaced; // The file has bytes that are not UTF-8, and the text does not.
    bool is_foreign;  // Somebody else wrote the file after it was read or saved.
    bool is_gone;     // Somebody else deleted it, and the text is the only copy.
    bool save_asked;
    bool is_dragging;
    // The mouse with the button down. The terminal says nothing more while it is still.
    uint32_t drag_x;
    uint32_t drag_y;
    bool is_drag_top; // It started in the first row, and did not leave it yet.
    bool is_drag_out; // It is out of the text, which goes to that side.
    uint64_t drag_since;
    uint64_t undo_bytes; // The next reserve for undo.
    // Keys that came in two reads, and a paste that goes on.
    uint8_t input[INPUT_BYTES];
    uint64_t input_count;
    bool is_pasting;
    bytes paste;
} app;

static void widths_give(app *self);
static void state_put(const app *self, bytes *to);
static uint32_t path_start(const uint8_t *path, uint32_t path_bytes, uint32_t room);
static void vim_follow(app *self, bool is_jump);
static void find_follow(app *self, bool is_edited);
static void text_changed(app *self);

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

// Whether closing loses something: what was written here, or all of it if the file was deleted.
static bool is_unsaved(const app *self) {
    return content_now(self) != self->saved_content || self->is_gone;
}

// Its texts are there until the next key.
static blk_vim_state vim_state(const app *self) {
    blk_vim_state state = {.size = sizeof(state)};
    (void)blk_vim_state_get(self->vim, self->vim_window, &state);
    return state;
}

// What was asked before an edit is asked again after it.
static void edited(app *self) {
    self->quit_asked = false;
    self->save_asked = false;
}

// More room for undo, twice as much each time. Past the most, the oldest is forgotten.
static void undo_reserve(app *self) {
    if (self->undo_bytes >= UNDO_BYTES_MAX) return;
    if (blk_document_reserve(self->document, self->undo_bytes) != BLK_OK) return;
    self->undo_bytes *= 2U;
}

static uint64_t clock_ms(void) {
    struct timespec now = {.tv_sec = 0};
    // Its header is a private one of the system. NOLINTNEXTLINE(misc-include-cleaner)
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return ((uint64_t)now.tv_sec * 1000U) + ((uint64_t)now.tv_nsec / 1000000U);
}

// What a command lacked, and as much again for the ones after it. False if there is no such room.
static bool room_reserve(app *self, uint64_t missing_bytes) {
    if (missing_bytes == 0) return false; // More room does not help it.
    return blk_document_reserve(self->document, missing_bytes * 2U) == BLK_OK ||
           blk_document_reserve(self->document, missing_bytes) == BLK_OK;
}

// Tries a command until it ends, and gives it what it asks for: widths, colours or memory. Each
// letter of the keyboard is a command of its own, so a text may go in up to one that is refused,
// and only the ones after `text_done` are tried again.
static blk_result run_whole(app *self, blk_editor_command rest, blk_editor_answer *said) {
    bool has_waited = false; // For the colours of this letter, or of the whole command.
    bool has_grown = false;
    for (;;) {
        blk_editor_answer answer = {.size = sizeof(answer)};
        const blk_result result = blk_editor_do(self->editor, &rest, &answer);
        text_changed(self);
        answer.is_edited |= said->is_edited; // By any of its turns.
        *said = answer;
        if (answer.text_done > 0) {
            has_waited = false;
            has_grown = false;
        }
        const uint32_t next = blk_editor_command_next(&rest, result, &answer);
        if (next == BLK_NEXT_WIDTHS) {
            widths_give(self);
        } else if (next == BLK_NEXT_COLOURS) {
            // The line colours go on, as far as a key may wait, and else it goes on without them.
            const bool is_ready = !has_waited &&
                                  blk_document_colours_run(self->colours, COLOUR_LINES_WAITED) != 0;
            if (!is_ready) rest.flags |= BLK_HOW_WITHOUT_TOKENS;
            has_waited = true;
        } else if (next == BLK_NEXT_ROOM && !has_grown) {
            // It is full, or a snapshot holds what could be used again.
            if (!room_reserve(self, answer.missing_bytes)) return result;
            has_grown = true;
        } else {
            // Before a key has to forget the oldest undo.
            if (answer.is_almost_full == 1U) undo_reserve(self);
            return result;
        }
    }
}

// What a person can do about it is another thing for each limit.
static const char *full_name(uint32_t limit_full) {
    if (limit_full == BLK_FULL_LINE) return "A line is too long";
    if (limit_full == BLK_FULL_SORT_LINES) return "Too many lines to sort";
    if (limit_full == BLK_FULL_FIND) return "The selection is too long to search";
    if (limit_full == BLK_FULL_UNDO_STEPS) return "Too many changes to undo them";
    if (limit_full == BLK_FULL_EDITS) return "Too many changes at once";
    return "Too much";
}

static blk_result run(app *self, const blk_editor_command *command) {
    blk_editor_answer said = {.size = sizeof(said)};
    const blk_result result = run_whole(self, *command, &said);
    const bool is_edited = said.is_edited == 1U;
    if (result == BLK_LIMIT_REACHED || result == BLK_SNAPSHOT_HOLDS_MEMORY) {
        (void)snprintf(self->message, sizeof(self->message), "%s", full_name(said.limit_full));
    }
    selections_read(self);
    if (is_edited) edited(self);
    if (self->find.is_open) find_follow(self, is_edited);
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

static bool run_text(app *self, uint32_t kind, uint32_t flags, const uint8_t *text, uint64_t size) {
    const blk_editor_command command = {
        .size = sizeof(command), .kind = kind, .flags = flags, .text = text, .text_bytes = size};
    return run(self, &command) == BLK_OK;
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

#define LETTER_WRONG UINT32_MAX

// How many bytes the letter at the start of some bytes has. Zero if its end is not there, and
// LETTER_WRONG if no letter of UTF-8 is so.
static uint32_t letter_size(const uint8_t *in, uint64_t count) {
    const uint8_t first = in[0];
    if (first < 0x80U) return 1;
    if (first < 0xC2U || first > 0xF4U) return LETTER_WRONG;
    const uint32_t size = first >= 0xF0U ? 4 : first >= 0xE0U ? 3 : 2;
    // The second byte of these four says that it is not written longer than needed, that it is not
    // half of a pair of UTF-16, and that it is not after the last one that there is.
    uint8_t least = first == 0xE0U ? 0xA0U : first == 0xF0U ? 0x90U : 0x80U;
    uint8_t most = first == 0xEDU ? 0x9FU : first == 0xF4U ? 0x8FU : 0xBFU;
    for (uint32_t at = 1; at < size; at += 1) {
        if (at >= count) return 0;
        if (in[at] < least || in[at] > most) return LETTER_WRONG;
        least = 0x80U;
        most = 0xBFU;
    }
    return size;
}

static bool is_utf8(const uint8_t *text, uint64_t text_bytes) {
    uint64_t at = 0;
    while (at < text_bytes) {
        const uint32_t size = letter_size(&text[at], text_bytes - at);
        if (size == 0 || size == LETTER_WRONG) return false;
        at += size;
    }
    return true;
}

// Goes over the characters of some letters, and says how many cells each one adds. What is joined
// to the one before adds none, which is what most terminals do.
typedef struct cells {
    bool is_joined; // After U+200D.
    bool is_flag;   // After the first half of a flag.
    uint32_t point; // The last one.
} cells;

// The number of the letter that has these bytes.
static uint32_t letter_point(const uint8_t *text, uint32_t size) {
    uint32_t point = size == 1 ? text[0] : text[0] & (0x7FU >> size);
    for (uint32_t at = 1; at < size; at += 1) point = (point << 6U) | (text[at] & 0x3FU);
    return point;
}

// Whether a terminal obeys it, and does not paint it. U+009B is an `ESC [` in one letter.
static bool is_order(uint32_t point) {
    return point < 0x20U || (point >= 0x7FU && point < 0xA0U);
}

// The bytes of the next character, and how many cells it adds. One that is an order has one, for
// the `?` that is painted in its place.
static uint32_t cells_next(cells *self, const uint8_t *text, uint64_t text_bytes, uint32_t *size) {
    const uint8_t first = text[0];
    uint32_t count = 1;
    if (first >= 0xC0U) count = first >= 0xF0U ? 4 : first >= 0xE0U ? 3 : 2;
    if (count > text_bytes) count = (uint32_t)text_bytes;
    const uint32_t point = letter_point(text, count);
    *size = count;
    const bool is_half = point >= 0x1F1E6U && point <= 0x1F1FFU;
    const bool is_tone = point >= 0x1F3FBU && point <= 0x1F3FFU;
    const bool adds_none = self->is_joined || is_tone || (is_half && self->is_flag);
    self->point = point;
    self->is_joined = point == 0x200DU;
    self->is_flag = is_half && !self->is_flag;
    if (is_order(point)) return 1;
    if (adds_none) return 0;
    if (is_half) return 2;
    const int width = wcwidth((int)point);
    return width > 0 ? (uint32_t)width : 0;
}

// How many bytes of a text fit in some cells, and how many cells they take.
static uint32_t letters_fit(
    const uint8_t *text, uint32_t text_bytes, uint32_t room, uint32_t *taken) {
    cells walk = {.is_joined = false};
    uint32_t at = 0;
    *taken = 0;
    while (at < text_bytes) {
        uint32_t size = 0;
        const uint32_t count = cells_next(&walk, &text[at], text_bytes - at, &size);
        if (*taken + count > room) break;
        *taken += count;
        at += size;
    }
    return at;
}

// Puts a text that comes from somebody else, as the name of a file or what a server says. A tab is
// a blank, and what is an order, or is not UTF-8, is `?`.
static void letters_put(bytes *to, const uint8_t *text, uint64_t text_bytes) {
    for (uint64_t at = 0; at < text_bytes;) {
        const uint32_t size = letter_size(&text[at], text_bytes - at);
        const bool is_letter = size != 0 && size != LETTER_WRONG;
        if (text[at] == '\t') {
            bytes_text(to, " ");
        } else if (!is_letter || is_order(letter_point(&text[at], size))) {
            bytes_text(to, "?");
        } else {
            bytes_put(to, &text[at], size);
        }
        at += is_letter ? size : 1U;
    }
}

// Gives the view the letters whose width it asked for.
static void widths_give(app *self) {
    blk_letter_width letters[64];
    uint32_t count = blk_view_widths_missing(self->view, letters, 64);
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

// Find and replace -------------------------------------------------------------------------------

#define LOOK_MATCH 1U
#define LOOK_CURRENT 2U
#define LOOK_SCOPE 3U

// Goes on with what find has to do, for a while or to the end.
static void find_step(app *self, bool is_to_end) {
    find_box *box = &self->find;
    for (uint32_t step = 0; is_to_end || step < FIND_KEY_STEPS; step += 1) {
        if (!box->is_busy && box->is_stale) {
            box->is_stale = false;
            box->is_busy = blk_finding_do(box->finding, BLK_FINDING_SEARCH, 0) == BLK_OK;
        }
        if (!box->is_busy) break;
        box->is_busy = blk_finding_step(box->finding, FIND_WORK) == 0;
        text_changed(self);
    }
    if (!box->is_busy) (void)blk_folds_reveal(self->folds);
}

// After a command that is not of the box.
static void find_follow(app *self, bool is_edited) {
    (void)blk_finding_moved(self->find.finding);
    if (is_edited) self->find.is_stale = true;
    find_step(self, !self->is_terminal);
}

// Replaces. All of them or none, so if the document has no room it is done again when it has.
static void find_replace(app *self, uint32_t command) {
    find_box *box = &self->find;
    blk_finding_state state = {.size = sizeof(state)};
    for (uint32_t turn = 0; turn < 2U; turn += 1) {
        box->is_busy = blk_finding_do(box->finding, command, 0) == BLK_OK;
        if (!box->is_busy) return;
        find_step(self, true); // Nobody else edits before it ends.
        (void)blk_finding_get(box->finding, &state);
        if (state.result == BLK_OK || !room_reserve(self, state.missing_bytes)) break;
    }
    if (state.result != BLK_LIMIT_REACHED && state.result != BLK_SNAPSHOT_HOLDS_MEMORY) return;
    (void)snprintf(self->message, sizeof(self->message), "Too much: nothing was replaced");
}

static void find_do(app *self, uint32_t command) {
    find_box *box = &self->find;
    find_step(self, true); // Whatever was left.
    const uint32_t content = content_now(self);
    if (command == BLK_FINDING_REPLACE || command == BLK_FINDING_REPLACE_ALL) {
        find_replace(self, command);
    } else {
        if (blk_finding_do(box->finding, command, 0) != BLK_OK) return;
        box->is_busy = true;
        // The keys after it are for the cursors that it leaves.
        find_step(self, !self->is_terminal || command == BLK_FINDING_SELECT_ALL);
    }
    if (content_now(self) != content) edited(self);
    blk_completion_follow(self->help.completion);
}

// Tells the box what is written in it. `moving` is BLK_FINDING_MOVING or zero.
static void find_ask(app *self, uint32_t moving) {
    find_box *box = &self->find;
    find_step(self, true);
    const blk_finding_asked asked = {.size = sizeof(asked),
        .flags = box->flags | BLK_FINDING_LOOPING | moving,
        .text = {.text = box->fields[0].text, .text_bytes = box->fields[0].count},
        .replacement = {.text = box->fields[1].text, .text_bytes = box->fields[1].count}};
    box->is_busy = blk_finding_change(box->finding, &asked) == BLK_OK;
    find_step(self, !self->is_terminal);
}

// Opens the box, with the selection or the word at the cursor if it has to take it.
static void find_open(app *self, uint32_t at, bool is_seeded) {
    find_box *box = &self->find;
    blk_completion_cancel(self->help.completion);
    if (!box->is_open) {
        const blk_result result = blk_finding_open(box->finding, self->editor);
        if (result != BLK_OK) {
            (void)snprintf(self->message, sizeof(self->message), "Cannot find (%d)", result);
            return;
        }
        box->is_open = true;
        box->is_stale = false;
    }
    uint8_t seed[FIND_BYTES];
    uint32_t count = 0;
    const uint32_t flags = (box->flags & BLK_FINDING_REGEX) != 0 ? BLK_SEED_REGEX : 0U;
    if (is_seeded && blk_editor_seed(self->editor, flags, seed, FIND_BYTES, &count) == BLK_OK) {
        memcpy(box->fields[0].text, seed, count);
        box->fields[0].count = count;
    }
    box->at = at;
    box->fields[at].is_taken = box->fields[at].count > 0;
    find_ask(self, 0);
}

static void find_close(app *self) {
    find_step(self, true);
    blk_finding_close(self->find.finding);
    self->find.is_open = false;
}

// Goes to another match, and opens the box with what it had if it is closed.
static void find_go(app *self, uint32_t command) {
    if (!self->find.is_open) find_open(self, 0, self->find.fields[0].count == 0);
    if (self->find.is_open) find_do(self, command);
}

static void find_write(app *self, const uint8_t *text, uint64_t count) {
    find_field *field = &self->find.fields[self->find.at];
    if (field->is_taken) field->count = 0;
    field->is_taken = false;
    if (count > FIND_BYTES - field->count) {
        (void)snprintf(self->message, sizeof(self->message), "Too much");
        return;
    }
    if (count > 0) memcpy(&field->text[field->count], text, (size_t)count);
    field->count += (uint32_t)count;
    find_ask(self, self->find.at == 0 ? BLK_FINDING_MOVING : 0U);
}

static void find_delete(app *self) {
    find_field *field = &self->find.fields[self->find.at];
    if (field->is_taken) field->count = 0;
    while (field->count > 0) {
        field->count -= 1;
        if ((field->text[field->count] & 0xC0U) != 0x80U) break;
    }
    find_write(self, NULL, 0);
}

// Searches only in the selection, or in all the text again.
static void find_scope(app *self) {
    find_box *box = &self->find;
    find_step(self, true);
    blk_finding_state state = {.size = sizeof(state)};
    (void)blk_finding_get(box->finding, &state);
    const uint32_t flags = BLK_FINDING_MOVING;
    const blk_result result = (state.flags & BLK_FINDING_HAS_SCOPES) != 0
                                  ? blk_finding_scopes_set(box->finding, NULL, 0, flags)
                                  : blk_finding_scopes_take(
                                        box->finding, flags | BLK_FINDING_TRIMMED);
    box->is_busy = result == BLK_OK;
    find_step(self, !self->is_terminal);
}

// Alt with a letter, while the box is open.
static void find_alt(app *self, uint8_t letter) {
    uint32_t flag = 0;
    if (letter == 'c') flag = BLK_FINDING_MATCHING_CASE;
    if (letter == 'w') flag = BLK_FINDING_WHOLE_WORD;
    if (letter == 'r') flag = BLK_FINDING_REGEX;
    if (letter == 'p') flag = BLK_FINDING_KEEPING_CASE;
    if (flag != 0) {
        self->find.flags ^= flag;
        find_ask(self, BLK_FINDING_MOVING);
    }
    if (letter == 'l') find_scope(self);
    if (letter == 'a') find_do(self, BLK_FINDING_REPLACE_ALL);
    if (letter == '\r') {
        blk_finding_state state = {.size = sizeof(state)};
        find_do(self, BLK_FINDING_SELECT_ALL);
        (void)blk_finding_get(self->find.finding, &state);
        if (state.left_out > 0) {
            (void)snprintf(
                self->message, sizeof(self->message), "Without a cursor: %u", state.left_out);
        }
        find_close(self); // The keys are for the cursors now.
    }
}

// Whether a control key was for the box.
static bool find_control(app *self, uint8_t key) {
    find_box *box = &self->find;
    if (key == 0x06 || key == 0x12) {
        // As in Monaco, going on to replace keeps what the box has.
        find_open(self, key == 0x12 ? 1U : 0U, key == 0x06 || !box->is_open);
        return true;
    }
    if (!box->is_open) return false;
    switch (key) {
    case 0x08:
        box->fields[box->at].count = 0;
        find_write(self, NULL, 0);
        return true;
    case 0x09:
        box->fields[box->at].is_taken = false;
        box->at = 1U - box->at;
        box->fields[box->at].is_taken = box->fields[box->at].count > 0;
        return true;
    case 0x0D:
        find_do(self, box->at == 0 ? BLK_FINDING_NEXT : BLK_FINDING_REPLACE);
        return true;
    case 0x16:
        find_write(self, self->clipboard.data, self->clipboard.count);
        return true;
    case 0x7F:
        find_delete(self);
        return true;
    default:
        // Quitting, saving and undo are the same as always, and the others do nothing.
        return key != 0x11 && key != 0x13 && key != 0x19 && key != 0x1A;
    }
}

// The language server ----------------------------------------------------------------------------

#define LOOK_ERROR 4U
#define LOOK_WARNING 5U
#define ASKED_PROPOSALS 1U
#define ASKED_DEFINITION 2U
#define ASKED_WORDS 3U

static blk_piece piece_of(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

// After each command, with none left out: the server gets what changed.
static void text_changed(app *self) {
    assist *help = &self->help;
    blk_document_info info = {.size = sizeof(info)};
    (void)blk_document_info_get(self->document, &info);
    if (help->document == 0 || info.version == help->version) return;
    help->version = info.version;
    help->waits_problems = true;
    (void)blk_lsp_document_changed(help->link.lsp, help->document);
}

static bool question_ask(
    app *self, uint32_t method, uint64_t place, uint32_t tag, const char *json, uint32_t *request) {
    const assist *help = &self->help;
    if (!help->link.is_ready || help->document == 0) return false;
    if (blk_lsp_has(help->link.lsp, method) == 0) return false;
    const blk_lsp_question question = {.size = sizeof(question),
        .method = method,
        .document = help->document,
        .start = place,
        .end = place,
        .json = piece_of(json),
        .tag = tag};
    return blk_lsp_question_ask(help->link.lsp, &question, request) == BLK_OK;
}

// Asks about the name at the cursor.
static void name_ask(app *self, uint32_t method, uint32_t tag) {
    assist *help = &self->help;
    if (help->question != 0) (void)blk_lsp_cancel(help->link.lsp, help->question);
    help->question = 0;
    if (!question_ask(self, method, self->selections[0].cursor, tag, "", &help->question)) {
        const char *why = help->is_rest_late ? "Wait for the import"
                                             : "No language server for this";
        (void)snprintf(self->message, sizeof(self->message), "%s", why);
    }
}

static void proposals_forget(assist *help) {
    if (help->snapshot != NULL) blk_snapshot_release(help->snapshot);
    help->snapshot = NULL;
    help->request = 0;
}

// Why the server is asked, as `CompletionContext`.
static void proposals_context(const blk_completion_state *state, char *json, uint32_t json_max) {
    if (state->cause == BLK_COMPLETION_LETTER && state->letter < 0x7FU) {
        const char *escape = state->letter == '"' || state->letter == '\\' ? "\\" : "";
        (void)snprintf(json, json_max,
            "\"context\":{\"triggerKind\":2,\"triggerCharacter\":\"%s%c\"}", escape,
            (char)state->letter);
        return;
    }
    const uint32_t kind = state->cause == BLK_COMPLETION_INCOMPLETE ? 3U : 1U;
    (void)snprintf(json, json_max, "\"context\":{\"triggerKind\":%u}", kind);
}

static void proposals_give(app *self, const blk_proposal *proposals, uint32_t count, bool is_cut) {
    const blk_completion_list list = {
        .is_incomplete = is_cut ? 1U : 0U, .proposals = proposals, .count = count};
    const blk_completion_answer answer = {
        .size = sizeof(answer), .request = self->help.asked, .lists = &list, .lists_count = 1};
    (void)blk_completion_answer_give(self->help.completion, &answer);
}

static bool proposals_are_open(const app *self, blk_completion_state *state) {
    *state = (blk_completion_state){.size = sizeof(*state)};
    (void)blk_completion_state_get(self->help.completion, state);
    return state->seen == BLK_COMPLETION_OPEN || state->seen == BLK_COMPLETION_FROZEN;
}

// Nobody waits for the rest of a proposal any more, and the server gets the text of now.
static void rest_cancel(assist *help) {
    if (help->rest != 0) (void)blk_lsp_cancel(help->link.lsp, help->rest);
    help->rest = 0;
}

static void items_forget(assist *help) {
    rest_cancel(help);
    if (help->items_of != NULL) blk_snapshot_release(help->items_of);
    help->items_of = NULL;
    help->items_count = 0;
    help->items_text.count = 0;
}

// Asks for what the list does not say of a proposal, once. Whether it is still to come.
static bool rest_ask(assist *help, uint32_t proposal) {
    if (proposal >= help->items_count) return false;
    const offered *one = &help->items[proposal];
    if (one->bytes == 0) return false;
    if (help->rest != 0 && help->rest_of == proposal) return true;
    rest_cancel(help);
    help->rest_of = proposal;
    help->has_rest_failed = false;
    const blk_piece item = {.text = &help->items_text.data[one->start], .text_bytes = one->bytes};
    const uint32_t method = BLK_LSP_COMPLETION_ITEM_RESOLVE;
    return blk_lsp_ask(help->link.lsp, method, item, 0, &help->rest) == BLK_OK;
}

// Asks for the rest of the proposal that is selected, so that it is there when somebody accepts it.
static void rest_follow(app *self) {
    assist *help = &self->help;
    blk_completion_state state;
    blk_completion_item item;
    if (!proposals_are_open(self, &state)) {
        items_forget(help);
    } else if (state.selected != BLK_COMPLETION_NONE &&
               blk_completion_get(help->completion, state.selected, &item) == BLK_OK &&
               item.source == 0 && !(help->has_rest_failed && help->rest_of == item.id)) {
        (void)rest_ask(help, item.id);
    }
}

// Asks for what the core wants after anything that the editor did.
static void proposals_follow(app *self) {
    assist *help = &self->help;
    if (help->is_rest_late) return; // The server has the text of before until then.
    rest_follow(self);
    blk_completion_state state = {.size = sizeof(state)};
    (void)blk_completion_state_get(help->completion, &state);
    if (state.request == 0 || state.request == help->asked) return;
    if (help->request != 0) (void)blk_lsp_cancel(help->link.lsp, help->request);
    proposals_forget(help);
    help->asked = state.request;
    char json[96];
    uint64_t place = 0;
    const blk_position position = {.line = state.line, .column = state.unit};
    proposals_context(&state, json, sizeof(json));
    (void)blk_text_position_find(app_text(self), position, BLK_ENCODING_UTF16, &place);
    const uint32_t method = BLK_LSP_TEXT_DOCUMENT_COMPLETION;
    const bool is_asked = question_ask(self, method, place, ASKED_PROPOSALS, json, &help->request);
    if (is_asked && blk_snapshot_take(self->document, &help->snapshot) == BLK_OK) return;
    if (is_asked) (void)blk_lsp_cancel(help->link.lsp, help->request);
    help->request = 0;
    proposals_give(self, NULL, 0, false);
}

// The moment to ask came, after a letter. Monaco waits 10 ms, and this waits for the keys.
static bool proposals_tick(app *self) {
    blk_completion_state state = {.size = sizeof(state)};
    (void)blk_completion_state_get(self->help.completion, &state);
    if (state.is_quick == 0) return false;
    uint32_t line = 0;
    while (blk_completion_tick(self->help.completion, &line) == BLK_NEEDS_TOKENS) {
        if (blk_document_colours_run(self->colours, COLOUR_LINES_WAITED) == 1U) continue;
        if (!self->is_terminal) continue;
        break; // Later: the colours of the lines before are not there yet.
    }
    proposals_follow(self);
    return true;
}

static void extras_reserve(assist *help, uint32_t count) {
    if (count <= help->extras_max - help->extras_count) return;
    help->extras_max = (help->extras_count + count) * 2U;
    help->extras = grow(help->extras, (uint64_t)help->extras_max * sizeof(*help->extras));
}

// Keeps the other edits of a proposal, because the answer is gone when it is accepted.
static void extras_keep(assist *help, const blk_lsp_answer *from, uint32_t proposal) {
    uint32_t count = 0;
    // Without room it only says how many there are.
    (void)blk_lsp_edits_get(from, NULL, 0, &count);
    if (count == 0) return;
    blk_edit *edits = grow(NULL, (uint64_t)count * sizeof(*edits));
    const bool is_wrong = blk_lsp_edits_get(from, edits, count, &count) != BLK_OK;
    if (is_wrong) count = 1;
    extras_reserve(help, count);
    for (uint32_t index = 0; index < count; index += 1) {
        extra *one = &help->extras[help->extras_count];
        help->extras_count += 1;
        *one = (extra){.proposal = proposal, .is_wrong = is_wrong};
        if (is_wrong) break;
        blk_position start;
        blk_position end;
        (void)blk_text_position_of(from->text, edits[index].start, BLK_ENCODING_UTF16, &start);
        (void)blk_text_position_of(from->text, edits[index].end, BLK_ENCODING_UTF16, &end);
        one->text = (uint32_t)help->extras_text.count;
        one->text_bytes = (uint32_t)edits[index].text_bytes;
        one->range = (blk_unit_range){.line = (uint32_t)start.line,
            .start = (uint32_t)start.column,
            .line_end = (uint32_t)end.line,
            .end = (uint32_t)end.column};
        bytes_put(&help->extras_text, edits[index].text, edits[index].text_bytes);
    }
    free(edits);
}

// The other edits of a proposal, for the core. False if they cannot be made.
static bool extras_get(
    const assist *help, uint32_t proposal, blk_unit_edit *edits, uint32_t *count) {
    *count = 0;
    for (uint32_t index = 0; index < help->extras_count; index += 1) {
        const extra *one = &help->extras[index];
        if (one->proposal != proposal) continue;
        if (one->is_wrong) return false;
        edits[*count] = (blk_unit_edit){.range = one->range,
            .text = {.text = &help->extras_text.data[one->text], .text_bytes = one->text_bytes}};
        *count += 1;
    }
    return true;
}

// Keeps a proposal as the server said it.
static void item_keep(assist *help, uint32_t value, offered *one) {
    uint32_t size = 0;
    (void)blk_lsp_value_json(help->link.lsp, value, NULL, 0, &size);
    uint8_t *json = grow(NULL, (uint64_t)size + 1U);
    if (blk_lsp_value_json(help->link.lsp, value, json, size, &size) == BLK_OK) {
        bytes_put(&help->items_text, json, size);
        one->bytes = size;
    }
    free(json);
}

static void proposals_read(app *self, uint32_t value) {
    static blk_proposal proposals[PROPOSALS_MAX];
    assist *help = &self->help;
    blk_lsp_answer from = {
        .lsp = help->link.lsp, .text = blk_snapshot_text(help->snapshot), .value = value};
    uint32_t count = 0;
    uint32_t is_cut = 0;
    (void)blk_lsp_proposals_get(&from, proposals, PROPOSALS_MAX, &count, &is_cut);
    if (count > PROPOSALS_MAX) count = PROPOSALS_MAX;
    help->extras_count = 0;
    help->extras_text.count = 0;
    items_forget(help);
    const bool has_more = blk_lsp_has(from.lsp, BLK_LSP_COMPLETION_ITEM_RESOLVE) != 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t item = proposals[index].id;
        const bool has_edits = (proposals[index].flags & BLK_PROPOSAL_EDITS) != 0;
        from.value = blk_lsp_value_of(from.lsp, item, "additionalTextEdits");
        help->items[index] = (offered){.start = (uint32_t)help->items_text.count};
        if (has_edits) extras_keep(help, &from, index);
        if (has_more && !has_edits) item_keep(help, item, &help->items[index]);
        proposals[index].id = index;
    }
    help->items_count = count;
    // It is needed until the list closes: the edits that come later are for this text.
    help->items_of = help->snapshot;
    help->snapshot = NULL;
    proposals_forget(help);
    proposals_give(self, proposals, count, is_cut == 1U);
}

// The one that went in goes on without its other edits, or they are in too.
static void rest_end(app *self, const char *why) {
    assist *help = &self->help;
    help->is_rest_late = false;
    if (why != NULL) (void)snprintf(self->message, sizeof(self->message), "%s", why);
    items_forget(help);
    text_changed(self);
    proposals_follow(self);
}

// The other edits of the one that went in without them.
static void rest_put(app *self) {
    assist *help = &self->help;
    uint32_t count = 0;
    blk_unit_edit *edits = grow(NULL, ((uint64_t)help->extras_count + 1U) * sizeof(*edits));
    if (!extras_get(help, help->rest_of, edits, &count)) {
        rest_end(self, "Its other edits are wrong");
    } else if (count == 0) {
        rest_end(self, NULL);
    } else {
        blk_completion_accepted put = {.size = sizeof(put)};
        blk_result result = blk_completion_late_edits(help->completion, edits, count, &put);
        if (result != BLK_OK && room_reserve(self, put.missing_bytes)) {
            result = blk_completion_late_edits(help->completion, edits, count, &put);
        }
        rest_end(self, result == BLK_OK ? NULL : "Its other edits did not go in");
        selections_read(self);
        edited(self);
    }
    free(edits);
}

// What the server says when it is asked for one proposal.
static void rest_read(app *self, const blk_lsp_event *event) {
    assist *help = &self->help;
    const bool is_answer = event->kind == BLK_LSP_ANSWERED;
    help->rest = 0;
    if (is_answer) {
        const blk_lsp *lsp = help->link.lsp;
        const blk_lsp_answer from = {.lsp = lsp,
            .text = blk_snapshot_text(help->items_of),
            .value = blk_lsp_value_of(lsp, event->value, "additionalTextEdits")};
        extras_keep(help, &from, help->rest_of);
        help->items[help->rest_of].bytes = 0;
    }
    help->has_rest_failed = !is_answer;
    if (!help->is_rest_late) return;
    if (is_answer) rest_put(self);
    if (!is_answer) rest_end(self, "Its other edits did not come");
}

// Whether it was too long for what was still to come of a proposal.
static bool rest_tick(app *self) {
    const assist *help = &self->help;
    if (!help->is_rest_late || clock_ms() - help->rest_since < REST_MS) return false;
    rest_end(self, "Its other edits did not come");
    return true;
}

// A proposal is in, and what it lacks is on its way.
static void rest_wait(app *self) {
    assist *help = &self->help;
    help->is_rest_late = true;
    help->rest_since = clock_ms();
    if (help->request == 0) return;
    // The proposals that were on their way are for the text of before.
    (void)blk_lsp_cancel(help->link.lsp, help->request);
    proposals_forget(help);
    proposals_give(self, NULL, 0, false);
}

static void proposals_accept(app *self, uint32_t at) {
    assist *help = &self->help;
    blk_completion_item item;
    if (blk_completion_get(help->completion, at, &item) != BLK_OK) return;
    uint32_t count = 0;
    const uint32_t proposal = item.source == 0 ? item.id : UINT32_MAX;
    const bool is_late = rest_ask(help, proposal);
    blk_unit_edit *edits = grow(NULL, ((uint64_t)help->extras_count + 1U) * sizeof(*edits));
    if (!extras_get(help, proposal, edits, &count)) {
        // Without them the text would lack something, as an import.
        (void)snprintf(self->message, sizeof(self->message), "Its other edits are wrong");
        free(edits);
        return;
    }
    blk_snippet values = {.size = sizeof(values)};
    blk_completion_accept accept = {
        .size = sizeof(accept), .at = at, .edits = edits, .edits_count = count};
    if (is_late) {
        // The server says it only while it has the text of when it gave the proposals.
        (void)blk_lsp_document_hold(help->link.lsp, help->document, help->rest);
        accept.flags = BLK_ACCEPT_LATE;
    }
    blk_completion_accepted accepted = {.size = sizeof(accepted)};
    blk_result result = blk_completion_accept_one(help->completion, &accept, &accepted);
    if (result == BLK_NEEDS_TOKENS) {
        (void)blk_document_colours_run(self->colours, COLOUR_LINES_WAITED);
        result = blk_completion_accept_one(help->completion, &accept, &accepted);
    }
    if (result == BLK_NEEDS_TOKENS) {
        values.flags = BLK_SNIPPET_WITHOUT_TOKENS;
        accept.values = &values;
        result = blk_completion_accept_one(help->completion, &accept, &accepted);
    }
    if (result != BLK_OK && room_reserve(self, accepted.missing_bytes)) {
        result = blk_completion_accept_one(help->completion, &accept, &accepted);
    }
    free(edits);
    if (result != BLK_OK) {
        (void)snprintf(self->message, sizeof(self->message), "Cannot accept it (%d)", result);
        if (is_late) rest_cancel(help);
    } else if (is_late) {
        rest_wait(self);
    }
    text_changed(self);
    selections_read(self);
    edited(self);
}

// Whether a control key was for the proposals or for a snippet.
static bool proposals_control(app *self, uint8_t key) {
    blk_completion_state state;
    if (key == 0x00) {
        (void)blk_completion_ask(self->help.completion, 0);
        return true;
    }
    if (proposals_are_open(self, &state) && state.selected != BLK_COMPLETION_NONE) {
        if (key == 0x09 || (key == 0x0D && state.is_enter == 1U)) {
            proposals_accept(self, state.selected);
            return true;
        }
    }
    blk_snippet_state snippet = {.size = sizeof(snippet)};
    (void)blk_editor_snippet_state(self->editor, &snippet);
    if (key != 0x09 || snippet.has_next == 0) return false;
    run_kind(self, BLK_DO_SNIPPET_NEXT, 0);
    return true;
}

static void problems_read(app *self, const blk_lsp_event *event) {
    static blk_problem found[PROBLEMS_MAX];
    assist *help = &self->help;
    if (event->document != help->document || event->is_old == 1U) return; // Others will come.
    const blk_lsp *lsp = help->link.lsp;
    const blk_lsp_answer from = {.lsp = lsp,
        .text = app_text(self),
        .value = blk_lsp_value_of(lsp, event->value, "diagnostics")};
    uint32_t count = 0;
    (void)blk_lsp_problems_get(&from, 0, found, PROBLEMS_MAX, &count);
    if (count > PROBLEMS_MAX) count = PROBLEMS_MAX;
    blk_decorations_clear(help->marks, 0);
    help->waits_problems = false;
    help->problems_count = 0;
    help->messages.count = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        blk_problem one = found[index];
        // One without letters is the next letter, to see it.
        if (one.start == one.end) {
            (void)blk_text_grapheme_after(from.text, one.start, &one.end);
        }
        const bool is_error = one.severity == 4U;
        const blk_decoration_options options = {.size = sizeof(options),
            .marks = BLK_MARK_START_AFTER,
            .start = one.start,
            .end = one.end,
            .decoration = {.look = is_error ? LOOK_ERROR : LOOK_WARNING,
                .order = (int32_t)one.severity,
                .paint = BLK_PAINT_TEXT,
                .flags = BLK_DECORATION_IS_PROBLEM}};
        problem *kept = &help->problems[help->problems_count];
        if (blk_decorations_add(help->marks, &options, &kept->mark) != BLK_OK) break;
        blk_lsp_value message = {.size = sizeof(message)};
        (void)blk_lsp_value_get(lsp, blk_lsp_value_of(lsp, one.id, "message"), &message);
        kept->severity = one.severity;
        kept->message = (uint32_t)help->messages.count;
        kept->message_bytes = (uint32_t)message.text.text_bytes;
        bytes_put(&help->messages, message.text.text, message.text.text_bytes);
        help->problems_count += 1;
    }
}

// The worst problem at the cursor, or NULL.
static const problem *problem_here(const app *self) {
    const assist *help = &self->help;
    const uint64_t cursor = self->selections[0].cursor;
    const problem *worst = NULL;
    for (uint32_t index = 0; index < help->problems_count; index += 1) {
        const problem *one = &help->problems[index];
        blk_decoration_options where = {.size = sizeof(where)};
        if (blk_decorations_get(help->marks, one->mark, &where) != BLK_OK) continue;
        if (where.start > cursor || where.end < cursor) continue;
        if (worst == NULL || one->severity > worst->severity) worst = one;
    }
    return worst;
}

static void place_go(app *self, uint64_t place) {
    const blk_editor_command command = {
        .size = sizeof(command), .kind = BLK_DO_MOVE_TO, .place = place};
    (void)run(self, &command);
    vim_follow(self, true);
}

static void problem_go(app *self, bool is_next) {
    static blk_problem places[PROBLEMS_MAX];
    const assist *help = &self->help;
    uint32_t count = 0;
    uint32_t current = UINT32_MAX;
    uint32_t next = 0;
    for (uint32_t index = 0; index < help->problems_count; index += 1) {
        const problem *one = &help->problems[index];
        blk_decoration_options where = {.size = sizeof(where)};
        if (blk_decorations_get(help->marks, one->mark, &where) != BLK_OK) continue;
        places[count] = (blk_problem){
            .start = where.start, .end = where.end, .severity = one->severity, .id = index};
        count += 1;
    }
    (void)blk_problems_sort(places, count, BLK_PROBLEMS_BY_PLACE);
    for (uint32_t index = 0; index < count; index += 1) {
        if (places[index].start == self->selections[0].cursor) current = index;
    }
    const blk_problems_question question = {
        .place = self->selections[0].cursor, .current = current, .is_next = is_next ? 1U : 0U};
    if (blk_problems_next(places, count, &question, &next) == BLK_OK) {
        place_go(self, places[next].start);
    } else {
        (void)snprintf(self->message, sizeof(self->message), "No problems");
    }
}

// The line first and then the file, which loses its start if it does not fit: its name stays.
static void place_say(app *self, blk_piece file, uint32_t line) {
    bytes *before = &self->line;
    uint32_t taken = 0;
    before->count = 0;
    (void)snprintf(self->message, sizeof(self->message), "Line %u of ", line);
    state_put(self, before);
    (void)letters_fit(before->data, (uint32_t)before->count, UINT32_MAX, &taken);
    uint32_t room = taken < self->columns ? self->columns - taken : 0U;
    if (room > self->columns / 2U) room = self->columns / 2U; // The open file has a name too.
    const uint32_t start = path_start(file.text, (uint32_t)file.text_bytes, room);
    const size_t count = strlen(self->message);
    (void)snprintf(&self->message[count], sizeof(self->message) - count, "%s%.*s",
        start > 0 ? DOTS : "", (int)(file.text_bytes - start), (const char *)&file.text[start]);
}

// Goes to where a name is defined, or says in which file it is.
static void definition_read(app *self, uint32_t value) {
    const blk_lsp *lsp = self->help.link.lsp;
    const blk_lsp_answer from = {.lsp = lsp, .value = value};
    blk_reference found;
    uint32_t count = 0;
    (void)blk_lsp_references_get(&from, &found, 1, &count);
    if (count == 0) {
        (void)snprintf(self->message, sizeof(self->message), "Nothing defines it");
    } else if (blk_lsp_document_find(lsp, found.file) == self->help.document) {
        uint64_t place = 0;
        const blk_position position = {.line = found.line, .column = found.unit};
        (void)blk_text_position_find(app_text(self), position, blk_lsp_encoding(lsp), &place);
        place_go(self, place);
    } else {
        place_say(self, found.file, found.line + 1U);
    }
}

static void words_read(app *self, uint32_t value) {
    bytes *words = &self->help.words;
    const blk_lsp *lsp = self->help.link.lsp;
    const blk_lsp_answer from = {.lsp = lsp, .value = blk_lsp_value_of(lsp, value, "contents")};
    uint32_t count = 0;
    uint32_t is_markdown = 0;
    words->count = 0;
    // Without room it only says how much it needs.
    (void)blk_lsp_words_get(&from, NULL, 0, &count, &is_markdown);
    if (count == 0) {
        (void)snprintf(self->message, sizeof(self->message), "Nothing to say");
        return;
    }
    if (count > words->max) {
        words->data = grow(words->data, count);
        words->max = count;
    }
    if (blk_lsp_words_get(&from, words->data, count, &count, &is_markdown) == BLK_OK) {
        words->count = count;
    }
}

// The letters that open the proposals of this server.
static void letters_read(app *self, uint32_t value) {
    const blk_lsp *lsp = self->help.link.lsp;
    const uint32_t offers = blk_lsp_value_of(lsp, value, "capabilities");
    const uint32_t offer = blk_lsp_value_of(lsp, offers, "completionProvider");
    blk_lsp_value list = {.size = sizeof(list)};
    bytes letters = {.data = NULL};
    if (blk_lsp_value_get(lsp, blk_lsp_value_of(lsp, offer, "triggerCharacters"), &list) ==
        BLK_OK) {
        uint32_t next = list.first;
        for (uint32_t index = 0; index < list.count; index += 1) {
            blk_lsp_value letter = {.size = sizeof(letter)};
            if (blk_lsp_value_get(lsp, next, &letter) != BLK_OK) break;
            bytes_put(&letters, letter.text.text, letter.text.text_bytes);
            next = letter.next;
        }
    }
    const blk_piece piece = {.text = letters.data, .text_bytes = letters.count};
    (void)blk_completion_sources_set(self->help.completion, &piece, 1);
    free(letters.data);
}

static void event_do(app *self, const blk_lsp_event *event) {
    assist *help = &self->help;
    const bool is_answer = event->kind == BLK_LSP_ANSWERED;
    if (event->kind == BLK_LSP_READY) letters_read(self, event->value);
    if (event->kind == BLK_LSP_TOLD && event->method == BLK_LSP_TEXT_DOCUMENT_PUBLISH_DIAGNOSTICS) {
        problems_read(self, event);
    }
    if (event->kind == BLK_LSP_LOST && help->command != NULL) {
        (void)snprintf(self->message, sizeof(self->message), "The language server ended");
    }
    if ((!is_answer && event->kind != BLK_LSP_FAILED) || event->request == 0) return;
    if (event->request == help->request) {
        if (is_answer) {
            proposals_read(self, event->value);
        } else {
            proposals_forget(help);
            proposals_give(self, NULL, 0, false);
        }
    } else if (event->request == help->rest) {
        rest_read(self, event);
    } else if (event->request == help->question) {
        help->question = 0;
        if (!is_answer || event->is_old == 1U) return;
        if (event->tag == ASKED_DEFINITION) definition_read(self, event->value);
        if (event->tag == ASKED_WORDS) words_read(self, event->value);
    }
}

// What the server said up to now, or a part of it if it is a lot: the keys go before the rest.
// Whether there was something, and then there may be more.
static bool server_listen(app *self) {
    blk_lsp_event event;
    bool is_new = false;
    for (uint32_t turn = 0; turn < SERVER_TURN; turn += 1) {
        if (!server_next(&self->help.link, &event)) break;
        event_do(self, &event);
        is_new = true;
    }
    if (is_new) proposals_follow(self);
    return is_new;
}

// Without a terminal: until the server has nothing left to say, so that each run is the same.
static void server_settle(app *self) {
    const assist *help = &self->help;
    if (help->document == 0) return;
    for (int waited = 0; waited < ANSWER_MS; waited += 10) {
        (void)server_listen(self);
        while (proposals_tick(self)) continue;
        const bool is_waiting = !help->link.is_ready || help->waits_problems ||
                                help->request != 0 || help->question != 0 || help->rest != 0;
        if (help->link.out < 0 || !is_waiting) return;
        server_wait(&help->link, 10);
    }
}

// Drawing ----------------------------------------------------------------------------------------

static void view_settings_give(app *self) {
    blk_view_settings settings = {.size = sizeof(settings)};
    (void)blk_view_settings_get(self->view, &settings);
    settings.width = self->columns > GUTTER + 1U ? self->columns - GUTTER : 1U;
    if (self->is_wrapping) settings.width += 2U; // That the view leaves free, as Monaco does.
    settings.height = self->rows - 1U;
    settings.wrap = self->is_wrapping ? BLK_WRAP_ON : BLK_WRAP_OFF;
    (void)blk_view_settings_set(self->view, &settings);
}

// The next frame writes every row.
static void shown_forget(app *self) {
    for (uint32_t row = 0; row < SHOWN_ROWS_MAX; row += 1) self->shown[row].count = 0;
}

static void screen_size(app *self) {
    struct winsize size;
    uint32_t rows = self->rows;
    uint32_t columns = self->columns;
    // One without room to draw is not looked at: the terminal cuts the one before.
    if (self->is_terminal && ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 && size.ws_row > 2U &&
        size.ws_col > 2U) {
        rows = size.ws_row;
        columns = size.ws_col;
    }
    if (rows == self->rows && columns == self->columns) return;
    self->rows = rows;
    self->columns = columns;
    shown_forget(self);
    view_settings_give(self);
}

static void draw_code(app *self, const char *code) {
    if (self->is_terminal) bytes_text(&self->screen, code);
}

// What is behind a letter: the colour of the box, or NULL, and a cursor other than the first.
typedef struct mark {
    const char *back;
    const char *under; // The line under a problem, or NULL.
    bool is_cursor;
} mark;

static const mark mark_none = {.back = NULL};

// False with `errno` if it cannot write all of it.
static bool file_write(int file, const uint8_t *data, uint64_t count) {
    for (uint64_t written = 0; written < count;) {
        const ssize_t now = write(file, &data[written], (size_t)(count - written));
        if (now == 0) errno = EIO; // It would be the same the next time.
        if (now <= 0 && errno != EINTR) return false;
        if (now > 0) written += (uint64_t)now;
    }
    return true;
}

static void screen_write(const app *self) {
    (void)file_write(STDOUT_FILENO, self->screen.data, self->screen.count);
}

// The row that is being drawn. The columns count from the start of the row.
typedef struct drawing {
    const blk_frame *frame;
    uint32_t row;
    uint64_t column;
    uint64_t first; // The first column on the screen, and the one after the last.
    uint64_t end;
    uint64_t cursor; // Where the main cursor is, or UINT64_MAX.
    bool is_alone;   // The other ones are not seen: they are the rows of a block of Vim.
    uint32_t guide;  // The first one of the row, and the one after its last one.
    uint32_t guide_end;
    uint32_t selection; // The same, of the selections and of the cursors of the frame.
    uint32_t selection_end;
    uint32_t caret;
    uint32_t caret_end;
    mark behind; // What is behind the letters up to `behind_end`, which is a byte of the row.
    uint32_t behind_end;
    const char *ansi; // What the terminal has for the next letter, or NULL if nobody knows.
    mark ansi_behind;
} drawing;

// Says how the next letters are, if they are not as the ones before in the row.
static void draw_style(app *self, drawing *now, const char *ansi, mark behind) {
    const mark *last = &now->ansi_behind;
    const bool is_same = now->ansi == ansi && last->back == behind.back &&
                         last->under == behind.under && last->is_cursor == behind.is_cursor;
    if (is_same) return;
    now->ansi = ansi;
    now->ansi_behind = behind;
    draw_code(self, "\x1b[0;");
    draw_code(self, ansi);
    if (behind.back != NULL) draw_code(self, behind.back);
    if (behind.under != NULL) draw_code(self, behind.under);
    if (behind.is_cursor) draw_code(self, ";7");
    draw_code(self, "m");
}

#define SELECTION_BACK ";48;2;69;71;90"

// What is known at a byte is good up to the next place where something starts or ends.
static void mark_until(drawing *now, uint32_t at, uint32_t place) {
    if (place > at && place < now->behind_end) now->behind_end = place;
}

// The box of find behind a byte, and the line of a problem under it. The match where the cursor is
// goes over its selection.
static void mark_look(drawing *now, uint32_t at, mark *behind) {
    static const char *const backs[] = {[LOOK_MATCH] = ";48;2;84;74;52",
        [LOOK_CURRENT] = ";48;2;140;104;52",
        [LOOK_SCOPE] = ";48;2;40;40;60"};
    const blk_frame_row *row = &now->frame->rows[now->row];
    uint32_t look = 0;
    for (uint32_t index = 0; index < row->decorations_count; index += 1) {
        const blk_row_decoration *one = &now->frame->decorations[row->decorations + index];
        const bool is_whole = (one->decoration.flags & BLK_DECORATION_WHOLE_LINE) != 0;
        const bool is_here = one->range.start <= at && at < one->range.end;
        if (!is_whole) {
            mark_until(now, at, one->range.start);
            mark_until(now, at, one->range.end);
        }
        if (!is_whole && !is_here) continue;
        if (one->decoration.look == LOOK_ERROR) behind->under = ";4:3;58:2::243:139:168";
        if (one->decoration.look == LOOK_WARNING) behind->under = ";4:3;58:2::249:226:175";
        if (one->decoration.look <= LOOK_SCOPE) look = one->decoration.look;
    }
    if (look != 0 && (behind->back == NULL || look == LOOK_CURRENT)) behind->back = backs[look];
}

static mark mark_of(drawing *now, uint32_t at) {
    const blk_frame *frame = now->frame;
    const blk_frame_row *row = &frame->rows[now->row];
    if (at < now->behind_end) return now->behind;
    now->behind_end = UINT32_MAX;
    mark behind = mark_none;
    for (uint32_t index = now->selection; index < now->selection_end; index += 1) {
        const blk_frame_selection *one = &frame->selections[index];
        mark_until(now, at, one->range.start);
        mark_until(now, at, one->range.end);
        if (one->range.start <= at && at < one->range.end) behind.back = SELECTION_BACK;
        // The line break is selected too.
        const bool goes_on = (one->row_flags & BLK_ROW_ENDS) == 0;
        const bool is_last = (row->flags & BLK_FRAME_ROW_IS_LAST) != 0;
        if (at == row->bytes && goes_on && is_last) behind.back = SELECTION_BACK;
    }
    mark_look(now, at, &behind);
    for (uint32_t index = now->caret; index < now->caret_end; index += 1) {
        const blk_frame_cursor *one = &frame->cursors[index];
        mark_until(now, at, one->at);
        if (one->at != at) continue;
        mark_until(now, at, at + 1U);
        if (one->selection == 0) {
            now->cursor = now->column;
        } else if (!now->is_alone) {
            behind.is_cursor = true;
        }
    }
    mark_until(now, at, row->bytes); // The end of the row is not as its letters.
    now->behind = behind;
    return behind;
}

// What the frame has of the next row. Its lists go by rows.
static void row_start(const app *self, drawing *now) {
    const blk_frame *frame = now->frame;
    const uint32_t row = now->row;
    now->guide = now->guide_end;
    while (now->guide_end < self->guides_count &&
           self->guides[now->guide_end].row <= frame->rows[row].row) {
        now->guide_end += 1;
    }
    now->selection = now->selection_end;
    while (now->selection_end < frame->selections_count &&
           frame->selections[now->selection_end].row <= row) {
        now->selection_end += 1;
    }
    now->caret = now->caret_end;
    while (now->caret_end < frame->cursors_count && frame->cursors[now->caret_end].row <= row) {
        now->caret_end += 1;
    }
    now->column = 0;
    now->behind_end = 0;
    now->ansi = NULL;
}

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
static void draw_blank(app *self, drawing *now, const char *ansi, mark behind) {
    const char *shown = " ";
    for (uint32_t index = now->guide; index < now->guide_end; index += 1) {
        if (self->guides[index].x != now->column) continue;
        shown = "\xE2\x94\x82"; // A line down.
        ansi = self->guides[index].is_active == 1 ? NUMBER_COLOUR : GUIDE_COLOUR;
    }
    draw_style(self, now, ansi, behind);
    draw_cells(self, now, (const uint8_t *)shown, (uint32_t)strlen(shown), 1);
}

static void draw_tab(app *self, drawing *now, bool is_shown, mark behind) {
    const blk_frame_row *row = &now->frame->rows[now->row];
    const uint64_t visible = row->width_before + now->column - row->start_width;
    const uint64_t count = self->tab_size - (visible % self->tab_size);
    for (uint64_t at = 0; at < count; at += 1) {
        if (is_shown && at == 0) {
            draw_cells(self, now, (const uint8_t *)"\xE2\x86\x92", 3, 1); // An arrow.
        } else {
            draw_blank(self, now, NUMBER_COLOUR, behind);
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
        const mark behind = mark_of(now, at);
        if (now->column >= now->end) return;
        draw_style(self, now, ansi, behind);
        uint32_t size = 1;
        if (text[at] == '\t') {
            draw_tab(self, now, is_blanks, behind);
        } else if (text[at] == ' ' && !is_blanks) {
            draw_blank(self, now, ansi, behind);
        } else if (text[at] == ' ' && is_blanks) {
            draw_cells(self, now, (const uint8_t *)"\xC2\xB7", 2, 1); // A dot in the middle.
        } else {
            const uint32_t count = cells_next(&walk, &text[at], piece->range.end - at, &size);
            const bool is_seen = !is_order(walk.point);
            draw_cells(
                self, now, is_seen ? &text[at] : (const uint8_t *)"?", is_seen ? size : 1U, count);
        }
        at += size;
    }
}

static void draw_row(app *self, drawing *now) {
    const blk_frame_row *row = &now->frame->rows[now->row];
    char number[GUTTER_BYTES] = "       ";
    blk_fold fold = {.is_collapsed = 0};
    const bool has_fold = blk_folds_at_line(self->folds, row->line, &fold) == BLK_OK;
    if (row->row_in_line == 0) {
        const char *arrow = fold.is_collapsed == 1 ? "\xE2\x96\xB8" : "\xE2\x96\xBE";
        (void)snprintf(number, sizeof(number), "%6u%s", row->line + 1U, has_fold ? arrow : " ");
    }
    row_start(self, now);
    draw_style(self, now, NUMBER_COLOUR, mark_none);
    bytes_text(&self->screen, number);
    for (uint64_t blank = 0; blank < row->start_width; blank += 1) {
        draw_blank(self, now, TEXT_COLOUR, mark_none);
    }
    for (uint32_t index = 0; index < row->pieces_count; index += 1) {
        draw_piece(self, now, &now->frame->pieces[row->pieces + index]);
    }
    // After the end, a cursor or the line break of a selection.
    const mark behind = mark_of(now, row->bytes);
    if (behind.back != NULL || behind.is_cursor) {
        draw_blank(self, now, TEXT_COLOUR, behind);
    }
    if (has_fold && fold.is_collapsed == 1 && (row->flags & BLK_FRAME_ROW_IS_LAST) != 0) {
        draw_style(self, now, NUMBER_COLOUR, mark_none);
        draw_cells(self, now, (const uint8_t *)" ", 1, 1);
        draw_cells(self, now, (const uint8_t *)"\xE2\x8B\xAF", 3, 1); // What is hidden.
    }
    // A line that is blank has the guides of the ones around it.
    while (now->guide < now->guide_end && self->guides[now->guide_end - 1U].x >= now->column) {
        draw_blank(self, now, TEXT_COLOUR, mark_none);
    }
}

// Writes the end of a text of find that has room, and answers how many cells it takes.
static uint32_t draw_field(app *self, const find_field *field, uint32_t room) {
    uint32_t total = 0;
    for (uint32_t is_drawing = 0; is_drawing < 2U; is_drawing += 1) {
        cells walk = {.is_joined = false};
        uint32_t left = total;
        for (uint32_t at = 0; at < field->count;) {
            uint32_t size = 0;
            const uint8_t *letter = &field->text[at];
            const uint32_t count = cells_next(&walk, letter, field->count - at, &size);
            if (is_drawing == 0) {
                total += count;
            } else if (left <= room) {
                letters_put(&self->screen, letter, size);
            }
            left -= is_drawing == 1U ? count : 0U;
            at += size;
        }
    }
    return total < room ? total : room;
}

// A text of this program, if it fits whole. After one that does not, there is no room for more.
static void text_fitting(app *self, const char *text, uint32_t *room) {
    const uint32_t count = (uint32_t)strlen(text);
    if (count <= *room) bytes_text(&self->screen, text);
    *room = count <= *room ? *room - count : 0U;
}

// How many matches there are, and which one has the cursor.
static void draw_matches(app *self, uint32_t room) {
    blk_finding_state state = {.size = sizeof(state)};
    char text[64] = "";
    if (blk_finding_get(self->find.finding, &state) != BLK_OK) return;
    if (state.pattern != BLK_PATTERN_GOOD) {
        (void)snprintf(text, sizeof(text), "   Wrong pattern");
    } else if (state.count == 0 && self->find.fields[0].count > 0) {
        (void)snprintf(text, sizeof(text), "   No results");
    } else if (state.count > 0) {
        char at[16] = "?";
        if (state.at > 0) (void)snprintf(at, sizeof(at), "%u", state.at);
        const char *more = (state.flags & BLK_FINDING_IS_CUT) != 0 ? "+" : "";
        (void)snprintf(text, sizeof(text), "   %s of %u%s", at, state.count, more);
    }
    text_fitting(self, text, &room);
    text_fitting(self, "  ", &room);
    static const char *const names[] = {" Aa", " ab", " .*", " AB"};
    static const char *const names_on[] = {" [Aa]", " [ab]", " [.*]", " [AB]"};
    static const uint32_t flags[] = {BLK_FINDING_MATCHING_CASE, BLK_FINDING_WHOLE_WORD,
        BLK_FINDING_REGEX, BLK_FINDING_KEEPING_CASE};
    for (uint32_t index = 0; index < 4U; index += 1) {
        const bool is_on = (self->find.flags & flags[index]) != 0;
        text_fitting(self, is_on ? names_on[index] : names[index], &room);
    }
    if ((state.flags & BLK_FINDING_HAS_SCOPES) != 0) text_fitting(self, " [selection]", &room);
}

#define STATE_COLOUR "\x1b[0;48;2;49;50;68;38;2;205;214;244m"

// The box of find, in place of the line of state. Answers the column of its cursor.
static uint32_t draw_find(app *self) {
    static const char *const labels[] = {" Find ", "  Replace "};
    const find_box *box = &self->find;
    const uint32_t room = self->columns > 70U ? (self->columns - 54U) / 2U : 8U;
    uint32_t column = 0;
    uint32_t cursor = 0;
    // The second text is there once somebody goes to it or writes in it.
    const uint32_t count = box->at == 1U || box->fields[1].count > 0 ? 2U : 1U;
    draw_code(self, STATE_COLOUR "\x1b[K");
    for (uint32_t index = 0; index < count; index += 1) {
        const find_field *field = &box->fields[index];
        bytes_text(&self->screen, labels[index]);
        column += (uint32_t)strlen(labels[index]);
        if (index == box->at && field->is_taken) draw_code(self, "\x1b[48;2;69;71;90m");
        column += draw_field(self, field, room);
        draw_code(self, STATE_COLOUR);
        if (index == box->at) cursor = column;
    }
    // What there is to say has its room first.
    self->line.count = 0;
    if (self->message[0] != '\0') bytes_text(&self->line, "  ");
    letters_put(&self->line, (const uint8_t *)self->message, strlen(self->message));
    uint32_t taken = 0;
    const uint32_t left = column < self->columns ? self->columns - column : 0U;
    const uint32_t size = letters_fit(self->line.data, (uint32_t)self->line.count, left, &taken);
    draw_matches(self, left - taken);
    bytes_put(&self->screen, self->line.data, size);
    draw_code(self, "\x1b[0m");
    return cursor;
}

static bool vim_is_inserting(const app *self) {
    const blk_vim_state state = vim_state(self);
    return state.mode == BLK_VIM_INSERT || state.mode == BLK_VIM_REPLACE;
}

static bool vim_is_selecting(const app *self) {
    const uint32_t mode = vim_state(self).mode;
    return mode >= BLK_VIM_VISUAL && mode <= BLK_VIM_VISUAL_BLOCK;
}

static void letters_piece(bytes *to, blk_piece piece) {
    letters_put(to, piece.text, piece.text_bytes);
}

// The line of `:` or `/`, or a question, in place of the line of state. Answers the column of its
// cursor. What does not fit goes away from the start, and what is after the screen is not written.
static uint32_t draw_vim_line(app *self, const blk_vim_state *state) {
    const char kind[2] = {(char)state->line_kind, '\0'};
    draw_code(self, STATE_COLOUR "\x1b[K");
    uint32_t asked = 0; // The cells of the question.
    if (state->line_kind == 0) {
        self->line.count = 0;
        letters_piece(&self->line, state->question);
        const uint32_t size = letters_fit(
            self->line.data, (uint32_t)self->line.count, self->columns - 1U, &asked);
        bytes_put(&self->screen, self->line.data, size);
    }
    bytes_text(&self->screen, kind);
    uint32_t left = 0; // The cells from a letter to the cursor.
    uint32_t cursor = 0;
    uint32_t column = asked + 1U;
    for (uint32_t is_drawing = 0; is_drawing < 2U; is_drawing += 1) {
        cells walk = {.is_joined = false};
        for (uint32_t at = 0; at < state->line.text_bytes;) {
            const uint8_t *letter = &state->line.text[at];
            uint32_t size = 0;
            const uint32_t count = cells_next(&walk, letter, state->line.text_bytes - at, &size);
            if (is_drawing == 0) {
                left += at < state->line_cursor ? count : 0U;
            } else if (left + 2U < self->columns && column + count <= self->columns) {
                letters_put(&self->screen, letter, size);
                column += count;
                cursor += at < state->line_cursor ? count : 0U;
            }
            if (is_drawing == 1U && at < state->line_cursor) left -= count;
            at += size;
        }
    }
    draw_code(self, "\x1b[0m");
    return cursor + 1U + asked;
}

// The keys of a command that is not complete, and what there is to say, or the mode.
static void vim_state_put(const app *self, bytes *to) {
    static const char *const modes[] = {[BLK_VIM_INSERT] = "-- INSERT --",
        [BLK_VIM_REPLACE] = "-- REPLACE --",
        [BLK_VIM_VISUAL] = "-- VISUAL --",
        [BLK_VIM_VISUAL_LINE] = "-- VISUAL LINE --",
        [BLK_VIM_VISUAL_BLOCK] = "-- VISUAL BLOCK --"};
    const blk_vim_state state = vim_state(self);
    bytes_text(to, "  ");
    letters_piece(to, state.keys);
    if (state.recording != 0) {
        const char name[] = {'@', (char)state.recording, '\0'};
        bytes_text(to, "  recording ");
        bytes_text(to, name);
    }
    bytes_text(to, "  ");
    if (self->message[0] != '\0') return; // It goes after this.
    if (state.message.text_bytes > 0) {
        letters_piece(to, state.message);
    } else if (state.mode < sizeof(modes) / sizeof(modes[0]) && modes[state.mode] != NULL) {
        bytes_text(to, modes[state.mode]);
    }
}

// Where the cursor of Vim is on the screen, which may be over the last letter of what is selected,
// and the shape that it has. A row of UINT64_MAX is out of it.
static void vim_cursor(app *self, const blk_frame *frame, uint64_t *row, uint64_t *column) {
    const blk_vim_state state = vim_state(self);
    const bool is_bar = state.cursor_shape == BLK_VIM_CURSOR_BAR ||
                        state.mode == BLK_VIM_COMMAND_LINE;
    const bool is_block = state.cursor_shape == BLK_VIM_CURSOR_BLOCK;
    draw_code(self, is_bar ? "\x1b[6 q" : is_block ? "\x1b[2 q" : "\x1b[4 q");
    // While somebody writes it is the one of the editor, also in the places of a snippet.
    if (vim_is_inserting(self)) return;
    blk_view_box box = {.size = sizeof(box)};
    *row = UINT64_MAX;
    if (blk_view_box_get(self->view, state.cursor, 0, &box) != BLK_OK) return;
    if (frame->rows_count == 0 || box.row < frame->rows[0].row) return;
    if (box.row - frame->rows[0].row >= frame->rows_count || box.left < frame->scroll_left) return;
    *row = box.row - frame->rows[0].row;
    *column = box.left - frame->scroll_left;
}

// What the line of state has after the path: whether there is something to save, where the cursor
// is, what is wrong there and what there is to say.
static void state_put(const app *self, bytes *to) {
    blk_place place = {.byte = 0};
    blk_place start = {.byte = 0};
    uint64_t line_start = 0;
    uint64_t line_end = 0;
    // While somebody writes, Vim may not know yet what the editor did.
    const bool is_of_vim = self->vim != NULL && !vim_is_inserting(self);
    const uint64_t cursor = is_of_vim ? vim_state(self).cursor : self->selections[0].cursor;
    (void)blk_text_place(app_text(self), cursor, &place);
    line_range(self, place.line, &line_start, &line_end);
    (void)blk_text_place(app_text(self), line_start, &start);
    bytes_text(to, is_unsaved(self) ? " +  " : "    ");
    bytes_number(to, place.line + 1U);
    bytes_text(to, ":");
    bytes_number(to, place.unit - start.unit + 1U);
    if (self->selections_count > 1U && self->vim == NULL) {
        bytes_text(to, "  ");
        bytes_number(to, self->selections_count);
        bytes_text(to, " cursors");
    }
    const problem *here = problem_here(self);
    if (here != NULL) {
        const uint8_t *message = &self->help.messages.data[here->message];
        const uint8_t *end = memchr(message, '\n', here->message_bytes);
        bytes_text(to, "  ");
        letters_put(to, message, end != NULL ? (uint64_t)(end - message) : here->message_bytes);
    } else if (self->help.problems_count > 0) {
        bytes_text(to, "  ");
        bytes_number(to, self->help.problems_count);
        bytes_text(to, self->help.problems_count == 1U ? " problem" : " problems");
    }
    if (self->vim != NULL) {
        vim_state_put(self, to);
    } else if (self->message[0] != '\0') {
        bytes_text(to, "  ");
    }
    letters_put(to, (const uint8_t *)self->message, strlen(self->message));
}

// Where a path starts to fit in so many cells, with DOTS before it if it is not all. A long one
// loses its start, whole folders if that is enough: what matters is the name of the file.
static uint32_t path_start(const uint8_t *path, uint32_t path_bytes, uint32_t room) {
    uint32_t left = 0; // The cells from a letter to the end.
    (void)letters_fit(path, path_bytes, UINT32_MAX, &left);
    if (left <= room) return 0;
    uint32_t start = path_bytes;
    cells walk = {.is_joined = false};
    for (uint32_t at = 0; at < path_bytes;) {
        uint32_t size = 0;
        const uint32_t count = cells_next(&walk, &path[at], path_bytes - at, &size);
        const bool is_fitting = left < room && count > 0;
        if (is_fitting && start == path_bytes) start = at;
        if (is_fitting && path[at] == '/') return at;
        left -= count;
        at += size;
    }
    return start;
}

static void draw_path(app *self, const uint8_t *path, uint32_t path_bytes, uint32_t room) {
    const uint32_t start = path_start(path, path_bytes, room);
    if (start == path_bytes) return;
    if (start > 0) bytes_text(&self->screen, DOTS);
    bytes_put(&self->screen, &path[start], path_bytes - start);
}

// The path has the room that the rest leaves: a question that nobody sees loses a text.
static void draw_state(app *self) {
    bytes *line = &self->line;
    line->count = 0;
    letters_put(line, (const uint8_t *)self->path, strlen(self->path));
    const uint32_t path_bytes = (uint32_t)line->count;
    state_put(self, line);
    uint32_t taken = 0;
    const uint8_t *rest = &line->data[path_bytes];
    const uint32_t size = letters_fit(
        rest, (uint32_t)line->count - path_bytes, self->columns, &taken);
    draw_code(self, STATE_COLOUR "\x1b[K");
    const uint32_t room = self->columns - taken;
    if (room > 1U) {
        bytes_text(&self->screen, " ");
        draw_path(self, line->data, path_bytes, room - 1U);
    }
    bytes_put(&self->screen, rest, size);
    draw_code(self, "\x1b[0m");
}

// Adds a line to what is over the text, as long as it fits.
static void popup_put(popup *to, const char *start, const uint8_t *text, uint64_t text_bytes) {
    if (to->count == POPUP_LINES) return;
    bytes_text(&to->text, start);
    letters_put(&to->text, text, text_bytes);
    to->ends[to->count] = (uint32_t)to->text.count;
    to->count += 1;
}

static const char *kind_name(uint32_t kind) {
    switch (kind) {
    case BLK_PROPOSAL_METHOD:
    case BLK_PROPOSAL_FUNCTION:
    case BLK_PROPOSAL_CONSTRUCTOR:
        return "f ";
    case BLK_PROPOSAL_FIELD:
    case BLK_PROPOSAL_PROPERTY:
        return ". ";
    case BLK_PROPOSAL_VARIABLE:
    case BLK_PROPOSAL_CONSTANT:
        return "v ";
    case BLK_PROPOSAL_KEYWORD:
        return "k ";
    case BLK_PROPOSAL_SNIPPET:
        return "s ";
    case BLK_PROPOSAL_CLASS:
    case BLK_PROPOSAL_STRUCT:
    case BLK_PROPOSAL_INTERFACE:
    case BLK_PROPOSAL_ENUM:
    case BLK_PROPOSAL_TYPE_PARAMETER:
        return "t ";
    default:
        return "  ";
    }
}

static void popup_make(app *self) {
    popup *to = &self->popup;
    to->text.count = 0;
    to->count = 0;
    to->selected = UINT32_MAX;
    blk_completion_state state;
    if (proposals_are_open(self, &state)) {
        const uint32_t selected = state.selected == BLK_COMPLETION_NONE ? 0U : state.selected;
        const uint32_t first = selected < POPUP_LINES ? 0U : selected - POPUP_LINES + 1U;
        for (uint32_t at = first; at < state.count && to->count < POPUP_LINES; at += 1) {
            blk_completion_item item;
            if (blk_completion_get(self->help.completion, at, &item) != BLK_OK) break;
            if (at == state.selected) to->selected = to->count;
            popup_put(to, kind_name(item.kind), item.label.text, item.label.text_bytes);
        }
        return;
    }
    const bytes *words = &self->help.words;
    for (uint64_t at = 0; at < words->count && to->count < POPUP_LINES;) {
        const uint8_t *end = memchr(&words->data[at], '\n', (size_t)(words->count - at));
        const uint64_t size = end != NULL ? (uint64_t)(end - &words->data[at]) : words->count - at;
        if (size > 0) popup_put(to, "", &words->data[at], size);
        at += size + 1U;
    }
}

static void screen_go(app *self, uint64_t row, uint64_t column) {
    bytes_text(&self->screen, "\x1b[");
    bytes_number(&self->screen, row + 1U);
    bytes_text(&self->screen, ";");
    bytes_number(&self->screen, column + 1U);
    bytes_text(&self->screen, "H");
}

// Takes back a row that was just drawn, from `start` on, if the terminal already has it. Most keys
// change one row, and the terminal reads all that it gets.
static void screen_row_end(app *self, uint32_t row, uint64_t start) {
    if (!self->is_terminal || row >= SHOWN_ROWS_MAX) return;
    bytes *shown = &self->shown[row];
    const uint8_t *drawn = &self->screen.data[start];
    const uint64_t count = self->screen.count - start;
    if (shown->count == count && memcmp(shown->data, drawn, (size_t)count) == 0) {
        self->screen.count = start;
        return;
    }
    shown->count = 0;
    bytes_put(shown, drawn, count);
}

// Over the text, under the cursor or above it if there is no room.
static void draw_popup(app *self, uint64_t row, uint64_t column) {
    const popup *from = &self->popup;
    const uint32_t room = self->columns > POPUP_CELLS + 2U ? POPUP_CELLS : self->columns - 2U;
    uint32_t width = 0;
    uint32_t start = 0;
    for (uint32_t index = 0; index < from->count; index += 1) {
        uint32_t taken = 0;
        (void)letters_fit(&from->text.data[start], from->ends[index] - start, room, &taken);
        if (taken > width) width = taken;
        start = from->ends[index];
    }
    if (column + width + 2U > self->columns) column = self->columns - width - 2U;
    const bool is_under = row + from->count + 1U < self->rows;
    const uint64_t top = is_under ? row + 1U : row > from->count ? row - from->count : 0U;
    start = 0;
    for (uint32_t index = 0; index < from->count; index += 1) {
        uint32_t taken = 0;
        const uint8_t *text = &from->text.data[start];
        const uint32_t size = letters_fit(text, from->ends[index] - start, room, &taken);
        screen_go(self, top + index, column);
        draw_code(self, index == from->selected ? "\x1b[0;48;2;88;91;112;38;2;205;214;244m "
                                                : "\x1b[0;48;2;49;50;68;38;2;186;194;222m ");
        bytes_put(&self->screen, text, size);
        for (uint32_t blank = taken; blank < width + 1U; blank += 1) bytes_text(&self->screen, " ");
        start = from->ends[index];
    }
    draw_code(self, "\x1b[0m");
    shown_forget(self); // It is over some rows.
}

// Without a terminal, the lines go before the one of state.
static void show_popup(app *self) {
    const popup *from = &self->popup;
    uint32_t start = 0;
    for (uint32_t index = 0; index < from->count; index += 1) {
        bytes_text(&self->screen, index == from->selected ? "> " : "  ");
        bytes_put(&self->screen, &from->text.data[start], from->ends[index] - start);
        bytes_text(&self->screen, "\n");
        start = from->ends[index];
    }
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
    bool has_cleared = false;
    blk_result result = BLK_NEEDS_WIDTHS;
    while (result == BLK_NEEDS_WIDTHS) {
        result = blk_view_frame(self->view, &frame);
        if (result == BLK_NEEDS_WIDTHS) widths_give(self);
        if (result != BLK_OK || frame.widths_left_out == 0 || has_cleared) continue;
        blk_view_widths_clear(self->view); // There was no room for more.
        has_cleared = true;
        result = BLK_NEEDS_WIDTHS;
    }
    if (result != BLK_OK) return;
    self->is_late = frame.is_late != 0;
    guides_read(self, &frame);
    self->screen.count = 0;
    draw_code(self, "\x1b[?25l");
    uint64_t cursor_row = UINT64_MAX;
    uint64_t cursor_column = 0;
    drawing now = {.frame = &frame,
        .is_alone = self->vim != NULL,
        .first = frame.scroll_left,
        .end = (uint64_t)frame.scroll_left +
               (self->columns > GUTTER ? self->columns - GUTTER : 1U)};
    for (uint32_t index = 0; index + 1U < self->rows; index += 1) {
        now.row = index;
        now.cursor = UINT64_MAX;
        const uint64_t start = self->screen.count;
        if (self->is_terminal) screen_go(self, index, 0);
        // Before the row: after a full one the cursor is still over its last letter.
        draw_code(self, "\x1b[0m\x1b[K");
        if (index < frame.rows_count) draw_row(self, &now);
        if (now.cursor >= now.first && now.cursor <= now.end) {
            cursor_row = index;
            cursor_column = now.cursor - now.first;
        }
        draw_code(self, "\x1b[0m");
        if (!self->is_terminal) bytes_text(&self->screen, "\n");
        screen_row_end(self, index, start);
    }
    if (self->vim != NULL) vim_cursor(self, &frame, &cursor_row, &cursor_column);
    popup_make(self);
    if (!self->is_terminal) show_popup(self);
    if (self->is_terminal && self->popup.count > 0 && cursor_row != UINT64_MAX) {
        draw_popup(self, cursor_row, cursor_column + GUTTER);
    }
    if (self->is_terminal) screen_go(self, self->rows - 1U, 0);
    if (self->find.is_open) {
        cursor_column = draw_find(self);
        cursor_row = self->rows - 1U;
    } else if (self->vim != NULL && vim_state(self).mode == BLK_VIM_COMMAND_LINE) {
        const blk_vim_state state = vim_state(self);
        cursor_column = draw_vim_line(self, &state);
        cursor_row = self->rows - 1U;
    } else {
        cursor_column += GUTTER;
        draw_state(self);
    }
    if (!self->is_terminal) return;
    // The terminal shows the cursor of the box, or the first one if it is on the screen.
    if (cursor_row != UINT64_MAX) {
        screen_go(self, cursor_row, cursor_column);
        bytes_text(&self->screen, "\x1b[?25h");
    }
    screen_write(self);
}

// Files ------------------------------------------------------------------------------------------

static file_stamp file_stamp_of(const struct stat *file) {
#ifdef __APPLE__
    const struct timespec written = file->st_mtimespec;
#else
    const struct timespec written = file->st_mtim;
#endif
    return (file_stamp){
        .seconds = written.tv_sec, .nanoseconds = written.tv_nsec, .size_bytes = file->st_size};
}

// Whether somebody wrote the file since the last look. If it is gone, saving loses nothing of it.
static bool file_look(app *self) {
    struct stat file;
    if (stat(self->path, &file) != 0) return false;
    const file_stamp now = file_stamp_of(&file);
    const file_stamp *last = &self->stamp;
    if (now.seconds == last->seconds && now.nanoseconds == last->nanoseconds &&
        now.size_bytes == last->size_bytes) {
        return false;
    }
    self->stamp = now;
    self->is_foreign = true;
    return true;
}

// Looks whether the file that was there is there. That it is gone is said once. Whether it is
// another thing than before.
static bool file_look_gone(app *self) {
    struct stat file;
    const file_stamp *last = &self->stamp;
    const bool was_there = last->seconds != 0 || last->nanoseconds != 0 || last->size_bytes != 0;
    const bool was_gone = self->is_gone;
    // One that cannot be seen for another reason may be there.
    self->is_gone = was_there && stat(self->path, &file) != 0 &&
                    (errno == ENOENT || errno == ENOTDIR);
    if (self->is_gone == was_gone) return false;
    if (self->is_gone) {
        self->quit_asked = false; // Who said yes did not know of it.
        self->is_foreign = false; // Nothing of somebody else is there.
        (void)snprintf(self->message, sizeof(self->message),
            "The file was deleted, and only this text is left");
    }
    return true;
}

// False with `errno` if any part of it cannot be read: the rest would be lost when saving.
static bool file_read(const char *path, bytes *into, file_stamp *stamp) {
    const int file = open(path, O_RDONLY);
    if (file < 0) return errno == ENOENT; // A new file.
    struct stat now;
    if (fstat(file, &now) == 0) *stamp = file_stamp_of(&now); // Before what is read of it.
    uint8_t buffer[65536];
    ssize_t count = 1;
    while (count > 0) {
        count = read(file, buffer, sizeof(buffer));
        if (count > 0) bytes_put(into, buffer, (uint64_t)count);
        if (count < 0 && errno == EINTR) count = 1;
    }
    const int error = errno;
    (void)close(file);
    errno = error;
    return count == 0;
}

// Writes the text as the file has it, and says how many bytes that is. Without a file it only
// counts.
static bool text_write(
    const app *self, int file, const blk_document_info *info, uint64_t *size_bytes) {
    blk_save save = {.size = sizeof(save),
        .newline = info->newline,
        .flags = info->has_mark != 0 ? BLK_SAVE_MARK : 0U};
    static uint8_t buffer[65536];
    *size_bytes = 0;
    for (;;) {
        uint64_t count = 0;
        if (blk_text_save(app_text(self), &save, buffer, sizeof(buffer), &count) != BLK_OK) {
            errno = EIO;
            return false;
        }
        if (count == 0) return true;
        if (file >= 0 && !file_write(file, buffer, count)) return false;
        *size_bytes += count;
    }
}

// Writes all the text and closes the file. False with the `errno` of what went wrong first. Nothing
// is written if there is no room for all of it: the file may be the only one that there is.
static bool file_fill(const app *self, int file, const blk_document_info *info) {
    uint64_t size_bytes = 0;
    bool is_good = text_write(self, -1, info, &size_bytes) && file_room_take(file, size_bytes) &&
                   text_write(self, file, info, &size_bytes) && file_end_set(file, size_bytes);
    while (is_good && fsync(file) != 0) is_good = errno == EINTR;
    const int error = errno;
    if (close(file) != 0 && is_good) return false;
    errno = error;
    return is_good;
}

// Writes over the file itself, which stays the one that it is. If the power goes in the middle, a
// part of it is lost, so it is only for the ones that no other file can replace.
static bool file_write_over(const app *self, const char *path, const blk_document_info *info) {
    const int file = open(path, O_WRONLY);
    return file >= 0 && file_fill(self, file, info);
}

// Gives a new file the owner, the permissions and the rest of what the old one has. False if it
// cannot be the same for everybody who uses it.
static bool file_dress(int file, const char *path, const struct stat *old) {
    const int from = open(path, O_RDONLY);
    const bool is_same = from >= 0 && fchown(file, old->st_uid, old->st_gid) == 0 &&
                         fchmod(file, old->st_mode & 07777U) == 0 &&
                         file_attributes_copy(from, file);
    if (from >= 0) (void)close(from);
    return is_same;
}

// Takes away the file beside the other one, which does not get its name.
static void beside_remove(const char *beside) {
    const int error = errno;
    (void)unlink(beside);
    terminal_mode_unfinished(NULL);
    errno = error;
}

// Puts a file with the text in the place of another one, or of none. `path` names no link. That
// would also take the place of a file that nobody may write, so it asks before.
static bool file_replace(const app *self, const char *path, const blk_document_info *info) {
    struct stat old;
    const bool is_new = stat(path, &old) != 0;
    if (!is_new && access(path, W_OK) != 0) return false;
    // Its other names would keep the text of before.
    if (!is_new && old.st_nlink > 1) return file_write_over(self, path, info);
    // Beside it, with a name that nobody has. A signal that ends the program reads it.
    static char temporary[4096];
    const char *slash = strrchr(path, '/');
    const int folder = slash == NULL ? 0 : (int)(slash - path) + 1;
    const int length = snprintf(temporary, sizeof(temporary), "%.*s.blinky-XXXXXX", folder, path);
    if (length < 0 || (size_t)length >= sizeof(temporary)) {
        errno = ENAMETOOLONG;
        return false;
    }
    terminal_mode_unfinished(temporary);
    // Nobody else reads it until it has the owner and the permissions of the old one.
    const int file = mkstemp(temporary);
    if (file < 0) {
        terminal_mode_unfinished(NULL);
        const bool is_closed = errno == EACCES || errno == EPERM; // The folder, and not the file.
        return !is_new && is_closed && file_write_over(self, path, info);
    }
    const mode_t mask = umask(0);
    (void)umask(mask);
    const bool is_same = is_new ? fchmod(file, (mode_t)(0666U & ~(unsigned)mask)) == 0
                                : file_dress(file, path, &old);
    if (!is_same) {
        (void)close(file);
        beside_remove(temporary);
        return !is_new && file_write_over(self, path, info);
    }
    // It is on the disk before it has the name: if the power goes, the name is of the old text or
    // of all the new one.
    if (file_fill(self, file, info) && rename(temporary, path) == 0) {
        terminal_mode_unfinished(NULL);
        return true;
    }
    beside_remove(temporary);
    // Something is mounted there, as one file that is given to a container.
    return errno == EBUSY && !is_new && file_write_over(self, path, info);
}

// The file that a path names, also through links, or NULL with `errno`. It is for `free`.
static char *file_real(const char *path) {
    struct stat link;
    char *real = realpath(path, NULL);
    if (real != NULL || errno != ENOENT) return real;
    if (lstat(path, &link) != 0) return strdup(path); // A new file.
    // A link to a file that is not there yet. Once it is there, it has a path.
    const int file = open(path, O_WRONLY | O_CREAT, 0666);
    if (file < 0) return NULL;
    (void)close(file);
    return realpath(path, NULL);
}

// False if it was not saved, and the message says why.
static bool file_save(app *self) {
    (void)file_look_gone(self);
    // Who said yes did not know of what came later.
    const bool is_news = file_look(self);
    if (is_news || ((self->is_foreign || self->is_replaced) && !self->save_asked)) {
        self->save_asked = self->vim == NULL; // There only a `!` says yes.
        const char *why = "Not UTF-8, and some bytes would be lost";
        if (self->is_foreign) why = "Somebody else wrote the file";
        if (self->is_foreign && self->is_replaced)
            why = "Somebody else wrote the file, which is not UTF-8";
        (void)snprintf(self->message, sizeof(self->message), "%s: %s to save", why,
            self->vim != NULL ? ":w!" : "Ctrl+S again");
        return false;
    }
    blk_document_info info = {.size = sizeof(info)};
    (void)blk_document_info_get(self->document, &info);
    char *real = file_real(self->path);
    const bool is_good = real != NULL && file_replace(self, real, &info);
    const int error = errno;
    free(real);
    // What changed now is of this program, also when it could not write all of it.
    const bool was_foreign = self->is_foreign;
    (void)file_look(self);
    self->is_foreign = !is_good && was_foreign;
    if (!is_good) {
        (void)snprintf(self->message, sizeof(self->message), "Cannot save: %s", strerror(error));
        return false;
    }
    self->saved_content = info.content;
    self->is_replaced = false; // The file is as the text now.
    if (self->help.document != 0) {
        (void)blk_lsp_document_saved(self->help.link.lsp, self->help.document);
    }
    (void)snprintf(self->message, sizeof(self->message), "%s",
        self->is_gone ? "Saved: the file was deleted, and is there again" : "Saved");
    self->is_gone = false;
    return true;
}

// The clipboard ----------------------------------------------------------------------------------

// Copies what the editor says, in the order of the text: each part is for one cursor of a paste,
// and there is a line break between each two of them.
static void copy(app *self) {
    static blk_copied copied[CURSORS_MAX];
    const uint32_t count = blk_editor_copied(self->editor, copied, CURSORS_MAX);
    self->clipboard.count = 0;
    self->pieces_count = count < CURSORS_MAX ? count : CURSORS_MAX;
    self->clipboard_is_line = count == 1U && copied[0].is_line == 1U;
    for (uint32_t index = 0; index < self->pieces_count; index += 1) {
        const uint64_t end = copied[index].end;
        if (index > 0) bytes_put(&self->clipboard, "\n", 1);
        for (uint64_t at = copied[index].start; at < end;) {
            const uint8_t *letters = NULL;
            uint64_t size = 0;
            if (blk_text_chunk(app_text(self), at, &letters, &size) != BLK_OK || size == 0) break;
            if (size > end - at) size = end - at;
            bytes_put(&self->clipboard, letters, size);
            at += size;
        }
        // The break of a line is not in its range, as the last one of a text has none.
        if (copied[index].is_line == 1U) bytes_put(&self->clipboard, "\n", 1);
        self->pieces_end[index] = self->clipboard.count;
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
        .flags = self->clipboard_is_line ? BLK_HOW_WHOLE_LINE_TEXT : 0U,
        .text = self->clipboard.data,
        .text_bytes = self->clipboard.count,
        .texts = self->pieces_count > 1U ? pieces : NULL,
        .texts_count = self->pieces_count > 1U ? self->pieces_count : 0U};
    (void)run(self, &command);
}

// The modifiers of a key of the terminal, as in `ESC [ 1 ; 5 A`.
#define MOD_SHIFT 1U
#define MOD_ALT 2U
#define MOD_CTRL 4U

// The keys of Vim --------------------------------------------------------------------------------

#define VIM_COPIED_MAX 67108864U // Of `"+y`. Nobody touches it before, so it is not memory yet.

static uint64_t vim_now(const app *self) {
    // Without a terminal each run is the same, however long it takes.
    return self->is_terminal ? clock_ms() : 0;
}

static void vim_name(app *self, uint32_t method) {
    const bool is_words = method == BLK_LSP_TEXT_DOCUMENT_HOVER;
    name_ask(self, method, is_words ? ASKED_WORDS : ASKED_DEFINITION);
}

static void vim_problem(app *self, uint32_t is_next) {
    problem_go(self, is_next == 1U);
}

// What the app does with a key that Vim has and `blinky_vim` does not.
typedef struct vim_action {
    const char *name;
    const char *keys[2];
    void (*run)(app *self, uint32_t what);
    uint32_t what;
} vim_action;

static const vim_action vim_actions[] = {
    {"definition", {"gd", "<C-]>"}, vim_name, BLK_LSP_TEXT_DOCUMENT_DEFINITION},
    {"words", {"K", "gh"}, vim_name, BLK_LSP_TEXT_DOCUMENT_HOVER},
    {"problem-next", {"]d"}, vim_problem, 1},
    {"problem-previous", {"[d"}, vim_problem, 0},
    {"fold-open", {"zo", "zO"}, folds_run, BLK_FOLDS_DO_UNFOLD},
    {"fold-close", {"zc", "zC"}, folds_run, BLK_FOLDS_DO_FOLD},
    {"fold-toggle", {"za", "zA"}, folds_run, BLK_FOLDS_DO_TOGGLE},
    {"fold-open-all", {"zR"}, folds_run, BLK_FOLDS_DO_UNFOLD_ALL},
    {"fold-close-all", {"zM"}, folds_run, BLK_FOLDS_DO_FOLD_ALL},
};

#define VIM_ACTIONS (sizeof(vim_actions) / sizeof(vim_actions[0]))

static bool piece_is(blk_piece piece, const char *text) {
    return piece.text_bytes == strlen(text) && memcmp(piece.text, text, strlen(text)) == 0;
}

// A command of `:` that the example has. Vim knows more names and gives them all to the app, also
// the ones that nobody defined, as `:edit` or `:help`.
typedef struct vim_line {
    const char *name;
    bool is_saving;
    bool is_lazy; // It saves only if something changed.
    bool is_quitting;
} vim_line;

static const vim_line vim_lines[] = {
    {"write", .is_saving = true},
    {"update", .is_saving = true, .is_lazy = true},
    {"wall", .is_saving = true, .is_lazy = true},
    {"quit", .is_quitting = true},
    {"qall", .is_quitting = true},
    {"quitall", .is_quitting = true},
    {"wq", .is_saving = true, .is_quitting = true},
    {"wqall", .is_saving = true, .is_lazy = true, .is_quitting = true},
    {"xall", .is_saving = true, .is_lazy = true, .is_quitting = true},
    {"xit", .is_saving = true, .is_lazy = true, .is_quitting = true},
    {"exit", .is_saving = true, .is_lazy = true, .is_quitting = true},
};

// The command of an event, or NULL if it is not one that can be done, and the message says why.
// What is not understood saves nothing: it would go over the file that is open.
static const vim_line *vim_line_of(app *self, const blk_vim_event *event) {
    const vim_line *found = NULL;
    for (uint32_t index = 0; index < sizeof(vim_lines) / sizeof(vim_lines[0]); index += 1) {
        if (piece_is(event->name, vim_lines[index].name)) found = &vim_lines[index];
    }
    const int name_bytes = (int)event->name.text_bytes;
    const char *name = (const char *)event->name.text;
    const bool is_whole = event->start == 0 && event->end == blk_text_end(app_text(self)).byte;
    if (found == NULL) {
        (void)snprintf(
            self->message, sizeof(self->message), "There is no :%.*s here", name_bytes, name);
    } else if (event->text.text_bytes > 0) {
        (void)snprintf(
            self->message, sizeof(self->message), ":%.*s takes no name here", name_bytes, name);
    } else if ((event->flags & BLK_VIM_EVENT_HAS_RANGE) != 0 && !is_whole) {
        (void)snprintf(self->message, sizeof(self->message),
            ":%.*s is only for the whole file here", name_bytes, name);
    } else {
        return found;
    }
    return NULL;
}

// False if it was not done, and the message says why.
static bool vim_command(app *self, const blk_vim_event *event) {
    const bool is_forced = (event->flags & BLK_VIM_EVENT_BANG) != 0;
    (void)file_look_gone(self);
    const bool is_changed = is_unsaved(self);
    const vim_line *line = vim_line_of(self, event);
    if (line == NULL) return false;
    if (!line->is_saving && is_changed && !is_forced) {
        (void)snprintf(self->message, sizeof(self->message), "%s (add ! to override)",
            self->is_gone ? "The file was deleted" : "No write since last change");
        return false;
    }
    if (line->is_saving && (is_changed || !line->is_lazy)) {
        if (is_forced) (void)file_look(self);
        self->save_asked = is_forced;
        if (!file_save(self)) return false;
    }
    if (line->is_quitting) self->is_quitting = true;
    return true;
}

// What only the app can do. A command that waits for it goes on with the answer.
static void vim_answer(app *self, const blk_vim_event *event) {
    blk_vim_reply reply = {.size = sizeof(reply)};
    if (event->request == BLK_VIM_REQUEST_ROOM) {
        reply.is_failed = room_reserve(self, event->missing_bytes) ? 0U : 1U;
    } else if (event->request == BLK_VIM_REQUEST_CLIPBOARD_READ) {
        reply.is_failed = self->clipboard.count == 0 ? 1U : 0U;
        reply.message = piece_of(self->clipboard.count == 0 ? "Nothing to paste" : "");
        reply.text = (blk_piece){.text = self->clipboard.data, .text_bytes = self->clipboard.count};
        reply.text_kind = self->vim_copied;
    } else if (event->request == BLK_VIM_REQUEST_CLIPBOARD_WRITE) {
        self->clipboard.count = 0;
        bytes_put(&self->clipboard, event->text.text, event->text.text_bytes);
        self->vim_copied = event->text_kind;
    } else if (event->request == BLK_VIM_REQUEST_COMMAND) {
        reply.is_failed = vim_command(self, event) ? 0U : 1U;
    } else if (event->request == BLK_VIM_REQUEST_ACTION) {
        const vim_action *found = NULL;
        for (uint32_t index = 0; index < VIM_ACTIONS; index += 1) {
            if (piece_is(event->name, vim_actions[index].name)) found = &vim_actions[index];
        }
        selections_read(self);
        if (found != NULL) found->run(self, found->what);
        vim_follow(self, false);
    }
    (void)blk_vim_answer(self->vim, event->request_number, &reply, vim_now(self));
}

// `:set`: what is drawn is of the app. The keys of Vim count the columns with this `tabstop`
// already.
static void vim_option(app *self, const blk_vim_event *event) {
    char value[24];
    (void)snprintf(
        value, sizeof(value), "%.*s", (int)event->text.text_bytes, (const char *)event->text.text);
    if (piece_is(event->name, "tabstop")) {
        blk_editor_settings settings = {.size = sizeof(settings)};
        (void)blk_editor_settings_get(self->editor, &settings);
        settings.tab_size = (uint32_t)strtoul(value, NULL, 10);
        const blk_result result = blk_editor_settings_set(self->editor, &settings);
        if (result == BLK_OK) {
            self->tab_size = settings.tab_size;
        } else {
            // The keys go back to the one that is drawn.
            (void)snprintf(value, sizeof(value), "set ts=%u", self->tab_size);
            (void)blk_vim_command(self->vim, self->vim_window, piece_of(value), vim_now(self));
            (void)snprintf(self->message, sizeof(self->message), "Tabs cannot be so wide");
        }
    } else if (piece_is(event->name, "wrap")) {
        self->is_wrapping = strcmp(value, "0") != 0;
        view_settings_give(self);
    } else {
        (void)snprintf(self->message, sizeof(self->message), "The example has no '%.*s'",
            (int)event->name.text_bytes, (const char *)event->name.text);
    }
}

// After each call that does something: what it asks for, and what the app does after any edit.
static void vim_after(app *self, uint32_t content) {
    blk_vim_event event = {.size = sizeof(event)};
    while (blk_vim_event_next(self->vim, &event) == BLK_OK) {
        if (event.kind == BLK_VIM_EVENT_REQUEST) vim_answer(self, &event);
        if (event.kind == BLK_VIM_EVENT_OPTION) vim_option(self, &event);
    }
    text_changed(self);
    if ((vim_state(self).flags & BLK_VIM_STATE_ALMOST_FULL) != 0) undo_reserve(self);
    selections_read(self);
    if (content_now(self) != content) edited(self);
}

// One key. False if Vim has nothing for it.
static bool vim_press(app *self, uint32_t key) {
    const uint32_t content = content_now(self);
    uint32_t is_unused = 0;
    // It asks the view where the rows are, so what lacks a width gets it before.
    blk_view_info info = {.size = sizeof(info)};
    while (blk_view_info_get(self->view, &info) == BLK_NEEDS_WIDTHS) widths_give(self);
    (void)blk_vim_key(self->vim, self->vim_window, key, vim_now(self), &is_unused);
    vim_after(self, content);
    return is_unused == 0;
}

// The app moved the cursor or changed the text by itself.
static void vim_follow(app *self, bool is_jump) {
    if (self->vim == NULL) return;
    (void)blk_vim_window_follow(self->vim, self->vim_window, is_jump ? 1U : 0U);
    selections_read(self);
}

// Letters that come together.
static void vim_text(app *self, blk_piece text) {
    const uint32_t content = content_now(self);
    blk_view_info info = {.size = sizeof(info)};
    while (blk_view_info_get(self->view, &info) == BLK_NEEDS_WIDTHS) widths_give(self);
    (void)blk_vim_text(self->vim, self->vim_window, text, vim_now(self));
    vim_after(self, content);
}

// A paste of the terminal in the line of `:`: its first line. What comes after it would be keys.
static void vim_paste_line(app *self, blk_piece text) {
    const uint8_t *end = text.text_bytes > 0 ? memchr(text.text, '\n', (size_t)text.text_bytes)
                                             : NULL;
    if (end != NULL) text.text_bytes = (uint64_t)(end - text.text);
    vim_text(self, text);
}

// How long until a key that may be the start of another one is on its own, or -1 if none waits.
static int vim_wait(const app *self) {
    if (self->vim == NULL) return -1;
    const uint64_t until = blk_vim_wait_until(self->vim);
    const uint64_t now = vim_now(self);
    if (until == UINT64_MAX) return -1;
    return until > now ? (int)(until - now) : 0;
}

// Whether there was one, and nothing came after it.
static bool vim_tick(app *self) {
    const uint32_t content = content_now(self);
    if (vim_wait(self) != 0) return false;
    (void)blk_vim_wait_end(self->vim, vim_now(self));
    vim_after(self, content);
    return true;
}

static void vim_open(app *self) {
    static const char *const commands[] = {"write", "quit", "wq", "xit"};
    const blk_vim_options options = {.size = sizeof(options),
        .windows_max = 1,
        .event_bytes_max = VIM_COPIED_MAX,
        .flags = BLK_VIM_CLOSES_PAIRS,
        .allocator = allocator};
    blk_result result = blk_vim_create(&options, &self->vim);
    if (result != BLK_OK) fail("cannot make the keys of Vim", result);
    char text[64];
    for (uint32_t index = 0; index < VIM_ACTIONS; index += 1) {
        const vim_action *one = &vim_actions[index];
        (void)blk_vim_action_define(self->vim, piece_of(one->name), 0, piece_of(""));
        (void)snprintf(text, sizeof(text), "<Plug>(%s)", one->name);
        for (uint32_t key = 0; key < 2U && one->keys[key] != NULL; key += 1) {
            const uint32_t modes = BLK_VIM_MAP_NORMAL | BLK_VIM_MAP_VISUAL;
            (void)blk_vim_map(self->vim, modes, piece_of(one->keys[key]), piece_of(text));
        }
    }
    for (uint32_t index = 0; index < sizeof(commands) / sizeof(commands[0]); index += 1) {
        const char *name = commands[index];
        const uint32_t least = strcmp(name, "wq") == 0 ? 2U : 1U;
        // What writes may have a name and some lines, which the example answers itself.
        const uint32_t more = BLK_VIM_COMMAND_RANGE | BLK_VIM_COMMAND_ARGUMENTS;
        // What comes after `:w` is not in the file yet when it is saved.
        const uint32_t usual = BLK_VIM_COMMAND_BANG | BLK_VIM_COMMAND_WAITS;
        const uint32_t flags = usual | (strcmp(name, "quit") == 0 ? 0U : more);
        (void)blk_vim_command_define(self->vim, piece_of(name), least, flags);
    }
    result = blk_vim_window_open(
        self->vim, self->document, self->editor, self->view, &self->vim_window);
    if (result != BLK_OK) fail("cannot open the window of Vim", result);
    // Tab, `>` and a new line write what the file already has.
    (void)snprintf(text, sizeof(text), "setlocal ts=%u sw=0 sts=-1 %s", self->tab_size,
        self->has_tabs ? "noet" : "et");
    (void)blk_vim_command(self->vim, self->vim_window, piece_of(text), 0);
}

// The key of a sequence of the terminal, or zero if Vim has none.
static uint32_t vim_key_of(uint8_t final, uint32_t code, uint32_t mods) {
    static const uint32_t codes[] = {[1] = BLK_VIM_KEY_HOME,
        [2] = BLK_VIM_KEY_INSERT,
        [3] = BLK_VIM_KEY_DELETE,
        [4] = BLK_VIM_KEY_END,
        [5] = BLK_VIM_KEY_PAGE_UP,
        [6] = BLK_VIM_KEY_PAGE_DOWN,
        [7] = BLK_VIM_KEY_HOME,
        [8] = BLK_VIM_KEY_END};
    static const char finals[] = "ABCDHFPQRS";
    static const uint32_t finals_keys[] = {BLK_VIM_KEY_UP, BLK_VIM_KEY_DOWN, BLK_VIM_KEY_RIGHT,
        BLK_VIM_KEY_LEFT, BLK_VIM_KEY_HOME, BLK_VIM_KEY_END, BLK_VIM_KEY_F1, BLK_VIM_KEY_F1 + 1U,
        BLK_VIM_KEY_F1 + 2U, BLK_VIM_KEY_F1 + 3U};
    uint32_t key = 0;
    const char *at = strchr(finals, final);
    if (at != NULL && final != 0) key = finals_keys[at - finals];
    if (final == '~' && code < sizeof(codes) / sizeof(codes[0])) key = codes[code];
    // The numbers of F1 to F12 skip 16 and 22.
    if (final == '~' && code >= 11U && code <= 24U && code != 16U && code != 22U) {
        key = BLK_VIM_KEY_F1 + code - 11U - (code > 16U ? 1U : 0U) - (code > 22U ? 1U : 0U);
    }
    if (final == 'Z') return BLK_VIM_KEY_TAB | BLK_VIM_SHIFT;
    if (key == 0) return 0;
    if ((mods & MOD_SHIFT) != 0) key |= BLK_VIM_SHIFT;
    if ((mods & MOD_ALT) != 0) key |= BLK_VIM_ALT;
    if ((mods & MOD_CTRL) != 0) key |= BLK_VIM_CONTROL;
    return key;
}

// An arrow or a key with a number. False if it is of the app: a paste, F8, F12, or the
// arrows while the proposals are open.
static bool vim_sequence(app *self, uint8_t final, uint32_t code, uint32_t mods) {
    blk_completion_state state;
    const uint32_t key = vim_key_of(final, code, mods);
    if (key == 0) return false;
    if ((key == BLK_VIM_KEY_UP || key == BLK_VIM_KEY_DOWN) && proposals_are_open(self, &state)) {
        return false;
    }
    return vim_press(self, key) || final != '~' || (code != 19U && code != 24U);
}

// A control key. The proposals and the places of a snippet go first while somebody writes.
static void vim_control(app *self, uint8_t key) {
    if (vim_is_inserting(self) && proposals_control(self, key)) return;
    uint32_t which = BLK_VIM_CONTROL | (key >= 0x1BU || key == 0 ? key + 0x40U : key + 0x60U);
    if (key == 0x09) which = BLK_VIM_KEY_TAB;
    if (key == 0x0D) which = BLK_VIM_KEY_ENTER;
    if (key == 0x7F) which = BLK_VIM_KEY_BACKSPACE;
    if (!vim_press(self, which) && key == 0x13) (void)file_save(self);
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
    if (!is_utf8(self->paste.data, kept)) {
        (void)snprintf(self->message, sizeof(self->message), "Not UTF-8: nothing was pasted");
    } else if (self->find.is_open) {
        find_write(self, self->paste.data, kept);
    } else if (self->vim != NULL && vim_state(self).mode == BLK_VIM_COMMAND_LINE) {
        vim_paste_line(self, (blk_piece){.text = self->paste.data, .text_bytes = kept});
    } else {
        // What waits for more keys would take the next one: `d` and a paste is no command.
        if (self->vim != NULL && vim_state(self).mode == BLK_VIM_NORMAL &&
            vim_state(self).keys.text_bytes > 0) {
            (void)vim_press(self, BLK_VIM_KEY_ESCAPE);
        }
        const bool is_pasted = run_text(self, BLK_DO_PASTE, 0, self->paste.data, kept);
        const uint64_t end = self->selections[0].cursor;
        vim_follow(self, false);
        // It took the place of what was selected.
        if (self->vim != NULL && vim_is_selecting(self)) {
            (void)vim_press(self, BLK_VIM_KEY_ESCAPE);
        }
        // As in Vim, the cursor is on the last letter that was pasted, and not after it. It moves
        // once the keys know of the text: a place next to the old one is where they left it. At the
        // end of a line they took it back already.
        const bool has_last = kept > 0 && self->paste.data[kept - 1U] != '\n';
        const bool is_after = is_pasted && has_last && self->selections[0].cursor == end;
        if (is_after && self->vim != NULL && !vim_is_inserting(self)) {
            run_kind(self, BLK_DO_LEFT, 0);
            vim_follow(self, false);
        }
    }
    self->paste.count = 0;
}

// Keys -------------------------------------------------------------------------------------------

static void key_arrow(app *self, uint8_t final, uint32_t mods) {
    const uint32_t selecting = (mods & MOD_SHIFT) != 0 ? BLK_HOW_SELECTING : 0U;
    const bool is_down = final == 'B';
    if (final == 'R') find_go(self, selecting != 0 ? BLK_FINDING_PREVIOUS : BLK_FINDING_NEXT); // F3
    if (self->find.is_open) {
        if (final == 'A') find_do(self, BLK_FINDING_PREVIOUS);
        if (is_down) find_do(self, BLK_FINDING_NEXT);
        return;
    }
    blk_completion_state state;
    if ((final == 'A' || is_down) && mods == 0 && proposals_are_open(self, &state)) {
        (void)blk_completion_select(
            self->help.completion, is_down ? BLK_COMPLETION_NEXT : BLK_COMPLETION_PREVIOUS);
    } else if (final == 'A' || final == 'B') {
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
    if (code == 200) self->is_pasting = true;
    if (code == 13) find_go(self, selecting != 0 ? BLK_FINDING_PREVIOUS : BLK_FINDING_NEXT); // F3
    if (self->find.is_open) return;
    if (code == 19) problem_go(self, selecting == 0);                                   // F8
    if (code == 24) name_ask(self, BLK_LSP_TEXT_DOCUMENT_DEFINITION, ASKED_DEFINITION); // F12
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
}

// Moves the screen some rows and columns, and no more than to the end: the rest would be kept, and
// the screen would go after a new line. False if it was there already.
static bool screen_move(app *self, int64_t down, int64_t right) {
    blk_view_info info = {.size = sizeof(info)};
    while (blk_view_info_get(self->view, &info) == BLK_NEEDS_WIDTHS) widths_give(self);
    const int64_t rows = (int64_t)self->rows - 1;
    const int64_t columns = (int64_t)self->columns - (int64_t)GUTTER;
    int64_t top = (int64_t)info.scroll_top + down;
    int64_t left = (int64_t)info.scroll_left + right;
    if (top > (int64_t)info.height - rows) top = (int64_t)info.height - rows;
    if (top < 0) top = 0;
    if (left > (int64_t)info.width - columns) left = (int64_t)info.width - columns;
    if (left < 0) left = 0;
    if (right == 0) left = (int64_t)info.scroll_left;
    if (top == (int64_t)info.scroll_top && left == (int64_t)info.scroll_left) return false;
    while (blk_view_scroll_set(self->view, (uint64_t)top, (uint32_t)left) == BLK_NEEDS_WIDTHS) {
        widths_give(self);
    }
    return true;
}

static blk_view_hit mouse_hit(app *self, uint32_t x, uint32_t y) {
    const int32_t left = x > GUTTER ? (int32_t)(x - GUTTER - 1U) : 0;
    blk_view_hit hit = {.size = sizeof(hit)};
    while (blk_view_hit_get(self->view, left, (int32_t)(y - 1U), &hit) == BLK_NEEDS_WIDTHS) {
        widths_give(self);
    }
    return hit;
}

// To which sides the text goes, as the mouse is out of it. A terminal says nothing over its first
// line, so that one counts as out, as in Vim, but not for who selects a word there. Under the text
// there is the line of state.
static void drag_ways(const app *self, int64_t *down, int64_t *right) {
    *down = 0;
    *right = 0;
    if (self->drag_y >= self->rows) *down = 1;
    if (self->drag_y <= 1U && !self->is_drag_top) *down = -1;
    if (self->is_wrapping) return;
    if (self->drag_x >= self->columns) *right = 1;
    if (self->drag_x <= GUTTER) *right = -1;
}

// Selects up to the mouse, or to the nearest place that is seen.
static void drag_select(app *self) {
    uint32_t y = self->drag_y < self->rows ? self->drag_y : self->rows - 1U;
    if (y < 1U) y = 1;
    const blk_view_hit hit = mouse_hit(self, self->drag_x, y);
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_LAST_MOVE_TO,
        .flags = BLK_HOW_SELECTING,
        .place = hit.place,
        .aside = hit.aside};
    (void)run(self, &command);
    vim_follow(self, false);
}

static uint64_t drag_rows_each_second(const app *self) {
    return self->rows > DRAG_ROWS ? self->rows - 1U : DRAG_ROWS;
}

// How long until the text goes on with the mouse, or -1 if it does not.
static int drag_wait(const app *self) {
    if (!self->is_drag_out) return -1;
    const uint64_t each = 1000U / drag_rows_each_second(self);
    const uint64_t gone = clock_ms() - self->drag_since;
    return gone < each ? (int)(each - gone) : 0;
}

// The text goes on with a mouse that is out of it, also while it is still. Whether it moved.
static bool drag_tick(app *self) {
    if (drag_wait(self) != 0) return false;
    self->drag_since = clock_ms();
    int64_t down = 0;
    int64_t right = 0;
    drag_ways(self, &down, &right);
    // As many parts of the screen to a side as down, which are more columns than rows.
    const int64_t columns = (int64_t)(self->columns / drag_rows_each_second(self));
    if (!screen_move(self, down, right * (columns > 1 ? columns : 1))) return false;
    drag_select(self);
    return true;
}

// A click, a drag or the wheel, as `ESC [ < button ; x ; y M`.
static void key_mouse(app *self, uint32_t button, uint32_t x, uint32_t y, bool is_press) {
    // The first two bits are the button, and the three after them are Shift, Alt and Ctrl.
    if ((button & 64U) != 0) {
        const uint32_t side = button & 3U; // The last two are of a wheel that goes to the sides.
        if (side < 2U) (void)screen_move(self, side == 0 ? -3 : 3, 0);
        return;
    }
    // From 128 on they are more buttons, which do nothing.
    if (button >= 128U || (button & 3U) != 0) return;
    if (!is_press) {
        self->is_dragging = false; // Wherever it goes up.
        return;
    }
    if ((button & 32U) != 0) {
        // One that did not start in the text, as on the arrow of a fold, selects nothing.
        if (!self->is_dragging) return;
        self->drag_x = x;
        self->drag_y = y;
        if (y > 1U) self->is_drag_top = false;
        int64_t down = 0;
        int64_t right = 0;
        drag_ways(self, &down, &right);
        self->is_drag_out = down != 0 || right != 0;
        drag_select(self);
        return;
    }
    self->is_dragging = false;
    if (y < 1U || y >= self->rows) return;
    const bool is_gutter = x <= GUTTER;
    const blk_view_hit hit = mouse_hit(self, x, y);
    const bool is_alt = (button & 8U) != 0;
    const bool is_shift = (button & 4U) != 0;
    blk_fold fold;
    const uint32_t line = (uint32_t)line_of(self, hit.place);
    while (is_gutter && folds_step(self)) continue;
    if (is_gutter && blk_folds_at_line(self->folds, line, &fold) == BLK_OK) {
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
    if (is_alt && self->vim == NULL) command.kind = BLK_DO_CREATE_CURSOR;
    if (is_shift) command.flags = BLK_HOW_SELECTING;
    (void)run(self, &command);
    vim_follow(self, false);
    self->is_dragging = true;
    self->is_drag_top = y == 1U;
}

// Quits, or says what would be lost: then a second one quits.
static void quit_ask(app *self) {
    (void)file_look_gone(self);
    if (!is_unsaved(self) || self->quit_asked) {
        self->is_quitting = true;
    } else {
        self->quit_asked = true;
        (void)snprintf(self->message, sizeof(self->message), "%s: Ctrl+Q again to quit",
            self->is_gone ? "The file was deleted" : "Not saved");
    }
}

static void key_control(app *self, uint8_t key) {
    if (self->vim != NULL) {
        vim_control(self, key);
        return;
    }
    if (find_control(self, key) || proposals_control(self, key)) return;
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
        (void)run_text(self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, (const uint8_t *)"\n", 1);
        break;
    case 0x11:
        quit_ask(self);
        break;
    case 0x13:
        (void)file_save(self);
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
    if (at < count && in[1] == '[' && in[at] == '[') { // F1 to F5 of the console of Linux.
        if (count < 4U) return 0;
        const bool is_known = in[3] >= 'A' && in[3] <= 'E';
        numbers[0] = is_known ? 11U + (uint32_t)(in[3] - 'A') : 0U; // As in `ESC [ 11 ~`.
        *numbers_count = 1;
        *final = '~';
        return 4;
    }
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

static uint64_t key_pasted(app *self, const uint8_t *in, uint64_t count, bool is_last) {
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

// Escape alone closes what is open, and then it leaves the snippet and the other cursors.
static void key_escape(app *self) {
    if (self->find.is_open) {
        find_close(self);
        return;
    }
    blk_completion_state state;
    if (proposals_are_open(self, &state)) {
        blk_completion_cancel(self->help.completion);
        if (self->vim == NULL) return;
    }
    run_kind(self, BLK_DO_SNIPPET_LEAVE, 0);
    if (self->vim != NULL) {
        (void)vim_press(self, BLK_VIM_KEY_ESCAPE);
        return;
    }
    // As in Monaco, one at a time: the other cursors, and then what is selected.
    run_kind(self, self->selections_count > 1U ? BLK_DO_ONE_CURSOR : BLK_DO_CANCEL, 0);
}

// With Vim, whether `ESC [` or `ESC O` is Escape and then a command of Vim, as both come together
// over a slow network: nothing else came, or no key of a terminal goes on so.
static bool is_vim_escape(const uint8_t *in, uint64_t count, bool is_last) {
    const bool is_letter = in[1] == 'O';
    if (count == 2U || (count == 3U && in[2] == '[')) return is_last;
    if (in[2] < '0' || in[2] >= 0x7FU) return true;
    return in[2] >= '@' && strchr(is_letter ? "ABCDEFHMPQRS" : "ABCDEFHPQRSZ[", in[2]) == NULL;
}

// Arrows, the keys with a number and the mouse.
static uint64_t key_sequence(app *self, const uint8_t *in, uint64_t count, bool is_last) {
    uint32_t numbers[4] = {0, 0, 0, 0};
    uint32_t numbers_count = 0;
    uint8_t final = 0;
    bool is_mouse = false;
    if (self->vim != NULL && is_vim_escape(in, count, is_last)) {
        key_escape(self);
        return 1;
    }
    const uint64_t size = sequence_read(in, count, numbers, &numbers_count, &final, &is_mouse);
    if (size == 0) return is_last ? count : 0;
    const uint32_t mods = numbers_count >= 2U && numbers[1] > 0 ? numbers[1] - 1U : 0U;
    if (is_mouse && numbers_count >= 3U) {
        key_mouse(self, numbers[0], numbers[1], numbers[2], final == 'M');
    } else if (self->vim != NULL && vim_sequence(self, final, numbers[0], mods)) {
        return size;
    } else if (final == '~') {
        key_tilde(self, numbers[0], mods);
    } else if (final == 'Z') {
        blk_snippet_state snippet = {.size = sizeof(snippet)};
        (void)blk_editor_snippet_state(self->editor, &snippet);
        const bool is_back = snippet.has_previous == 1U;
        run_kind(self, is_back ? BLK_DO_SNIPPET_PREVIOUS : BLK_DO_OUTDENT, 0);
    } else {
        key_arrow(self, final, mods);
    }
    return size;
}

static void key_alt(app *self, uint8_t letter) {
    if (self->find.is_open) {
        find_alt(self, letter);
        return;
    }
    if (letter == 'z') {
        self->is_wrapping = !self->is_wrapping;
        view_settings_give(self);
    }
    if (letter == 'h') name_ask(self, BLK_LSP_TEXT_DOCUMENT_HOVER, ASKED_WORDS);
    if (letter == 'f') folds_run(self, BLK_FOLDS_DO_TOGGLE);
    if (letter == '0') folds_run(self, BLK_FOLDS_DO_FOLD_ALL);
    if (letter == 'j') folds_run(self, BLK_FOLDS_DO_UNFOLD_ALL);
}

// Letters, as many as come in a row. A byte that is not of one is left out.
static uint64_t key_letters(app *self, const uint8_t *in, uint64_t count, bool is_last) {
    uint64_t size = 0;
    uint32_t next = 0;
    while (size < count && in[size] >= 0x20U && in[size] != 0x7FU) {
        next = letter_size(&in[size], count - size);
        if (next == 0 || next == LETTER_WRONG) break;
        size += next;
    }
    if (size == 0) {
        if (next == 0 && !is_last) return 0; // The rest of it did not come yet.
        // The editor would refuse all the letters that go with it.
        (void)snprintf(self->message, sizeof(self->message), "Not UTF-8: a byte was left out");
        return 1;
    }
    if (self->vim != NULL) {
        // Each letter is a key. A command, as `r`, takes one of several characters whole, as an
        // emoji with its tone of skin, if they come together.
        uint32_t letter = 0;
        cells walk = {.is_joined = false};
        (void)cells_next(&walk, in, size, &letter);
        uint64_t end = letter;
        while (end < size && in[end] >= 0x80U) end += letter_size(&in[end], size - end);
        const uint32_t mode = vim_state(self).mode;
        if (end > letter && mode != BLK_VIM_INSERT && mode != BLK_VIM_REPLACE &&
            mode != BLK_VIM_COMMAND_LINE) {
            vim_text(self, (blk_piece){.text = in, .text_bytes = end});
            return end;
        }
        (void)vim_press(self, walk.point);
        return letter;
    }
    if (self->find.is_open) {
        find_write(self, in, size);
    } else {
        (void)run_text(self, BLK_DO_TYPE, BLK_HOW_KEYBOARD, in, size);
    }
    return size;
}

// Handles one key, or a paste, and answers how many bytes it took. Zero if it is not whole yet.
static uint64_t key(app *self, const uint8_t *in, uint64_t count, bool is_last) {
    if (self->is_pasting) return key_pasted(self, in, count, is_last);
    const uint8_t first = in[0];
    if (first == 0x1BU) {
        if (count == 1U && !is_last) return 0;
        // Another escape, or a control key, is the next key. Only Alt+Enter is one of them.
        if (count == 1U || (in[1] < 0x20U && in[1] != '\r')) {
            key_escape(self);
            return 1;
        }
        if (in[1] == '[' || in[1] == 'O') return key_sequence(self, in, count, is_last);
        if (self->vim != NULL) {
            key_escape(self); // And then the letter: Vim takes Alt so.
            return 1;
        }
        const uint32_t letter = letter_size(&in[1], count - 1U);
        if (letter == 0 && !is_last) return 0;
        key_alt(self, in[1]);
        return letter == 0 || letter == LETTER_WRONG ? 2U : letter + 1U;
    }
    if (first < 0x20U || first == 0x7FU) {
        key_control(self, first);
        return 1;
    }
    return key_letters(self, in, count, is_last);
}

// After an edit the folds are found again while nobody types, as `rest` does. A key that is already
// here does not find the ones of before the edit: for Vim what is folded is one line, and a cursor
// goes over it. Only a letter that is written goes to the same place whatever is folded.
static void folds_before_key(app *self, uint8_t first) {
    const bool is_letter = first >= 0x20U && first != 0x7FU;
    if (is_letter && (self->vim == NULL || vim_is_inserting(self))) return;
    if (!folds_are_stale(self)) return;
    blk_fold fold;
    uint32_t at = 0;
    while (blk_folds_get(self->folds, at, &fold) == BLK_OK && fold.is_collapsed == 0) at += 1;
    if (blk_folds_get(self->folds, at, &fold) != BLK_OK) return; // Nothing is folded.
    while (folds_step(self)) continue;
    (void)blk_folds_reveal(self->folds);
}

static void keys(app *self, bool is_last) {
    uint64_t at = 0;
    while (at < self->input_count && !self->is_quitting) {
        self->help.words.count = 0;
        folds_before_key(self, self->input[at]);
        // A key ends it until the mouse moves again. If the terminal did not say that the button
        // went up, the text would go on.
        const bool was_drag_out = self->is_drag_out;
        self->is_drag_out = false;
        const uint64_t size = key(self, &self->input[at], self->input_count - at, is_last);
        if (size == 0) {
            self->is_drag_out = was_drag_out;
            break;
        }
        if (self->is_drag_out && !was_drag_out) self->drag_since = clock_ms();
        at += size;
        // It may leave a cursor in something that is folded, as a search or undo does. The next key
        // finds it open, also if it came with this one: for Vim what is folded is one line.
        (void)blk_folds_reveal(self->folds);
        selections_read(self);
        proposals_follow(self);
        if (!self->is_terminal) server_settle(self);
    }
    memmove(self->input, &self->input[at], (size_t)(self->input_count - at));
    self->input_count -= at;
}

// The terminal -----------------------------------------------------------------------------------

static void terminal_raw(bool has_vim) {
    // A line that is wider than the screen is cut, and does not push the others up.
    static const char enter[] = "\x1b[?1049h\x1b[?7l\x1b[?1000h\x1b[?1002h\x1b[?1006h\x1b[?2004h";
    // The shape of the cursor is the one of before too, as each mode of Vim has its own.
    static const char leave[] =
        "\x1b[0 q\x1b[?2004l\x1b[?1006l\x1b[?1002l\x1b[?1000l\x1b[?7h\x1b[?25h\x1b[?1049l";
    terminal_mode_enter(enter, has_vim ? leave : strchr(&leave[1], '\x1b'));
}

// Whether more keys come before some time.
static bool keys_wait(int milliseconds) {
    struct pollfd input = {.fd = STDIN_FILENO, .events = POLLIN};
    int ready = 0;
    do {
        ready = poll(&input, 1, milliseconds);
    } while (ready < 0 && errno == EINTR); // A new size is not a key, nor the end of the wait.
    return ready > 0;
}

// Starting ---------------------------------------------------------------------------------------

static void colours_open(app *self) {
    const blk_document_colours_options line_colours = {.size = sizeof(line_colours),
        .language = self->language,
        .allocator = allocator,
        .languages = self->languages,
        .document = self->document};
    const blk_result result = blk_document_colours_create(&line_colours, &self->colours);
    if (result != BLK_OK) fail("cannot make the line colours", result);
    (void)blk_editor_colours_set(self->editor, self->colours);
}

// The language of the file, and the colours of its lines.
static void language_open(app *self, const bytes *text) {
    uint64_t first_end = 0;
    while (first_end < text->count && text->data[first_end] != '\n') first_end += 1;
    self->language = BLK_LANGUAGE_UNKNOWN;
    const blk_grammar *grammars[GRAMMARS_MAX];
    const uint32_t count = blk_grammars_of_file((const uint8_t *)self->path, strlen(self->path),
        text->data, first_end, grammars, GRAMMARS_MAX);
    if (count == 0) return;
    if (count > GRAMMARS_MAX) fail("too many grammars", BLK_LIMIT_REACHED);
    const blk_result result = blk_languages_create(&allocator, grammars, count, &self->languages);
    if (result != BLK_OK) fail("cannot make the languages", result);
    self->language = 0; // The first one is the one of the file.
    (void)blk_editor_language_set(self->editor, self->languages, self->language);
    colours_open(self);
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

// A cell is a pixel of the view, and a row is one too.
static void view_open(app *self) {
    blk_view_options options = {
        .size = sizeof(options), .allocator = allocator, .editor = self->editor};
    blk_view_settings settings = {.size = sizeof(settings)};
    options.settings = &settings;
    (void)blk_view_settings_usual(&settings);
    settings.flags |= BLK_VIEW_MEASURES_LETTERS;
    settings.width = 1;
    settings.height = 1;
    settings.row_height = 1;
    settings.narrow = 1;
    settings.wide = 2;
    settings.control = 1;
    settings.columns_after = 1;
    settings.reveal_left = 1;
    settings.reveal_right = 1;
    const blk_result result = blk_view_create(&options, &self->view);
    if (result != BLK_OK) fail("cannot make the view", result);
    view_settings_give(self);
}

// The box of find. The view paints what it finds.
static void find_make(app *self) {
    const uint16_t paint = BLK_PAINT_BACK;
    const blk_finding_options options = {.size = sizeof(options),
        .allocator = allocator,
        .selections_max = CURSORS_MAX,
        .looks = {.match = {.look = LOOK_MATCH, .paint = paint},
            .current = {.look = LOOK_CURRENT, .order = 1, .paint = paint},
            .scope = {.look = LOOK_SCOPE,
                .order = -1,
                .paint = paint,
                .flags = BLK_DECORATION_WHOLE_LINE}}};
    const blk_result result = blk_finding_create(&options, &self->find.finding);
    if (result != BLK_OK) fail("cannot make find", result);
    blk_view_finding_set(self->view, self->find.finding);
}

// The usual server of each kind of file.
typedef struct known_server {
    const char *end;
    const char *language;
    const char *command;
} known_server;

static const known_server known_servers[] = {
    {".c", "c", "clangd"},
    {".h", "c", "clangd"},
    {".cc", "cpp", "clangd"},
    {".cpp", "cpp", "clangd"},
    {".hpp", "cpp", "clangd"},
    {".zig", "zig", "zls"},
    {".rs", "rust", "rust-analyzer"},
    {".go", "go", "gopls"},
};

// The folder of the project of a file: the first one above it that has something of a project.
static void folder_find(const char *file, char *folder) {
    static const char *const signs[] = {
        ".git", "compile_commands.json", "build.zig", "Cargo.toml", "go.mod"};
    char tried[SERVER_PATH + 32U];
    (void)snprintf(folder, SERVER_PATH, "%s", file);
    char *slash = strrchr(folder, '/');
    if (slash == NULL) return;
    slash[slash == folder ? 1 : 0] = '\0'; // The one of the root is its whole name.
    if (slash == folder) return;
    const size_t size = strlen(folder);
    for (char *end = &folder[size]; end != NULL && end != folder; end = strrchr(folder, '/')) {
        *end = '\0';
        for (uint32_t index = 0; index < sizeof(signs) / sizeof(signs[0]); index += 1) {
            (void)snprintf(tried, sizeof(tried), "%s/%s", folder, signs[index]);
            if (access(tried, F_OK) == 0) return;
        }
    }
    (void)snprintf(folder, SERVER_PATH, "%s", file);
    folder[size] = '\0';
}

// Starts the server that somebody said, or the one of the file if there is a terminal.
static void server_open(app *self) {
    assist *help = &self->help;
    const char *command = help->command;
    const char *end = strrchr(self->path, '.');
    help->language = "plaintext";
    for (uint32_t index = 0; index < sizeof(known_servers) / sizeof(known_servers[0]); index += 1) {
        const known_server *one = &known_servers[index];
        if (end == NULL || strcmp(end, one->end) != 0) continue;
        help->language = one->language;
        if (command == NULL && self->is_terminal) command = one->command;
    }
    if (command == NULL || strcmp(command, "none") == 0) return;
    // A new file has no path yet, but its folder does.
    char file[SERVER_PATH];
    char folder[SERVER_PATH];
    char address[3U * SERVER_PATH];
    const char *name = strrchr(self->path, '/');
    char *whole = NULL;
    if (name == NULL) {
        whole = realpath(".", NULL);
        name = self->path;
    } else {
        (void)snprintf(folder, sizeof(folder), "%.*s", (int)(name - self->path + 1), self->path);
        whole = realpath(folder, NULL);
        name += 1;
    }
    if (whole == NULL) return;
    const char *slash = strcmp(whole, "/") == 0 ? "" : "/";
    const int size = snprintf(file, sizeof(file), "%s%s%s", whole, slash, name);
    free(whole);
    if (size < 0 || size >= (int)sizeof(file)) return;
    if (!server_address(file, address, sizeof(address))) return;
    folder_find(file, folder);
    const uint64_t text_bytes = blk_text_end(blk_document_text(self->document)).byte;
    if (!server_start_for(&help->link, &allocator, command, folder, text_bytes)) return;
    blk_document_info info = {.size = sizeof(info)};
    (void)blk_document_info_get(self->document, &info);
    help->version = info.version;
    help->waits_problems = true;
    (void)blk_lsp_document_open(help->link.lsp, self->document, piece_of(address),
        piece_of(help->language), &help->document);
}

// The proposals and the marks of what is wrong. They are there without a server too.
static void help_make(app *self) {
    assist *help = &self->help;
    help->link = (server){.in = -1, .out = -1};
    const blk_picks_options picks = {.size = sizeof(picks), .allocator = allocator};
    blk_result result = blk_picks_create(&picks, &help->picks);
    if (result != BLK_OK) fail("cannot make the picks", result);
    blk_completion_options options = {.size = sizeof(options),
        .allocator = allocator,
        .editor = self->editor,
        .picks = help->picks};
    result = blk_completion_create(&options, &help->completion);
    if (result != BLK_OK) fail("cannot make the proposals", result);
    result = blk_decorations_create(&allocator, self->document, PROBLEMS_MAX, &help->marks);
    if (result != BLK_OK) fail("cannot make the marks", result);
    (void)blk_view_decorations_set(self->view, help->marks);
}

static void help_end(app *self) {
    assist *help = &self->help;
    items_forget(help);
    proposals_forget(help);
    if (help->document != 0) blk_lsp_document_close(help->link.lsp, help->document);
    help->document = 0;
    server_end(&help->link);
    blk_completion_destroy(help->completion);
    blk_picks_destroy(help->picks);
    (void)blk_view_decorations_set(self->view, NULL);
    blk_decorations_destroy(help->marks);
    free(help->messages.data);
    free(help->extras_text.data);
    free(help->items_text.data);
    free(help->extras);
    free(help->words.data);
    free(self->popup.text.data);
}

// How many edits one command may need: one for each line, and there may be more lines later.
static uint32_t edits_of(const bytes *text) {
    uint64_t lines = 1;
    for (uint64_t at = 0; at < text->count; at += 1) lines += text->data[at] == '\n' ? 1U : 0U;
    const uint64_t edits = lines + lines / 4U;
    if (edits < EDITS_MIN) return EDITS_MIN;
    return edits < UINT32_MAX / 4U ? (uint32_t)edits : UINT32_MAX / 4U;
}

// How many edits undo keeps. Replacing all is one command, and in a line it may be every letter.
static uint32_t steps_of(const bytes *text, uint32_t edits_max) {
    const uint32_t letters = text->count < STEPS_LETTERS ? (uint32_t)text->count : STEPS_LETTERS;
    return letters > 4U * edits_max ? letters : 4U * edits_max;
}

// The indentation that the file already has. A new one says nothing, and in these languages a line
// that starts with blanks is wrong, or not as everybody writes it.
static void indentation_read(app *self, blk_editor_settings *settings) {
    static const char *const names[] = {"Makefile", "makefile", "GNUmakefile"};
    const char *slash = strrchr(self->path, '/');
    const char *name = slash == NULL ? self->path : &slash[1];
    const char *end = strrchr(name, '.');
    // In Vim a file that says nothing has tabs too.
    bool has_tabs = self->has_vim ||
                    (end != NULL && (strcmp(end, ".go") == 0 || strcmp(end, ".mk") == 0));
    for (uint32_t index = 0; index < sizeof(names) / sizeof(names[0]); index += 1) {
        if (strcmp(name, names[index]) == 0) has_tabs = true;
    }
    uint32_t inserts_spaces = has_tabs ? 0U : 1U;
    self->tab_size = TAB_SIZE;
    blk_text_guess_indentation(app_text(self), &self->tab_size, &inserts_spaces);
    settings->tab_size = self->tab_size;
    self->has_tabs = inserts_spaces == 0;
    if (self->has_tabs) settings->flags |= BLK_SETTING_TABS;
}

// What saving will change without anybody editing it.
static void changes_say(app *self) {
    blk_document_info info = {.size = sizeof(info)};
    (void)blk_document_info_get(self->document, &info);
    if (info.newline_mixed == 0) {
        if (!self->is_replaced) return;
        (void)snprintf(self->message, sizeof(self->message), "Not UTF-8: saving changes it");
    } else if (self->is_replaced) {
        (void)snprintf(self->message, sizeof(self->message),
            "Not UTF-8, and two line endings: saving changes both");
    } else {
        (void)snprintf(self->message, sizeof(self->message),
            "Its lines end in two ways: saving leaves only %s",
            info.newline == BLK_NEWLINE_CRLF ? "CRLF" : "LF");
    }
}

static void app_open(app *self) {
    bytes text = {.data = NULL};
    if (!file_read(self->path, &text, &self->stamp)) {
        (void)fprintf(stderr, "blinky_terminal: cannot read %s: %s\n", self->path, strerror(errno));
        exit(1);
    }
    blk_document_options document = {.size = sizeof(document),
        .allocator = allocator,
        .text = text.data,
        .text_bytes = text.count,
        .text_bytes_max = text.count + ROOM_BYTES,
        .edits_max = 2U * CURSORS_MAX + 64U,
        .anchors_max = 4U * CURSORS_MAX + 64U};
    self->undo_bytes = ROOM_BYTES;
    const uint32_t edits_max = edits_of(&text);
    document.undo_steps_max = steps_of(&text, edits_max);
    blk_result result = blk_document_create(&document, &self->document);
    if (result == BLK_INVALID) {
        // It can be read, but saving it writes something else.
        self->is_replaced = true;
        document.flags = BLK_DOCUMENT_REPLACES_INVALID;
        result = blk_document_create(&document, &self->document);
    }
    if (result != BLK_OK) fail("cannot make the document", result);
    changes_say(self);
    self->saved_content = content_now(self);
    blk_editor_settings settings = {.size = sizeof(settings)};
    indentation_read(self, &settings);
    const blk_editor_options options = {.size = sizeof(options),
        .cursors_max = CURSORS_MAX,
        .edits_max = edits_max,
        .allocator = allocator,
        .document = self->document,
        .settings = &settings};
    result = blk_editor_create(&options, &self->editor);
    if (result != BLK_OK) fail("cannot make the editor", result);
    blk_editor_focus_set(self->editor, 1);
    language_open(self, &text);
    free(text.data);
    folds_open(self);
    view_open(self);
    find_make(self);
    help_make(self);
    if (self->has_vim) vim_open(self);
    selections_read(self);
}

static void app_close(app *self) {
    help_end(self);
    if (self->vim != NULL) {
        (void)blk_vim_window_close(self->vim, self->vim_window);
        blk_vim_destroy(self->vim);
    }
    blk_folds_destroy(self->folds);
    blk_view_finding_set(self->view, NULL);
    blk_finding_destroy(self->find.finding);
    blk_view_destroy(self->view);
    blk_editor_destroy(self->editor);
    blk_document_indents_destroy(self->indents);
    if (self->colours != NULL) blk_document_colours_destroy(self->colours);
    if (blk_document_destroy(self->document) != BLK_OK) fail("the document is busy", BLK_BUSY);
    if (self->languages != NULL) blk_languages_destroy(self->languages);
    for (uint32_t row = 0; row < SHOWN_ROWS_MAX; row += 1) free(self->shown[row].data);
    free(self->screen.data);
    free(self->clipboard.data);
    free(self->paste.data);
}

// While nobody writes: a file that is gone, a new size of the screen, the colours that are late,
// the folds after an edit, and the lines that nobody saw. Whether there is something new to draw.
static bool rest(app *self) {
    if (file_look_gone(self)) return true;
    while (!keys_wait(0)) {
        if (terminal_mode_is_new()) {
            shown_forget(self); // Also with the size of before: it may have been another one.
            return true;
        }
        if (server_listen(self) || rest_tick(self) || drag_tick(self)) return true;
        if (proposals_tick(self) || vim_tick(self)) return true;
        if (self->is_late) return true;
        if (self->find.is_busy || self->find.is_stale) {
            find_step(self, false);
            return true;
        }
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

// Waits for keys, for something of the server, for another size, for the end of a key of Vim or for
// the next look at the file. Whether there are keys.
static bool events_wait(const app *self) {
    const server *link = &self->help.link;
    struct pollfd files[4] = {{.fd = STDIN_FILENO, .events = POLLIN},
        {.fd = link->out, .events = POLLIN},
        {.fd = server_is_sending(link) ? link->in : -1, .events = POLLOUT},
        {.fd = terminal_mode_file(), .events = POLLIN}};
    const int wait = vim_wait(self);
    int most = wait < 0 || wait > LOOK_MS ? LOOK_MS : wait;
    const int drag = drag_wait(self);
    if (drag >= 0 && drag < most) most = drag;
    if (self->help.is_rest_late) {
        const uint64_t gone = clock_ms() - self->help.rest_since;
        const int left = gone < REST_MS ? (int)(REST_MS - gone) : 0;
        if (left < most) most = left;
    }
    return poll(files, 4, most) > 0 && files[0].revents != 0;
}

static bool arguments_read(app *self, int count, char **arguments) {
    self->rows = 24;
    self->columns = 80;
    self->is_wrapping = true;
    int at = 1;
    for (; at < count && strncmp(arguments[at], "--", 2) == 0; at += 1) {
        const char *value = at + 1 < count ? arguments[at + 1] : "";
        if (strcmp(arguments[at], "--vim") == 0) {
            self->has_vim = true;
        } else if (strcmp(arguments[at], "--server") == 0) {
            self->help.command = value;
            at += 1;
        } else if (strcmp(arguments[at], "--show") == 0) {
            char *rest_of = NULL;
            const unsigned long columns = strtoul(value, &rest_of, 10);
            const unsigned long rows = *rest_of == 'x' ? strtoul(&rest_of[1], NULL, 10) : 0;
            if (columns < 10 || columns > 1000 || rows < 3 || rows > 500) return false;
            self->is_shown = true;
            self->columns = (uint32_t)columns;
            self->rows = (uint32_t)rows;
            at += 1;
        } else {
            return false;
        }
    }
    if (at + 1 != count) return false;
    self->path = arguments[at];
    return true;
}

int main(int count, char **arguments) {
    static app self;
    if (!arguments_read(&self, count, arguments)) {
        (void)fprintf(stderr,
            "usage: blinky_terminal [--vim] [--server COMMAND] [--show COLUMNSxROWS] FILE\n");
        return 2;
    }
    // For the width of the letters.
    if (setlocale(LC_CTYPE, "C.UTF-8") == NULL) (void)setlocale(LC_CTYPE, "");
    app_open(&self);
    self.is_terminal = !self.is_shown && isatty(STDIN_FILENO) != 0 && isatty(STDOUT_FILENO) != 0;
    if (self.is_terminal) terminal_raw(self.has_vim);
    server_open(&self);
    if (!self.is_terminal) server_settle(&self);
    if (self.is_terminal || self.is_shown) draw(&self);
    while (!self.is_quitting) {
        while (self.is_terminal && rest(&self)) draw(&self);
        if (self.is_terminal && !events_wait(&self)) continue;
        // There is always room here. Said so that gcc can follow it.
        const size_t most = INPUT_BYTES;
        const size_t taken = self.input_count < most ? (size_t)self.input_count : most;
        const ssize_t got = read(STDIN_FILENO, &self.input[taken], most - taken);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) {
            keys(&self, true); // The end of the input: what is left goes as it is.
            break;
        }
        if (self.is_terminal) terminal_mode_read(&self.input[taken], (size_t)got);
        self.input_count += (uint64_t)got;
        self.message[0] = '\0';
        keys(&self, false);
        // What is left is a sequence that is not whole, or Escape alone if no more comes soon. A
        // paste has an end, however long it takes, and so have a file and a letter.
        const bool may_be_whole = self.input_count > 0 && self.input[0] == 0x1BU &&
                                  self.is_terminal && !self.is_pasting;
        const bool is_endless = self.input_count == INPUT_BYTES; // There is no room to read more.
        if (is_endless || (may_be_whole && !keys_wait(30))) keys(&self, true);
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

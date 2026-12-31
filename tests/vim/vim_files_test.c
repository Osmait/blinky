// The marks `A` to `Z`, which go from one file to another. An app with some files, where each one
// may be closed and opened again, and a slow model of where each mark is.
#define BLK_UNSTABLE
#include "blinky_vim.h"

#include "blinky.h"

#include "test.h"
#include "text/app.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FILES 3U
#define TEXT_MAX 4096U
#define LINES_MAX 40U
#define ROUNDS 3000U

typedef struct file {
    const char *name;
    char text[TEXT_MAX]; // While it is closed.
    blk_document *document;
    blk_editor *editor;
    uint32_t window; // Zero if it is closed.
} file;

typedef struct app {
    app_memory memory;
    blk_vim *vim;
    file files[FILES];
    uint32_t shown; // The one that gets the keys.
    uint64_t time;
    uint32_t asked; // How many files were asked for.
    blk_vim_event last;
    char last_name[64];
} app;

static void file_open(app *self, uint32_t index, bool has_name) {
    file *one = &self->files[index];
    const blk_document_options document = {.size = sizeof(document),
        .allocator = app_allocator(&self->memory),
        .text = (const uint8_t *)one->text,
        .text_bytes = strlen(one->text),
        .text_bytes_max = TEXT_MAX,
        .undo_steps_max = 64,
        .anchors_max = 1024};
    TEST_CHECK(one->window == 0);
    TEST_CHECK(blk_document_create(&document, &one->document) == BLK_OK);
    const blk_editor_options editor = {.size = sizeof(editor),
        .allocator = app_allocator(&self->memory),
        .document = one->document};
    TEST_CHECK(blk_editor_create(&editor, &one->editor) == BLK_OK);
    TEST_CHECK(
        blk_vim_window_open(self->vim, one->document, one->editor, NULL, &one->window) == BLK_OK);
    if (!has_name) return;
    TEST_CHECK(blk_vim_window_name(self->vim, one->window, vim_piece(one->name)) == BLK_OK);
}

static void file_read(const file *one, char *bytes) {
    const blk_text *text = blk_document_text(one->document);
    const uint64_t size = blk_text_end(text).byte;
    TEST_CHECK(size < TEXT_MAX);
    uint64_t copied = 0;
    TEST_CHECK(blk_text_read(text, 0, (uint8_t *)bytes, size, &copied) == BLK_OK);
    TEST_CHECK(copied == size);
    bytes[size] = 0;
}

static void file_close(app *self, uint32_t index) {
    file *one = &self->files[index];
    file_read(one, one->text);
    TEST_CHECK(blk_vim_window_close(self->vim, one->window) == BLK_OK);
    blk_editor_destroy(one->editor);
    TEST_CHECK(blk_document_destroy(one->document) == BLK_OK);
    one->window = 0;
}

static void app_start(app *self) {
    static const char *const names[FILES] = {"src/a.c", "b.txt", "/c d/\u00e9.md"};
    static const char *const texts[FILES] = {
        "one 1\n  one 2\none 3\none 4", "two 1\n  two 2\ntwo 3", "three"};
    *self = (app){.memory = {0}};
    const blk_vim_options options = {
        .size = sizeof(options), .allocator = app_allocator(&self->memory)};
    TEST_CHECK(blk_vim_create(&options, &self->vim) == BLK_OK);
    for (uint32_t index = 0; index < FILES; index += 1) {
        self->files[index].name = names[index];
        (void)snprintf(self->files[index].text, TEXT_MAX, "%s", texts[index]);
        file_open(self, index, true);
    }
}

static void app_end(app *self) {
    for (uint32_t index = 0; index < FILES; index += 1) {
        if (self->files[index].window != 0) file_close(self, index);
    }
    blk_vim_destroy(self->vim);
}

/// Types keys in the file that is shown, and keeps the last file that was asked for.
static void app_type(app *self, const char *keys) {
    const uint32_t window = self->files[self->shown].window;
    TEST_CHECK(window != 0);
    self->time += 1;
    self->asked = 0;
    (void)blk_vim_keys(self->vim, window, vim_piece(keys), 0, self->time);
    blk_vim_event event = {.size = sizeof(event)};
    while (blk_vim_event_next(self->vim, &event) == BLK_OK) {
        if (event.kind != BLK_VIM_EVENT_REQUEST) continue;
        TEST_CHECK(event.request == BLK_VIM_REQUEST_COMMAND);
        TEST_CHECK(event.name.text_bytes == 4 && memcmp(event.name.text, "edit", 4) == 0);
        TEST_CHECK(event.window_number == window);
        TEST_CHECK(event.text.text_bytes < sizeof(self->last_name));
        memcpy(self->last_name, event.text.text, (size_t)event.text.text_bytes);
        self->last_name[event.text.text_bytes] = 0;
        self->last = event;
        self->asked += 1;
    }
}

static blk_vim_state app_state(app *self) {
    blk_vim_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_vim_state_get(self->vim, self->files[self->shown].window, &state) == BLK_OK);
    return state;
}

static bool app_says(app *self, const char *start) {
    const blk_piece message = app_state(self).message;
    const size_t size = strlen(start);
    if (message.text_bytes >= size && memcmp(message.text, start, size) == 0) return true;
    (void)fprintf(stderr, "[%.*s]\n", (int)message.text_bytes, (const char *)message.text);
    return false;
}

static bool app_was_asked(const app *self, const char *name, uint32_t line, uint32_t column) {
    const uint32_t flags = BLK_VIM_EVENT_HAS_COUNT | BLK_VIM_EVENT_HAS_COLUMN;
    const bool is_right = self->asked == 1 && strcmp(self->last_name, name) == 0 &&
                          (self->last.flags & flags) == flags && self->last.count == line &&
                          self->last.column == column;
    if (!is_right) {
        (void)fprintf(stderr, "%u asked, %s %u %u\n", self->asked, self->last_name,
            self->last.count, (uint32_t)self->last.column);
    }
    return is_right;
}

static void a_mark_goes_to_another_file(void) {
    app self;
    app_start(&self);
    app_type(&self, "jllmA");
    self.shown = 1;
    app_type(&self, "`A");
    TEST_CHECK(app_was_asked(&self, "src/a.c", 2, 2));
    app_type(&self, "'A");
    TEST_CHECK(app_was_asked(&self, "src/a.c", 2, 2));
    app_type(&self, "g`A");
    TEST_CHECK(app_was_asked(&self, "src/a.c", 2, 2));
    // It goes with the text of its file, and closing the window leaves it in its line.
    self.shown = 0;
    app_type(&self, "ggOnew<Esc>jj$mAk");
    file_close(&self, 0);
    self.shown = 1;
    app_type(&self, "`A");
    TEST_CHECK(app_was_asked(&self, "src/a.c", 3, 6));
    app_type(&self, "'A");
    TEST_CHECK(app_was_asked(&self, "src/a.c", 3, 2));
    // With its name it is a mark of the document again.
    file_open(&self, 0, false);
    self.shown = 0;
    app_type(&self, "`A");
    TEST_CHECK(app_was_asked(&self, "src/a.c", 3, 6)); // It does not know that it is this one.
    TEST_CHECK(blk_vim_window_name(self.vim, self.files[0].window, vim_piece("src/a.c")) == BLK_OK);
    app_type(&self, "gg`A");
    TEST_CHECK(self.asked == 0);
    TEST_CHECK(app_state(&self).cursor == 6 + 4 + 6);
    // Only one document has it.
    self.shown = 2;
    app_type(&self, "$mA");
    self.shown = 0;
    app_type(&self, "`A");
    TEST_CHECK(app_was_asked(&self, "/c d/\u00e9.md", 1, 4));
    app_type(&self, "u`A"); // An undo does not bring it back here.
    TEST_CHECK(app_was_asked(&self, "/c d/\u00e9.md", 1, 4));
    app_end(&self);
}

/// While a command of the app waits for its answer in a window, the others take no key: it would be
/// done in the text of that one (#795).
static void a_key_is_of_the_window_where_it_was_typed(void) {
    static const char *const modes[] = {"", "i", ":"};
    for (uint32_t mode = 0; mode < sizeof(modes) / sizeof(modes[0]); mode += 1) {
        app self;
        app_start(&self);
        TEST_CHECK(blk_vim_command_define(self.vim, vim_piece("Save"), 4, BLK_VIM_COMMAND_WAITS) ==
                   BLK_OK);
        const uint32_t other = self.files[1].window;
        TEST_CHECK(blk_vim_keys(self.vim, other, vim_piece(modes[mode]), 0, 1) == BLK_OK);
        TEST_CHECK(
            blk_vim_keys(self.vim, self.files[0].window, vim_piece(":Save<CR>"), 0, 1) == BLK_OK);
        blk_vim_event event = {.size = sizeof(event)};
        uint32_t number = 0;
        while (blk_vim_event_next(self.vim, &event) == BLK_OK) {
            if (event.kind == BLK_VIM_EVENT_REQUEST) number = event.request_number;
        }
        TEST_CHECK(number > 0);
        TEST_CHECK(blk_vim_keys(self.vim, other, vim_piece("ddp"), 0, 2) == BLK_BUSY);
        TEST_CHECK(blk_vim_text(self.vim, other, vim_piece("ddp"), 2) == BLK_BUSY);
        TEST_CHECK(blk_vim_key(self.vim, other, 'x', 2, NULL) == BLK_BUSY);
        TEST_CHECK(blk_vim_command(self.vim, other, vim_piece("d"), 2) == BLK_BUSY);
        // Its own keys wait.
        TEST_CHECK(blk_vim_keys(self.vim, self.files[0].window, vim_piece("x"), 0, 2) == BLK_OK);
        const blk_vim_reply reply = {.size = sizeof(reply)};
        TEST_CHECK(blk_vim_answer(self.vim, number, &reply, 3) == BLK_OK);
        file_close(&self, 0);
        TEST_CHECK(strcmp(self.files[0].text, "ne 1\n  one 2\none 3\none 4") == 0);
        TEST_CHECK(blk_vim_keys(self.vim, other, vim_piece("<Esc>dd"), 0, 4) == BLK_OK);
        file_close(&self, 1);
        TEST_CHECK(strcmp(self.files[1].text, "  two 2\ntwo 3") == 0);
        app_end(&self);
    }
}

static void a_mark_of_another_file_is_of_no_operator(void) {
    static const char *const keys[] = {"d`A", "d'A", "y`A", "c'A", "gU`A", ">'A", "\"ad`A",
        ":'A,$d<CR>", ":1,'Ad<CR>", "`Z", "'Z", "v`Z<Esc>"};
    app self;
    app_start(&self);
    app_type(&self, "jmA");
    self.shown = 1;
    app_type(&self, "G");
    for (uint32_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index += 1) {
        char text[TEXT_MAX];
        app_type(&self, keys[index]);
        file_read(&self.files[1], text);
        if (self.asked != 0 || strcmp(text, self.files[1].text) != 0) {
            (void)fprintf(stderr, "%s [%s]\n", keys[index], text);
        }
        TEST_CHECK(self.asked == 0);
        TEST_CHECK(strcmp(text, self.files[1].text) == 0);
        if (index < 11U) TEST_CHECK(app_says(&self, "E20: Mark not set"));
        TEST_CHECK(app_state(&self).mode == BLK_VIM_NORMAL);
        TEST_CHECK(app_state(&self).keys.text_bytes == 0);
    }
    // An area ends, and the file is asked for.
    app_type(&self, "v`A");
    TEST_CHECK(app_was_asked(&self, "src/a.c", 2, 0));
    TEST_CHECK(app_state(&self).mode == BLK_VIM_NORMAL);
    app_end(&self);
}

static void a_file_without_a_name_has_only_its_own(void) {
    static char long_name[1026];
    app self;
    app_start(&self);
    TEST_CHECK(blk_vim_window_name(self.vim, self.files[0].window, (blk_piece){0}) == BLK_OK);
    app_type(&self, "jmAgg`A");
    TEST_CHECK(self.asked == 0 && app_state(&self).cursor == 6);
    self.shown = 1;
    app_type(&self, "`A");
    TEST_CHECK(self.asked == 0 && app_says(&self, "E141: No file name for buffer"));
    app_type(&self, ":marks A<CR>");
    TEST_CHECK(app_says(&self, "mark line  col file/text\n A      2    0 [No Name]"));
    file_close(&self, 0);
    app_type(&self, "`A");
    TEST_CHECK(self.asked == 0 && app_says(&self, "E20: Mark not set"));
    // The limits of a name, and what is not one.
    memset(long_name, 'n', sizeof(long_name) - 1U);
    const uint32_t window = self.files[1].window;
    blk_piece name = {.text = (const uint8_t *)long_name, .text_bytes = 1025};
    TEST_CHECK(blk_vim_window_name(self.vim, window, name) == BLK_LIMIT_REACHED);
    name.text_bytes = 1024;
    TEST_CHECK(blk_vim_window_name(self.vim, window, name) == BLK_OK);
    app_type(&self, "mB");
    self.shown = 2;
    app_type(&self, ":marks B<CR>");
    TEST_CHECK(app_says(&self, "mark line  col file/text\n B      1    0 <nnnn"));
    TEST_CHECK(blk_vim_window_name(self.vim, window, vim_piece("\xff")) == BLK_INVALID);
    TEST_CHECK(blk_vim_window_name(self.vim, self.files[0].window, name) == BLK_INVALID);
    app_end(&self);
}

static void the_marks_of_all_the_files_are_shown(void) {
    app self;
    app_start(&self);
    app_type(&self, "jllmAmamCGmD");
    self.shown = 1;
    app_type(&self, "jmB");
    app_type(&self, ":marks aABCD<CR>");
    TEST_CHECK(app_says(&self, "mark line  col file/text\n A      2    2 src/a.c\n"
                               " B      2    0 two 2\n C      2    2 src/a.c\n"
                               " D      4    2 src/a.c"));
    file_close(&self, 0);
    app_type(&self, ":delmarks! | marks ABD<CR>");
    TEST_CHECK(app_says(&self, "mark line  col file/text\n A      2    2 src/a.c\n"
                               " B      2    0 two 2\n D      4    2 src/a.c"));
    app_type(&self, ":delmarks A-C<CR>");
    app_type(&self, "'A");
    TEST_CHECK(app_says(&self, "E20"));
    app_type(&self, "'B");
    TEST_CHECK(app_says(&self, "E20"));
    app_type(&self, "'D");
    TEST_CHECK(app_was_asked(&self, "src/a.c", 4, 0));
    app_type(&self, ":3k D<CR>gg'D");
    TEST_CHECK(self.asked == 0 && app_state(&self).cursor == 14);
    file_open(&self, 0, true);
    self.shown = 0;
    app_type(&self, "'D");
    TEST_CHECK(app_was_asked(&self, "b.txt", 3, 0));
    app_end(&self);
}

/// In one file they are as the small ones, but one whose line goes away stays there. What Neovim
/// 0.13.0 does.
static void a_mark_stays_when_its_line_goes_away(void) {
    static const char text[] = "one 1\n  one 2\none 3\n  one 4\none 5\none 6";
    static const struct {
        const char *keys;
        uint64_t cursor;
    } rows[] = {{"jjllmAddG`A", 16}, {"jjllmAddG'A", 16}, {"jjllmAkdjG`A", 8},
        {"jjllmAggddG`A", 10}, {"ggmAddG`A", 0}, {"jjllmAggOnew<Esc>G`A", 20},
        {"jjllmA0ix<Esc>G`A", 16}, {"jjllmA:3m0<CR>G`A", 2}, {"jjllmAkJG`A", 16},
        {"jjllmA0DG`A", 14}, {"jjllmAddpgg`A", 16}, {"jjllmAddu<C-r>gg`A", 16},
        {"jjllmA:2,3d<CR>gg`A", 8}, {"jjllmA:g/3/d<CR>gg`A", 16}, {"jjllmAVjdgg`A", 16},
        {"jjllmA:1,4sort! u<CR>gg`A", 14}, {"jjllmA:delmarks!<CR>gg`A", 16},
        {"jjllmA:delmarks a<CR>gg`A", 16}, {"jjllmAddumagg]`", 16},
        // Vim has it one line later: `mark-undo`.
        {"jjllmAddugg`A", 16}, {"jjllmAkJugg`A", 16}};
    uint32_t wrong = 0;
    for (size_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        vim_world world;
        vim_world_open(&world, vim_piece(text), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, rows[index].keys) == BLK_OK);
        const uint32_t cursor = (uint32_t)vim_world_state(&world).cursor;
        if (cursor != rows[index].cursor) {
            (void)fprintf(stderr, "%s: %u\n", rows[index].keys, cursor);
            wrong += 1;
        }
        vim_world_close(&world);
    }
    TEST_CHECK(wrong == 0);
}

/// A file that comes back with less text has the mark in its last line.
static void a_file_may_be_shorter_when_it_comes_back(void) {
    app self;
    app_start(&self);
    app_type(&self, "G$mAggmB");
    file_close(&self, 0);
    (void)snprintf(self.files[0].text, TEXT_MAX, "on");
    file_open(&self, 0, true);
    app_type(&self, "x`A");
    TEST_CHECK(self.asked == 0 && app_state(&self).cursor == 0);
    file_close(&self, 0);
    self.files[0].text[0] = 0;
    file_open(&self, 0, true);
    app_type(&self, "`A`B");
    TEST_CHECK(self.asked == 0 && app_state(&self).cursor == 0);
    app_end(&self);
}

// The model
// ----------------------------------------------------------------------------------------

/// Each line of a file has a number of its own, and a mark is in one of them.
typedef struct model {
    uint32_t lines[FILES][LINES_MAX];
    uint32_t counts[FILES];
    uint32_t marks[26]; // The number of a line, or zero.
    uint32_t next;
} model;

static bool model_find(const model *self, uint32_t line, uint32_t *of, uint32_t *row) {
    for (uint32_t index = 0; index < FILES; index += 1) {
        for (uint32_t at = 0; at < self->counts[index]; at += 1) {
            if (self->lines[index][at] != line) continue;
            *of = index;
            *row = at;
            return true;
        }
    }
    return false;
}

/// A line goes in before `row`, or that one goes away, and its marks are in the one that comes to
/// be there, or in the last one.
static void model_line(model *self, uint32_t of, uint32_t row, bool goes_in) {
    uint32_t *lines = self->lines[of];
    uint32_t *count = &self->counts[of];
    if (goes_in) {
        memmove(&lines[row + 1U], &lines[row], (*count - row) * sizeof(lines[0]));
        lines[row] = self->next;
        *count += 1;
        self->next += 1;
        return;
    }
    const uint32_t gone = lines[row];
    memmove(&lines[row], &lines[row + 1U], (*count - row - 1U) * sizeof(lines[0]));
    *count -= 1;
    const uint32_t there = lines[row < *count ? row : *count - 1U];
    for (uint32_t index = 0; index < 26U; index += 1) {
        if (self->marks[index] == gone) self->marks[index] = there;
    }
}

static void model_check(const model *self, app *with, uint32_t letter) {
    char keys[8];
    uint32_t of = 0;
    uint32_t row = 0;
    (void)snprintf(keys, sizeof(keys), "'%c", (char)('A' + letter));
    app_type(with, keys);
    if (self->marks[letter] == 0) {
        TEST_CHECK(with->asked == 0 && app_says(with, "E20"));
        return;
    }
    TEST_CHECK(model_find(self, self->marks[letter], &of, &row));
    if (of != with->shown) {
        TEST_CHECK(app_was_asked(with, with->files[of].name, row + 1U, 0));
        return;
    }
    char text[TEXT_MAX];
    file_read(&with->files[of], text);
    TEST_CHECK(with->asked == 0);
    const uint64_t cursor = app_state(with).cursor;
    TEST_CHECK(strtoul(&text[cursor], NULL, 10) == self->marks[letter]);
}

/// Something that changes the marks or the text of the file that is shown.
static void model_step(model *self, app *with, uint32_t random) {
    char keys[48];
    const uint32_t of = with->shown;
    const uint32_t letter = (random >> 8U) % 26U;
    const uint32_t row = (random >> 16U) % self->counts[of];
    const uint32_t what = random % 8U;
    if (what < 3U) {
        (void)snprintf(keys, sizeof(keys), "%uGm%c", row + 1U, (char)('A' + letter));
        self->marks[letter] = self->lines[of][row];
    } else if (what < 5U && self->counts[of] < LINES_MAX) {
        (void)snprintf(keys, sizeof(keys), "%uGO%u<Esc>", row + 1U, self->next);
        model_line(self, of, row, true);
    } else if (what < 7U && self->counts[of] > 1U) {
        (void)snprintf(keys, sizeof(keys), "%uGdd", row + 1U);
        model_line(self, of, row, false);
    } else {
        (void)snprintf(keys, sizeof(keys), ":delmarks %c<CR>", (char)('A' + letter));
        self->marks[letter] = 0;
    }
    app_type(with, keys);
}

static void the_marks_are_where_a_slow_model_says(void) {
    static app with;
    static model self;
    uint32_t random = 7;
    app_start(&with);
    self = (model){.next = 1};
    for (uint32_t index = 0; index < FILES; index += 1) {
        file_close(&with, index);
        self.lines[index][0] = self.next;
        self.counts[index] = 1;
        (void)snprintf(with.files[index].text, TEXT_MAX, "%u", self.next);
        self.next += 1;
        file_open(&with, index, true);
    }
    for (uint32_t round = 0; round < ROUNDS; round += 1) {
        random = (random * 1103515245U) + 12345U;
        const uint32_t value = random >> 4U;
        const uint32_t other = (value >> 3U) % FILES;
        if (value % 8U == 0 && with.files[other].window != 0 && other != with.shown) {
            file_close(&with, other);
        } else if (value % 8U <= 2U) {
            if (with.files[other].window == 0) file_open(&with, other, true);
            with.shown = other;
        } else {
            model_step(&self, &with, value >> 3U);
        }
        model_check(&self, &with, (value >> 12U) % 26U);
    }
    app_end(&with);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(a_mark_goes_to_another_file),
        TEST_CASE(a_key_is_of_the_window_where_it_was_typed),
        TEST_CASE(a_mark_of_another_file_is_of_no_operator),
        TEST_CASE(a_file_without_a_name_has_only_its_own),
        TEST_CASE(the_marks_of_all_the_files_are_shown),
        TEST_CASE(a_mark_stays_when_its_line_goes_away),
        TEST_CASE(a_file_may_be_shorter_when_it_comes_back),
        TEST_CASE(the_marks_are_where_a_slow_model_says)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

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

static void app_start_with(
    app *self, const char *const names[FILES], const char *const texts[FILES]) {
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

static void app_start(app *self) {
    static const char *const names[FILES] = {"src/a.c", "b.txt", "/c d/\u00e9.md"};
    static const char *const texts[FILES] = {
        "one 1\n  one 2\none 3\none 4", "two 1\n  two 2\ntwo 3", "three"};
    app_start_with(self, names, texts);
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

/// Another command that waits, in the first file, and what its keys leave there and in the next
/// one.
typedef struct waiting {
    const char *keys;
    uint32_t request;
    const char *first;
} waiting;

static uint32_t options_ask(app *self, const waiting *row) {
    self->time += 1;
    (void)blk_vim_keys(
        self->vim, self->files[0].window, vim_piece(row->keys), BLK_VIM_KEYS_MAP, self->time);
    blk_vim_event event = {.size = sizeof(event)};
    do {
        TEST_CHECK(blk_vim_event_next(self->vim, &event) == BLK_OK);
    } while (event.kind != BLK_VIM_EVENT_REQUEST || (event.flags & BLK_VIM_EVENT_WAITS) == 0);
    TEST_CHECK(event.request == row->request && event.window_number == self->files[0].window);
    return event.request_number;
}

static blk_result options_say(app *self, uint32_t index, const char *line) {
    return blk_vim_command(self->vim, self->files[index].window, vim_piece(line), self->time);
}

static bool options_are(app *self, uint32_t index, const char *name, const char *value) {
    blk_piece now = {0};
    TEST_CHECK(
        blk_vim_option_get(self->vim, self->files[index].window, vim_piece(name), &now) == BLK_OK);
    if (now.text_bytes == strlen(value) && memcmp(now.text, value, strlen(value)) == 0) return true;
    (void)fprintf(stderr, "%s=%.*s\n", name, (int)now.text_bytes, (const char *)now.text);
    return false;
}

/// A command opens a file, and the app says the options of it before the keys that wait may go on
/// there (#828). The other command goes on as if nobody had said anything.
static void a_new_window_has_its_options_while_a_command_waits(void) {
    static const waiting rows[] = {{":Save|><CR>", BLK_VIM_REQUEST_COMMAND, "\tone\ntwo"},
        {"X>>", BLK_VIM_REQUEST_ACTION, "\tone\ntwo"},
        {"\"+p>>", BLK_VIM_REQUEST_CLIPBOARD_READ, "\toxne\ntwo"},
        {":silent! g/o/Save<CR>>>", BLK_VIM_REQUEST_COMMAND, "one\n\ttwo"},
        {":g/o/Save<CR>>>", BLK_VIM_REQUEST_COMMAND, "one\n\ttwo"}};
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        app self;
        app_start(&self);
        file_close(&self, 0);
        file_close(&self, 1);
        (void)snprintf(self.files[0].text, TEXT_MAX, "one\ntwo");
        (void)snprintf(self.files[1].text, TEXT_MAX, "three\nfour");
        file_open(&self, 0, true);
        TEST_CHECK(blk_vim_command_define(self.vim, vim_piece("Save"), 4, BLK_VIM_COMMAND_WAITS) ==
                   BLK_OK);
        TEST_CHECK(blk_vim_action_define(
                       self.vim, vim_piece("note"), BLK_VIM_ACTION_WAITS, vim_piece("")) == BLK_OK);
        TEST_CHECK(blk_vim_map(self.vim, BLK_VIM_MAP_NORMAL, vim_piece("X"),
                       vim_piece("<Plug>(note)")) == BLK_OK);
        uint32_t number = options_ask(&self, &rows[index]);
        file_open(&self, 1, true);
        TEST_CHECK(options_say(&self, 1, "setlocal ts=4 sw=0 sts=-1 et") == BLK_OK);
        TEST_CHECK(options_say(&self, 1, ":setl cms=#\\ %s \" of Python") == BLK_OK);
        TEST_CHECK(options_are(&self, 1, "tabstop", "4") && options_are(&self, 1, "et", "1"));
        TEST_CHECK(options_are(&self, 1, "commentstring", "# %s"));
        TEST_CHECK(options_are(&self, 0, "tabstop", "8") && options_are(&self, 0, "et", "0"));
        // What is wrong is said in its window, and any other line waits as always.
        TEST_CHECK(options_say(&self, 1, "setlocal nothing") == BLK_UNSUPPORTED);
        self.shown = 1;
        TEST_CHECK(app_says(&self, "E518: Unknown option: nothing"));
        TEST_CHECK(options_say(&self, 1, "setlocal ts=4 ic") == BLK_UNSUPPORTED);
        TEST_CHECK(options_are(&self, 1, "ignorecase", "0"));
        TEST_CHECK(options_say(&self, 1, "set ts=2") == BLK_BUSY);
        TEST_CHECK(options_say(&self, 1, "setlocal ts=2|d") == BLK_BUSY);
        TEST_CHECK(options_say(&self, 1, "d") == BLK_BUSY);
        TEST_CHECK(options_say(&self, 0, "setlocal ts=2") == BLK_BUSY);
        self.shown = 0;
        TEST_CHECK((app_state(&self).flags & BLK_VIM_STATE_WAITING) != 0);
        // Then the first one goes on, with the options of its own window.
        for (uint32_t asked = 0; (app_state(&self).flags & BLK_VIM_STATE_WAITING) != 0;
            asked += 1) {
            TEST_CHECK(asked < 4);
            const blk_vim_reply reply = {.size = sizeof(reply), .text = vim_piece("x")};
            TEST_CHECK(blk_vim_answer(self.vim, number, &reply, self.time) == BLK_OK);
            blk_vim_event event = {.size = sizeof(event)};
            while (blk_vim_event_next(self.vim, &event) == BLK_OK) {
                if (event.kind == BLK_VIM_EVENT_REQUEST) number = event.request_number;
            }
        }
        char text[TEXT_MAX];
        file_read(&self.files[0], text);
        if (strcmp(text, rows[index].first) != 0) (void)fprintf(stderr, "[%s]\n", text);
        TEST_CHECK(strcmp(text, rows[index].first) == 0);
        self.shown = 1;
        app_type(&self, ">>");
        file_read(&self.files[1], text);
        TEST_CHECK(strcmp(text, "    three\nfour") == 0);
        app_end(&self);
    }
}

/// The same while the other window asks something of who types, or while its keys may be a longer
/// mapping, which end first.
static void a_question_does_not_hold_the_options_of_a_new_window(void) {
    app self;
    app_start(&self);
    file_close(&self, 1);
    app_type(&self, ":g/on/s/on/ax/gc<CR>");
    TEST_CHECK(app_state(&self).mode == BLK_VIM_COMMAND_LINE);
    file_open(&self, 1, true);
    TEST_CHECK(options_say(&self, 1, "setlocal ts=4 et") == BLK_OK);
    TEST_CHECK(options_say(&self, 1, "set ts=2") == BLK_BUSY);
    TEST_CHECK(options_say(&self, 0, "setlocal ts=2") == BLK_BUSY);
    TEST_CHECK(options_are(&self, 1, "tabstop", "4") && options_are(&self, 0, "tabstop", "8"));
    TEST_CHECK(app_state(&self).mode == BLK_VIM_COMMAND_LINE);
    app_type(&self, "ynyn");
    char text[TEXT_MAX];
    file_read(&self.files[0], text);
    TEST_CHECK(strcmp(text, "axe 1\n  one 2\naxe 3\none 4") == 0);
    TEST_CHECK(app_state(&self).mode == BLK_VIM_NORMAL);
    TEST_CHECK(blk_vim_map(self.vim, BLK_VIM_MAP_NORMAL, vim_piece("Q"),
                   vim_piece(":Save|><CR>")) == BLK_OK);
    TEST_CHECK(
        blk_vim_map(self.vim, BLK_VIM_MAP_NORMAL, vim_piece("QQ"), vim_piece("dd")) == BLK_OK);
    TEST_CHECK(
        blk_vim_command_define(self.vim, vim_piece("Save"), 4, BLK_VIM_COMMAND_WAITS) == BLK_OK);
    TEST_CHECK(blk_vim_keys(self.vim, self.files[0].window, vim_piece("Q"), BLK_VIM_KEYS_MAP,
                   self.time) == BLK_OK);
    TEST_CHECK((app_state(&self).flags & BLK_VIM_STATE_WAITING) == 0);
    TEST_CHECK(options_say(&self, 1, "setlocal ts=5") == BLK_OK);
    TEST_CHECK(options_are(&self, 1, "tabstop", "5"));
    TEST_CHECK((app_state(&self).flags & BLK_VIM_STATE_WAITING) != 0);
    app_end(&self);
}

/// The keys of another window that may be a longer mapping end with the first key here. If they do
/// not fit there, that is said there, and this key is done.
static void a_key_is_done_after_another_window_had_no_room(void) {
    app self;
    app_start(&self);
    file_close(&self, 0);
    char *lines = self.files[0].text;
    for (uint32_t line = 0; line < 100; line += 1) {
        lines[(size_t)line * 2] = 'a';
        lines[(size_t)line * 2 + 1] = '\n';
    }
    lines[200] = 0;
    file_open(&self, 0, true);
    TEST_CHECK(blk_vim_map(self.vim, BLK_VIM_MAP_NORMAL, vim_piece("Q"),
                   vim_piece(":%s/a/bb/<CR>")) == BLK_OK);
    TEST_CHECK(
        blk_vim_map(self.vim, BLK_VIM_MAP_NORMAL, vim_piece("QQ"), vim_piece("dd")) == BLK_OK);
    TEST_CHECK(blk_vim_keys(self.vim, self.files[0].window, vim_piece("Q"), BLK_VIM_KEYS_MAP,
                   self.time) == BLK_OK);
    self.shown = 1;
    TEST_CHECK(
        blk_vim_keys(self.vim, self.files[1].window, vim_piece("x"), 0, self.time) == BLK_OK);
    char text[TEXT_MAX];
    file_read(&self.files[1], text);
    TEST_CHECK(strcmp(text, "wo 1\n  two 2\ntwo 3") == 0);
    self.shown = 0;
    TEST_CHECK(app_says(&self, "Too many changes for one step of undo"));
    file_read(&self.files[0], text);
    TEST_CHECK(text[0] == 'a');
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

/// The number of the file of a name, or FILES.
static uint32_t app_file_of(const app *self, blk_piece name) {
    for (uint32_t index = 0; index < FILES; index += 1) {
        const char *own = self->files[index].name;
        if (strlen(own) != name.text_bytes) continue;
        if (memcmp(own, name.text, (size_t)name.text_bytes) == 0) return index;
    }
    return FILES;
}

/// What an app does with a request that shows another file. False, and nothing else, if it cannot.
static bool app_shows(app *self, const blk_vim_event *event) {
    const uint32_t bytes = (uint32_t)event->name.text_bytes;
    const char *name = (const char *)event->name.text;
    if (bytes == 5 && memcmp(name, "bnext", 5) == 0) {
        self->shown = (self->shown + 1U) % FILES;
        return true;
    }
    const uint32_t found = app_file_of(self, event->text);
    if (found == FILES) return false;
    self->shown = found;
    return true;
}

/// An app as the one of `docs/guide/vim.md`: it does what Vim asks, one request after another, and
/// says which window it shows by then.
static void app_play(app *self, const char *keys) {
    const uint32_t window = self->files[self->shown].window;
    self->time += 1;
    TEST_CHECK(
        blk_vim_keys(self->vim, window, vim_piece(keys), BLK_VIM_KEYS_MAP, self->time) == BLK_OK);
    blk_vim_event event = {.size = sizeof(event)};
    while (blk_vim_event_next(self->vim, &event) == BLK_OK) {
        if (event.kind != BLK_VIM_EVENT_REQUEST) continue;
        blk_vim_reply reply = {.size = sizeof(reply)};
        reply.is_failed = app_shows(self, &event) ? 0U : 1U;
        reply.window_number = self->files[self->shown].window;
        TEST_CHECK(blk_vim_answer(self->vim, event.request_number, &reply, self->time) == BLK_OK);
    }
}

static void app_start_letters(app *self) {
    static const char *const names[FILES] = {"a", "b", "c"};
    static const char *const texts[FILES] = {
        "a1 b\na2 b\na3 b\na4 b", "b1 x\nb2 x\nb3 x\nb4 x", "c"};
    app_start_with(self, names, texts);
}

static bool app_has(const app *self, uint32_t index, const char *expected) {
    char now[TEXT_MAX];
    file_read(&self->files[index], now);
    if (strcmp(now, expected) == 0) return true;
    (void)fprintf(stderr, "file %u: [%s]\n", index, now);
    return false;
}

/// The keys after a command that shows another file go there, as in Vim: they are of who types, and
/// not of the window where they began (#812). What Neovim 0.13.0 does, with these files.
static const struct {
    const char *keys;
    const char *texts[2];
    uint32_t shown;
    uint32_t mode;
    uint64_t cursor;
} shown_rows[] = {
    {":edit b<CR>x", {"a1 b\na2 b\na3 b\na4 b", "1 x\nb2 x\nb3 x\nb4 x"}, 1, 0, 0},
    {":nnoremap gn :edit b<C-v><CR>GoTODO <C-v><Esc><CR>gn",
        {"a1 b\na2 b\na3 b\na4 b", "b1 x\nb2 x\nb3 x\nb4 x\nTODO "}, 1, 0, 24},
    {"qax:edit b<CR>x:edit a<CR>q@a", {" b\na2 b\na3 b\na4 b", " x\nb2 x\nb3 x\nb4 x"}, 0, 0, 0},
    {"qax:edit b<CR>x:edit a<CR>q2@a", {"b\na2 b\na3 b\na4 b", "x\nb2 x\nb3 x\nb4 x"}, 0, 0, 0},
    {":nnoremap gn :bnext<C-v><CR>dd<CR>gn", {"a1 b\na2 b\na3 b\na4 b", "b2 x\nb3 x\nb4 x"}, 1, 0,
        0},
    {":edit b|d<CR>", {"a1 b\na2 b\na3 b\na4 b", "b2 x\nb3 x\nb4 x"}, 1, 0, 0},
    // Undo goes to the first edit there, as nothing was typed in that file.
    {":buffer b|normal! jwx<CR>u", {"a1 b\na2 b\na3 b\na4 b", "b1 x\nb2 x\nb3 x\nb4 x"}, 1, 0, 8},
    {":g/[23]/buffer b|normal! jx<CR>u", {"a1 b\na2 b\na3 b\na4 b", "b1 x\nb2 x\nb3 x\nb4 x"}, 1, 0,
        5},
    {":edit b|d|edit a|2d<CR>x", {"a1 b\n3 b\na4 b", "b2 x\nb3 x\nb4 x"}, 0, 0, 5},
    {":g/a[23]/edit b|d<CR>x", {"a1 b\na2 b\na3 b\na4 b", "2 x\nb3 x\nb4 x"}, 1, 0, 0},
    {":g/a[23]/d|edit b<CR>x", {"a1 b\na3 b\na4 b", "1 x\nb2 x\nb3 x\nb4 x"}, 1, 0, 0},
    {":g/a[23]/edit b|s/$/!/<CR>x", {"a1 b\na2 b\na3 b\na4 b", "1 x!\nb2 x\nb3 x\nb4 x"}, 1, 0, 0},
    {":2,3normal :buffer b<C-v><CR>x<CR>", {"a1 b\na2 b\na3 b\na4 b", "1 x\nb2 x\n3 x\nb4 x"}, 1, 0,
        9},
    {":2,3normal :buffer b<C-v><CR>x<CR>:edit a<CR>x",
        {"a1 b\n2 b\na3 b\na4 b", "1 x\nb2 x\n3 x\nb4 x"}, 0, 0, 5},
    {":normal :edit b<C-v><CR>Az<CR>x", {"a1 b\na2 b\na3 b\na4 b", "b1 x\nb2 x\nb3 x\nb4 x"}, 1, 0,
        3},
    {":normal :edit b<C-v><CR>dd<CR>u", {"a1 b\na2 b\na3 b\na4 b", "b1 x\nb2 x\nb3 x\nb4 x"}, 1, 0,
        0},
    {"i<C-o>:edit b<CR>new<Esc>u", {"a1 b\na2 b\na3 b\na4 b", "b1 x\nb2 x\nb3 x\nb4 x"}, 1, 0, 0},
    {"3ix<C-o>:edit b<CR>y<Esc>", {"xa1 b\na2 b\na3 b\na4 b", "yb1 x\nb2 x\nb3 x\nb4 x"}, 1, 0, 0},
    {"R<C-o>:edit b<CR>new<Esc>", {"a1 b\na2 b\na3 b\na4 b", "newx\nb2 x\nb3 x\nb4 x"}, 1, 0, 2},
    {"d:edit b<CR>x", {"a1 b\na2 b\na3 b\na4 b", "1 x\nb2 x\nb3 x\nb4 x"}, 1, 0, 0},
    {"v:<C-u>edit b<CR>jx", {"a1 b\na2 b\na3 b\na4 b", "b1 x\n2 x\nb3 x\nb4 x"}, 1, 0, 5},
    {"vj:<C-u>edit b<CR>x", {"a1 b\na2 b\na3 b\na4 b", "1 x\nb2 x\nb3 x\nb4 x"}, 1, 0, 0},
    {"2x:edit b<CR>.", {" b\na2 b\na3 b\na4 b", " x\nb2 x\nb3 x\nb4 x"}, 1, 0, 0},
    {"x:edit b<CR>xu:edit a<CR>u", {"a1 b\na2 b\na3 b\na4 b", "b1 x\nb2 x\nb3 x\nb4 x"}, 0, 0, 0},
    {":edit b<CR>jx:edit a<CR>x:edit b<CR>x", {"1 b\na2 b\na3 b\na4 b", "b1 x\n x\nb3 x\nb4 x"}, 1,
        0, 5},
    {"yy:edit b<CR>p", {"a1 b\na2 b\na3 b\na4 b", "b1 x\na1 b\nb2 x\nb3 x\nb4 x"}, 1, 0, 5},
    {":s/a/z/|edit b|s/b/z/<CR>", {"z1 b\na2 b\na3 b\na4 b", "z1 x\nb2 x\nb3 x\nb4 x"}, 1, 0, 0},
    {":nnoremap gn $gfx<CR>gn", {"a1 b\na2 b\na3 b\na4 b", "1 x\nb2 x\nb3 x\nb4 x"}, 1, 0, 0},
    {"$gfGoTODO<Esc>", {"a1 b\na2 b\na3 b\na4 b", "b1 x\nb2 x\nb3 x\nb4 x\nTODO"}, 1, 0, 23},
    {"i<C-o>:edit b<CR>new<Esc>", {"a1 b\na2 b\na3 b\na4 b", "newb1 x\nb2 x\nb3 x\nb4 x"}, 1, 0, 2},
    {"i<C-o>:edit b<CR>new<Esc>u", {"a1 b\na2 b\na3 b\na4 b", "b1 x\nb2 x\nb3 x\nb4 x"}, 1, 0, 0},
    {"i<C-o>:edit b<CR>new<C-o>:edit a<CR>old<Esc>",
        {"olda1 b\na2 b\na3 b\na4 b", "newb1 x\nb2 x\nb3 x\nb4 x"}, 0, 0, 2},
    {"3ix<C-o>:edit b<CR>y<Esc>", {"xa1 b\na2 b\na3 b\na4 b", "yb1 x\nb2 x\nb3 x\nb4 x"}, 1, 0, 0},
    {"A;<C-o>:edit b<CR>;<Esc>", {"a1 b;\na2 b\na3 b\na4 b", ";b1 x\nb2 x\nb3 x\nb4 x"}, 1, 0, 0},
    {"R<C-o>:edit b<CR>new<Esc>", {"a1 b\na2 b\na3 b\na4 b", "newx\nb2 x\nb3 x\nb4 x"}, 1, 0, 2},
    {"R<C-o>:edit b|d<CR>new<Esc>", {"a1 b\na2 b\na3 b\na4 b", "newx\nb3 x\nb4 x"}, 1, 0, 2},
    {":inoremap jk <C-v><C-o>:edit b<C-v><CR>new<CR>ijk<Esc>",
        {"a1 b\na2 b\na3 b\na4 b", "newb1 x\nb2 x\nb3 x\nb4 x"}, 1, 0, 2},
    {":nnoremap gn :edit b<C-v><CR>Go<CR>gnword<Esc>",
        {"a1 b\na2 b\na3 b\na4 b", "b1 x\nb2 x\nb3 x\nb4 x\nword"}, 1, 0, 23},
    {"yy:edit b<CR>p:edit a<CR>p", {"a1 b\na1 b\na2 b\na3 b\na4 b", "b1 x\na1 b\nb2 x\nb3 x\nb4 x"},
        0, 0, 5},
    {":edit b<CR>jmx:edit a<CR>:edit b<CR>G`xx",
        {"a1 b\na2 b\na3 b\na4 b", "b1 x\n2 x\nb3 x\nb4 x"}, 1, 0, 5},
    {":g/a[23]/normal :edit b<C-v><CR>x<CR>", {"a1 b\na2 b\na3 b\na4 b", "1 x\nb2 x\nb3 x\nb4 x"},
        1, 0, 0},
    {":g/a[23]/edit b<CR>x", {"a1 b\na2 b\na3 b\na4 b", "1 x\nb2 x\nb3 x\nb4 x"}, 1, 0, 0},
    {"i<C-o>:normal :edit b<C-v><CR>x<CR>new<Esc>",
        {"a1 b\na2 b\na3 b\na4 b", "new1 x\nb2 x\nb3 x\nb4 x"}, 1, 0, 2},
    {"c2l<C-o>:edit b<CR>q<Esc>.", {" b\na2 b\na3 b\na4 b", "qqb1 x\nb2 x\nb3 x\nb4 x"}, 1, 0, 0},
    {"$i<C-o>:edit b|normal $<CR>z<Esc>", {"a1 b\na2 b\na3 b\na4 b", "b1 xz\nb2 x\nb3 x\nb4 x"}, 1,
        0, 4},
};

static void the_keys_go_where_the_app_goes(void) {
    for (uint32_t index = 0; index < sizeof(shown_rows) / sizeof(shown_rows[0]); index += 1) {
        app self;
        app_start_letters(&self);
        app_play(&self, shown_rows[index].keys);
        const blk_vim_state state = app_state(&self);
        const uint32_t shown = self.shown;
        bool is_right = shown == shown_rows[index].shown && state.mode == shown_rows[index].mode &&
                        state.cursor == shown_rows[index].cursor;
        for (uint32_t at = 0; at < 2; at += 1) {
            if (!app_has(&self, at, shown_rows[index].texts[at])) is_right = false;
        }
        if (!is_right) {
            (void)fprintf(stderr, "%s: file %u, mode %u, cursor %u\n", shown_rows[index].keys,
                shown, state.mode, (uint32_t)state.cursor);
        }
        TEST_CHECK(is_right);
        app_end(&self);
    }
}

/// What a command does in the window where it goes on is a step of undo of its own there, and not
/// more of the last one that was typed in it (#829). What Neovim 0.13.0 does: the first line of `b`
/// after all the keys, and after each `u`.
static void a_command_that_goes_on_in_another_file_is_one_step_there(void) {
    static const struct {
        struct {
            uint32_t file; // Where it is typed.
            const char *keys;
        } typed[3];
        const char *lines[3];
    } rows[] = {
        {{{1, "Az<Esc>"}, {0, ":edit b|s/$/!/<CR>"}}, {"b1 xz!", "b1 xz", "b1 x"}},
        {{{0, ":edit b|s/$/!/<CR>"}, {0, ":edit b|s/$/?/<CR>"}}, {"b1 x!?", "b1 x!", "b1 x"}},
        {{{0, ":nnoremap gn :edit b<C-v><CR>x<CR>gn"}, {0, "gn"}}, {" x", "1 x", "b1 x"}},
        {{{0, ":edit b|s/$/!/<CR>"}, {0, "qa:edit b|s/$/?/<CR>q"}}, {"b1 x!?", "b1 x!", "b1 x"}},
        {{{0, ":edit b|s/$/!/|edit a|edit b|s/$/?/<CR>"}}, {"b1 x!?", "b1 x!", "b1 x"}},
        {{{0, ":edit b|s/$/!/|s/$/?/<CR>"}}, {"b1 x!?", "b1 x", "b1 x"}},
        {{{0, ":edit b|s/$/!/|edit a|s/$/;/|edit b|s/$/?/<CR>"}}, {"b1 x!?", "b1 x!", "b1 x"}},
        {{{1, "x"}, {0, ":edit b|normal! xx<CR>"}}, {"x", "1 x", "b1 x"}},
        {{{0, ":nnoremap gn :edit b<C-v><CR>xx<CR>gn"}}, {" x", "b1 x", "b1 x"}},
        {{{1, "Az<Esc>"}, {0, "i<C-o>:edit b<CR>new<Esc>"}}, {"b1 xnewz", "b1 xz", "b1 x"}},
        {{{1, "Az<Esc>"}, {0, ":g/a[23]/edit b|s/$/!/<CR>"}}, {"b1 xz!", "b1 xz", "b1 x"}},
        {{{1, "x"}, {0, ":edit b<CR>."}, {0, ":edit b|normal! x<CR>"}}, {"x", " x", "1 x"}},
    };
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        app self;
        app_start_letters(&self);
        for (uint32_t at = 0; at < 3 && rows[index].typed[at].keys != NULL; at += 1) {
            self.shown = rows[index].typed[at].file;
            app_play(&self, rows[index].typed[at].keys);
        }
        self.shown = 1;
        for (uint32_t undone = 0; undone < 3; undone += 1) {
            char wanted[TEXT_MAX];
            (void)snprintf(
                wanted, sizeof(wanted), "%s\nb2 x\nb3 x\nb4 x", rows[index].lines[undone]);
            const bool is_right = app_has(&self, 1, wanted);
            if (!is_right) (void)fprintf(stderr, "row %u, after %u undos\n", index, undone);
            TEST_CHECK(is_right);
            app_play(&self, "u");
        }
        app_end(&self);
    }
}

/// Whatever somebody left open in the other window, the keys are of Normal mode there, as they are
/// in Vim after `:edit`.
static void the_other_window_starts_in_normal_mode(void) {
    static const char *const lefts[] = {"", "i", "R", "A", "v", "Vj", "<C-v>j", ":s/x", "/x", "d",
        "\"a", "3", "f", "<C-w>", ":s/x/y/c<CR>", "i<C-o>", "i<C-v>", "<C-\\>"};
    for (uint32_t index = 0; index < sizeof(lefts) / sizeof(lefts[0]); index += 1) {
        app self;
        app_start_letters(&self);
        self.shown = 1;
        app_play(&self, lefts[index]);
        self.shown = 0;
        app_play(&self, "x:edit b<CR>ggdd:edit a<CR>x");
        const bool is_right = app_has(&self, 0, " b\na2 b\na3 b\na4 b") &&
                              app_has(&self, 1, "b2 x\nb3 x\nb4 x");
        if (!is_right) (void)fprintf(stderr, "after %s\n", lefts[index]);
        TEST_CHECK(is_right);
        TEST_CHECK(app_state(&self).mode == BLK_VIM_NORMAL);
        self.shown = 1;
        TEST_CHECK(app_state(&self).mode == BLK_VIM_NORMAL);
        app_end(&self);
    }
}

/// `blk_vim_escape` does the same in its window: a CTRL-\\ that waited took the next key.
static void nothing_waits_after_an_escape_of_the_app(void) {
    static const char *const lefts[] = {"i", "v", "d", "f", "3", "\"a", ":s", "<C-w>", "<C-\\>"};
    for (uint32_t index = 0; index < sizeof(lefts) / sizeof(lefts[0]); index += 1) {
        app self;
        app_start_letters(&self);
        app_play(&self, lefts[index]);
        TEST_CHECK(blk_vim_escape(self.vim, self.files[0].window, 2) == BLK_OK);
        app_play(&self, "x");
        TEST_CHECK(app_has(&self, 0, "1 b\na2 b\na3 b\na4 b"));
        app_end(&self);
    }
}

/// The app has the keys of its windows, as CTRL-W, in actions that wait.
static void an_action_may_go_to_another_window(void) {
    app self;
    app_start_letters(&self);
    const blk_piece name = vim_piece("bnext");
    TEST_CHECK(
        blk_vim_action_define(self.vim, name, BLK_VIM_ACTION_WAITS, (blk_piece){0}) == BLK_OK);
    TEST_CHECK(blk_vim_map(self.vim, BLK_VIM_MAP_NORMAL, vim_piece("<C-w>w"),
                   vim_piece("<Plug>(bnext)")) == BLK_OK);
    app_play(&self, "qqx<C-w>wxq");
    TEST_CHECK(app_has(&self, 0, "1 b\na2 b\na3 b\na4 b"));
    TEST_CHECK(app_has(&self, 1, "1 x\nb2 x\nb3 x\nb4 x"));
    self.shown = 0;
    app_play(&self, "@q");
    TEST_CHECK(self.shown == 1);
    TEST_CHECK(app_has(&self, 0, " b\na2 b\na3 b\na4 b"));
    TEST_CHECK(app_has(&self, 1, " x\nb2 x\nb3 x\nb4 x"));
    app_end(&self);
}

/// The request of a line, and whether it waits. Only what comes after it needs the answer.
static uint32_t app_asks(app *self, const char *keys, bool *waits) {
    const uint32_t window = self->files[self->shown].window;
    self->time += 1;
    TEST_CHECK(
        blk_vim_keys(self->vim, window, vim_piece(keys), BLK_VIM_KEYS_MAP, self->time) == BLK_OK);
    blk_vim_event event = {.size = sizeof(event)};
    uint32_t number = 0;
    while (blk_vim_event_next(self->vim, &event) == BLK_OK) {
        if (event.kind != BLK_VIM_EVENT_REQUEST) continue;
        TEST_CHECK(number == 0);
        number = event.request_number;
        *waits = (event.flags & BLK_VIM_EVENT_WAITS) != 0;
    }
    TEST_CHECK(number > 0);
    return number;
}

/// The same answer to a request, and to each one that comes after it. It gives how many there were.
static uint32_t app_answers(app *self, uint32_t number, const blk_vim_reply *reply) {
    uint32_t answered = 0;
    while (number != 0) {
        TEST_CHECK(blk_vim_answer(self->vim, number, reply, self->time) == BLK_OK);
        answered += 1;
        TEST_CHECK(answered < 100);
        number = 0;
        blk_vim_event event = {.size = sizeof(event)};
        while (blk_vim_event_next(self->vim, &event) == BLK_OK) {
            if (event.kind == BLK_VIM_EVENT_REQUEST) number = event.request_number;
        }
    }
    return answered;
}

static void what_comes_after_a_command_waits_for_the_app(void) {
    static const struct {
        const char *keys;
        bool waits;
        const char *text; // If the app stays there.
        const char *failed;
    } rows[] = {// An error takes the keys of a mapping away, and not the ones that somebody typed.
        {":write<CR>", false, "a1 b\na2 b\na3 b\na4 b", "a1 b\na2 b\na3 b\na4 b"},
        {":write|d<CR>", true, "a2 b\na3 b\na4 b", "a1 b\na2 b\na3 b\na4 b"},
        {":d|write<CR>", false, "a2 b\na3 b\na4 b", "a2 b\na3 b\na4 b"},
        {":silent! write|d<CR>", true, "a2 b\na3 b\na4 b", "a2 b\na3 b\na4 b"},
        {":g/a[23]/write|d<CR>", true, "a1 b\na4 b", "a1 b\na2 b\na3 b\na4 b"},
        {":g/a[23]/write<CR>x", true, "a1 b\na2 b\n3 b\na4 b", "a1 b\n2 b\na3 b\na4 b"},
        {":2,3normal :write<C-v><CR>x<CR>", true, "a1 b\n2 b\n3 b\na4 b", "a1 b\na2 b\na3 b\na4 b"},
        {":silent! g/a[23]/write|d<CR>", true, "a1 b\na4 b", "a1 b\na4 b"},
        {":nnoremap gn :silent! write<C-v><CR>x<CR>gn", true, "1 b\na2 b\na3 b\na4 b",
            "1 b\na2 b\na3 b\na4 b"},
        {":write<CR>x", true, "1 b\na2 b\na3 b\na4 b", "1 b\na2 b\na3 b\na4 b"},
        {"d:write<CR>x", true, "1 b\na2 b\na3 b\na4 b", "1 b\na2 b\na3 b\na4 b"},
        {":nnoremap gn :write<C-v><CR>x<CR>gn", true, "1 b\na2 b\na3 b\na4 b",
            "a1 b\na2 b\na3 b\na4 b"},
        {"iz<C-o>:write<CR>y<Esc>", true, "zya1 b\na2 b\na3 b\na4 b", "zya1 b\na2 b\na3 b\na4 b"}};
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        for (uint32_t is_failed = 0; is_failed < 2; is_failed += 1) {
            app self;
            app_start_letters(&self);
            bool waits = false;
            const uint32_t number = app_asks(&self, rows[index].keys, &waits);
            TEST_CHECK(waits == rows[index].waits);
            const blk_vim_reply reply = {.size = sizeof(reply), .is_failed = is_failed};
            TEST_CHECK(app_answers(&self, number, &reply) > 0);
            const char *expected = is_failed != 0 ? rows[index].failed : rows[index].text;
            const bool is_right = app_has(&self, 0, expected);
            if (!is_right) (void)fprintf(stderr, "%s, %u\n", rows[index].keys, is_failed);
            TEST_CHECK(is_right);
            TEST_CHECK((app_state(&self).flags & BLK_VIM_STATE_WAITING) == 0);
            app_end(&self);
        }
    }
}

static void an_answer_says_a_window_that_is_there(void) {
    app self;
    app_start_letters(&self);
    bool waits = false;
    const uint32_t number = app_asks(&self, ":edit b|d<CR>x", &waits);
    TEST_CHECK(waits);
    blk_vim_reply reply = {.size = sizeof(reply), .window_number = 99};
    TEST_CHECK(blk_vim_answer(self.vim, number, &reply, 2) == BLK_INVALID);
    reply.window_number = self.files[1].window;
    reply.reserved_more = 1;
    TEST_CHECK(blk_vim_answer(self.vim, number, &reply, 2) == BLK_UNSUPPORTED);
    TEST_CHECK((app_state(&self).flags & BLK_VIM_STATE_WAITING) != 0);
    // The message shows where the person looks. The rest of the line ends, and the key that
    // somebody typed is done there.
    reply.reserved_more = 0;
    reply.is_failed = 1;
    reply.message = vim_piece("read only");
    TEST_CHECK(blk_vim_answer(self.vim, number, &reply, 2) == BLK_OK);
    TEST_CHECK(app_state(&self).message.text_bytes == 0);
    self.shown = 1;
    TEST_CHECK(app_says(&self, "read only"));
    TEST_CHECK(app_has(&self, 0, "a1 b\na2 b\na3 b\na4 b"));
    TEST_CHECK(app_has(&self, 1, "1 x\nb2 x\nb3 x\nb4 x"));
    // Also the one of a request that nothing waited for.
    self.shown = 0;
    const uint32_t last = app_asks(&self, ":edit b<CR>", &waits);
    TEST_CHECK(!waits);
    reply.message = vim_piece("4 lines");
    TEST_CHECK(blk_vim_answer(self.vim, last, &reply, 3) == BLK_OK);
    self.shown = 1;
    TEST_CHECK(app_says(&self, "4 lines"));
    app_end(&self);
}

/// Two windows of one text: `:split` without a name. A `:g` goes on, for its lines are there too.
static void a_window_of_the_same_text_has_the_same_lines(void) {
    app self;
    app_start_letters(&self);
    uint32_t window = 0;
    blk_editor *editor = NULL;
    const blk_editor_options options = {.size = sizeof(options),
        .allocator = app_allocator(&self.memory),
        .document = self.files[0].document};
    TEST_CHECK(blk_editor_create(&options, &editor) == BLK_OK);
    TEST_CHECK(blk_vim_window_open(self.vim, options.document, editor, NULL, &window) == BLK_OK);
    bool waits = false;
    const uint32_t number = app_asks(&self, ":g/a[134]/split|d<CR>:write<CR>x", &waits);
    const blk_vim_reply reply = {.size = sizeof(reply), .window_number = window};
    TEST_CHECK(app_answers(&self, number, &reply) == 4);
    TEST_CHECK(app_has(&self, 0, "2 b"));
    TEST_CHECK(blk_vim_window_close(self.vim, window) == BLK_OK);
    blk_editor_destroy(editor);
    app_end(&self);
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
        TEST_CASE(a_new_window_has_its_options_while_a_command_waits),
        TEST_CASE(a_question_does_not_hold_the_options_of_a_new_window),
        TEST_CASE(a_key_is_done_after_another_window_had_no_room),
        TEST_CASE(a_key_is_of_the_window_where_it_was_typed),
        TEST_CASE(the_keys_go_where_the_app_goes),
        TEST_CASE(a_command_that_goes_on_in_another_file_is_one_step_there),
        TEST_CASE(the_other_window_starts_in_normal_mode),
        TEST_CASE(nothing_waits_after_an_escape_of_the_app),
        TEST_CASE(an_action_may_go_to_another_window),
        TEST_CASE(what_comes_after_a_command_waits_for_the_app),
        TEST_CASE(an_answer_says_a_window_that_is_there),
        TEST_CASE(a_window_of_the_same_text_has_the_same_lines),
        TEST_CASE(a_mark_of_another_file_is_of_no_operator),
        TEST_CASE(a_file_without_a_name_has_only_its_own),
        TEST_CASE(the_marks_of_all_the_files_are_shown),
        TEST_CASE(a_mark_stays_when_its_line_goes_away),
        TEST_CASE(a_file_may_be_shorter_when_it_comes_back),
        TEST_CASE(the_marks_are_where_a_slow_model_says)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

// A file of any size in a terminal: a log of 100 GB opens at once, and is read, edited, searched
// and saved with some 40 MiB of memory. `terminal.c` has the rest of what an editor does.
//
//     blinky_large_example FILE
//     blinky_large_example --show COLUMNSxROWS FILE
//
// The arrows, Page Up and Page Down move, Home and End go to the ends of the line, and with Ctrl to
// the ones of the file. Ctrl+G goes to a line, as `5000`, or to a part of the file, as `50%`.
// Ctrl+F finds, F3 finds the next one, and Escape closes the question. Ctrl+B marks where the
// cursor is, and Ctrl+K deletes from there to the cursor, even if it is most of the file. Ctrl+Z
// and Ctrl+Y undo and redo, Ctrl+S saves and Ctrl+Q quits.
//
// The lines are counted while nobody writes a key, and what another program adds at the end comes
// in by itself. With `--show` the keys come from a file, and the last screen is printed.
#define BLK_UNSTABLE
#include <blinky.h>
#include <blinky_large.h>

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
#include <time.h>
#include <unistd.h>

#define CANNOT_READ (-200) // Ours: the ones of `blinky_large.h` are from -100 to -103.
#define MARGIN 13U         // Columns of the number of the line.
#define COLUMNS_MAX 1024U
#define ROWS_MAX 500U
#define COPY_BYTES 1048576U
#define CONTROL(letter) ((uint32_t)(letter) & 0x1FU)

typedef struct app {
    char *path;
    char *beside; // Where it is saved before it takes the name of the other one.
    int file;
    uint64_t file_bytes;
    struct timespec changed;
    blk_large *large;
    blk_large_find *find;
    blk_document *document;
    blk_editor *editor;
    blk_view *view;
    uint32_t columns;
    uint32_t rows;
    bool is_terminal;
    bool is_counting;
    bool is_leaving; // Ctrl+Q was pressed with something that is not saved.
    bool is_over;
    bool has_mark;
    uint64_t mark;        // A byte of the file.
    uint64_t edits_saved; // `edits` of the large file when it was saved.
    char asking;          // The letter of the question that is open, or zero.
    char answer[256];
    uint32_t answer_bytes;
    char pattern[256];
    uint32_t pattern_bytes;
    char message[160];
} app;

// Memory, results and the file --------------------------------------------------------------------

static void *allocate(void *context, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    const uint64_t rounded = (size_bytes + alignment_bytes - 1U) / alignment_bytes;
    return aligned_alloc((size_t)alignment_bytes, (size_t)(rounded * alignment_bytes));
}

static void release(void *context, void *memory, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    (void)size_bytes;
    (void)alignment_bytes;
    free(memory);
}

static const blk_allocator allocator = {.allocate = allocate, .release = release};

static void say(app *self, const char *message) {
    (void)snprintf(self->message, sizeof(self->message), "%s", message);
}

static void check(blk_result result, const char *what) {
    if (result == BLK_OK || result == BLK_NOTHING_TO_DO) return;
    (void)fprintf(stderr, "%s: %d\n", what, (int)result);
    exit(EXIT_FAILURE);
}

// What may go wrong with any file is said, and the app goes on.
static bool went_well(app *self, blk_result result) {
    if (result == BLK_OK) return true;
    if (result == BLK_LARGE_NOT_UTF8) {
        say(self, "There is something near here that is not UTF-8, so it cannot be edited");
    } else if (result == BLK_LIMIT_REACHED) {
        say(self, "There is no room for more edits until the file is saved");
    } else if (result == BLK_LARGE_CHANGED) {
        say(self, "Another program changed the file");
    } else if (result == CANNOT_READ) {
        say(self, "The file cannot be read");
    } else if (result != BLK_NOTHING_TO_DO) {
        (void)snprintf(self->message, sizeof(self->message), "It cannot be: %d", (int)result);
    }
    return false;
}

static blk_result file_read(
    void *context, uint64_t byte, uint8_t *buffer, uint64_t bytes, uint64_t *read_bytes) {
    const app *self = context;
    *read_bytes = 0;
    while (*read_bytes < bytes) {
        const ssize_t now = pread(self->file, &buffer[*read_bytes], (size_t)(bytes - *read_bytes),
            (off_t)(byte + *read_bytes));
        if (now < 0 && errno == EINTR) continue;
        if (now < 0) return CANNOT_READ;
        if (now == 0) break; // It is shorter now.
        *read_bytes += (uint64_t)now;
    }
    return BLK_OK;
}

static blk_large_info info_of(const app *self) {
    blk_large_info info = {.size = sizeof(info)};
    check(blk_large_info_get(self->large, &info), "look at the file");
    return info;
}

// Moving ------------------------------------------------------------------------------------------

static uint64_t cursor_place(const app *self) {
    blk_selection selection = {.cursor = 0};
    (void)blk_editor_selections(self->editor, &selection, 1);
    return selection.cursor;
}

static uint64_t cursor_byte(app *self) {
    blk_large_place_info place = {.size = sizeof(place)};
    return went_well(self, blk_large_place(self->large, cursor_place(self), &place)) ? place.byte
                                                                                     : 0;
}

static void cursor_set(app *self, uint64_t start, uint64_t end, uint32_t reveal) {
    const blk_selection selection = {.anchor = start, .cursor = end};
    check(blk_editor_select(self->editor, &selection, 1, NULL), "move the cursor");
    check(blk_view_reveal(self->view, start, end, reveal, 0), "move the screen");
}

static void go_to_byte(app *self, uint64_t byte) {
    uint64_t place = 0;
    if (!went_well(self, blk_large_show(self->large, byte, &place))) return;
    cursor_set(self, place, place, BLK_REVEAL_CENTER_OUTSIDE);
}

static void go_to_line(app *self, uint64_t line) {
    uint64_t place = 0;
    blk_result result = blk_large_show_line(self->large, line, &place);
    // An app with more to do would say how it goes, and let the person cancel it.
    while (
        result == BLK_LARGE_NOT_COUNTED && went_well(self, blk_large_count_run(self->large, 256))) {
        result = blk_large_show_line(self->large, line, &place);
    }
    if (result == BLK_INVALID) {
        say(self, "The file does not have so many lines");
    } else if (went_well(self, result)) {
        cursor_set(self, place, place, BLK_REVEAL_CENTER_OUTSIDE);
    }
}

// Edits -------------------------------------------------------------------------------------------

static void command_run(
    app *self, uint32_t kind, uint32_t flags, const char *text, uint64_t bytes) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = kind,
        .flags = flags,
        .text = (const uint8_t *)text,
        .text_bytes = bytes};
    if (!went_well(self, blk_editor_do(self->editor, &command, NULL))) return;
    const blk_result result = blk_large_edited(self->large, 0);
    if (went_well(self, result)) self->has_mark = false;
    const uint64_t place = cursor_place(self);
    check(blk_view_reveal(self->view, place, place, BLK_REVEAL_NEAREST, 0), "move the screen");
}

static void undo_run(app *self, uint32_t is_redo) {
    blk_large_undone undone = {.size = sizeof(undone), .is_more = 1};
    while (undone.is_more != 0) {
        if (!went_well(self, blk_large_undo(self->large, is_redo, &undone))) return;
    }
    self->has_mark = false;
    cursor_set(self, undone.start, undone.end, BLK_REVEAL_CENTER_OUTSIDE);
}

static void marked_delete(app *self) {
    if (!self->has_mark) {
        say(self, "Ctrl+B marks where it starts");
        return;
    }
    const uint64_t byte = cursor_byte(self);
    blk_large_erased erased = {.size = sizeof(erased),
        .start = byte < self->mark ? byte : self->mark,
        .end = byte < self->mark ? self->mark : byte};
    blk_result result = BLK_OK;
    while (result == BLK_OK) result = blk_large_erase(self->large, &erased);
    (void)went_well(self, result);
    if (erased.has_changed == 0) return;
    self->has_mark = false;
    go_to_byte(self, erased.end);
}

// Finding -----------------------------------------------------------------------------------------

static void find_next(app *self) {
    if (self->pattern_bytes == 0) return;
    blk_large_find_options options = {.size = sizeof(options),
        .pattern = (const uint8_t *)self->pattern,
        .pattern_bytes = self->pattern_bytes,
        .from = cursor_byte(self)};
    blk_large_found found = {.size = sizeof(found)};
    // Up to the end, and then once more from the start.
    for (uint32_t turn = 0; turn < 2U && found.text_bytes == 0; turn += 1) {
        blk_result result = BLK_OK;
        while (result == BLK_OK && found.text_bytes == 0) {
            result = blk_large_find_next(self->find, &options, &found);
            options.from = found.next;
        }
        if (result != BLK_NOTHING_TO_DO && !went_well(self, result)) return;
        if (result == BLK_NOTHING_TO_DO) options.from = 0;
    }
    if (found.text_bytes == 0) {
        say(self, "It is not in the file");
        return;
    }
    uint64_t place = 0;
    if (!went_well(self, blk_large_show(self->large, found.start, &place))) return;
    cursor_set(self, place, place + found.text_bytes, BLK_REVEAL_CENTER_OUTSIDE);
}

// The answer to the question of the last line.
static void answer_take(app *self) {
    const char asked = self->asking;
    self->asking = 0;
    self->answer[self->answer_bytes] = 0;
    if (self->answer_bytes == 0) return;
    if (asked == 'f') {
        memcpy(self->pattern, self->answer, self->answer_bytes);
        self->pattern_bytes = self->answer_bytes;
        find_next(self);
        return;
    }
    char *end = NULL;
    const uint64_t number = strtoull(self->answer, &end, 10);
    if (*end == '%' && number <= 100U) {
        go_to_byte(self, info_of(self).bytes / 100U * number);
    } else if (*end == 0 && number > 0) {
        go_to_line(self, number - 1U);
    } else {
        say(self, "A line, as 5000, or a part of the file, as 50%");
    }
}

// Saving ------------------------------------------------------------------------------------------

static bool file_write(int file, const uint8_t *data, uint64_t count) {
    for (uint64_t written = 0; written < count;) {
        const ssize_t now = write(file, &data[written], (size_t)(count - written));
        if (now == 0) errno = EIO;
        if (now <= 0 && errno != EINTR) return false;
        if (now > 0) written += (uint64_t)now;
    }
    return true;
}

static bool copy_write(app *self, int file, const blk_large_info *info) {
    static uint8_t copy[COPY_BYTES];
    static const uint8_t mark[] = {0xEF, 0xBB, 0xBF};
    if (info->has_mark != 0 && !file_write(file, mark, sizeof(mark))) return false;
    uint64_t copied = 0;
    for (uint64_t byte = 0;; byte += copied) {
        const blk_result result = blk_large_copy(self->large, byte, copy, sizeof(copy), &copied);
        if (result != BLK_OK) return went_well(self, result);
        if (copied == 0) break;
        if (!file_write(file, copy, copied)) return false;
    }
    // With the keys in a file it is a test, which does not wait for the disk.
    if (!self->is_terminal) return true;
    while (fsync(file) != 0) {
        if (errno != EINTR) return false;
    }
    return true;
}

// When it was written the last time.
static struct timespec written_at(const struct stat *file) {
#ifdef __APPLE__
    return file->st_mtimespec;
#else
    return file->st_mtim;
#endif
}

static void file_stamp(app *self) {
    struct stat now;
    if (fstat(self->file, &now) != 0) return;
    self->file_bytes = (uint64_t)now.st_size;
    self->changed = written_at(&now);
}

// Always to another file, as the old one is still where the pages are read from.
static void file_save(app *self) {
    struct stat before;
    const int file = open(self->beside, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, S_IRUSR | S_IWUSR);
    if (file < 0) {
        (void)snprintf(self->message, sizeof(self->message), "It cannot make a new file: %s",
            strerror(errno)); // NOLINT(concurrency-mt-unsafe): there is one thread.
        return;
    }
    const blk_large_info info = info_of(self);
    self->message[0] = 0;
    const bool is_written = fstat(self->file, &before) == 0 &&
                            fchmod(file, before.st_mode & 07777U) == 0 &&
                            copy_write(self, file, &info) && rename(self->beside, self->path) == 0;
    if (!is_written) {
        if (self->message[0] == 0)
            say(self, "The disk does not take it, and the file is as it was");
        (void)unlink(self->beside);
        (void)close(file);
        return;
    }
    (void)close(self->file);
    self->file = file;
    check(blk_large_saved(self->large, info.edits), "go on with the new file");
    self->edits_saved = info_of(self).edits;
    file_stamp(self);
    say(self, "Saved");
}

// If another program changed the file. What was edited stays.
static bool file_follow(app *self) {
    struct stat now;
    if (fstat(self->file, &now) != 0) return false;
    const uint64_t bytes = (uint64_t)now.st_size;
    const struct timespec written = written_at(&now);
    const bool is_same_time = written.tv_sec == self->changed.tv_sec &&
                              written.tv_nsec == self->changed.tv_nsec;
    if (is_same_time && bytes == self->file_bytes) return false;
    const bool was_saved = info_of(self).edits == self->edits_saved;
    const bool is_longer = bytes > self->file_bytes;
    const uint64_t byte = cursor_byte(self);
    self->message[0] = 0;
    const blk_result result = blk_large_file_set(
        self->large, bytes, is_longer ? 0U : BLK_LARGE_IS_REPLACED);
    file_stamp(self);
    self->is_counting = true;
    if (!went_well(self, result)) return true;
    if (was_saved) self->edits_saved = info_of(self).edits;
    if (is_longer) return true;
    const uint64_t end = info_of(self).bytes;
    go_to_byte(self, byte < end ? byte : end);
    say(self, "Another program changed the file");
    return true;
}

// The screen --------------------------------------------------------------------------------------

static blk_view_settings settings_of(const app *self) {
    blk_view_settings settings = {.size = sizeof(settings)};
    check(blk_view_settings_usual(&settings), "ask for the usual settings");
    settings.flags &= ~(BLK_VIEW_MEASURES_LETTERS | BLK_VIEW_PAST_LAST_LINE);
    settings.width = self->columns - MARGIN;
    settings.height = self->rows - 1U;
    settings.row_height = 1;
    settings.units = 1;
    settings.narrow = 1;
    settings.wide = 2;
    settings.control = 1;
    settings.wrap = BLK_WRAP_OFF;
    settings.reveal_left = 4;
    settings.reveal_right = 2;
    settings.bar_width = 0;
    settings.bar_height = 0;
    return settings;
}

static bool screen_size(app *self) {
    struct winsize size;
    if (!self->is_terminal || ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) != 0) return false;
    if (size.ws_col <= MARGIN + 2U || size.ws_row < 3U) return false;
    const uint32_t columns = size.ws_col < COLUMNS_MAX ? size.ws_col : COLUMNS_MAX;
    const uint32_t rows = size.ws_row < ROWS_MAX ? size.ws_row : ROWS_MAX;
    if (columns == self->columns && rows == self->rows) return false;
    self->columns = columns;
    self->rows = rows;
    if (self->view == NULL) return true;
    const blk_view_settings settings = settings_of(self);
    check(blk_view_settings_set(self->view, &settings), "take the new size");
    return true;
}

// Whether a terminal would obey a letter, and not write it.
static bool is_order(const uint8_t *letter) {
    return letter[0] < 0x20U || letter[0] == 0x7FU || (letter[0] == 0xC2U && letter[1] < 0xA0U);
}

static bool is_selected(const blk_frame *frame, uint32_t row, uint32_t at) {
    for (uint32_t index = 0; index < frame->selections_count; index += 1) {
        const blk_frame_selection *part = &frame->selections[index];
        if (part->row == row && part->range.start <= at && at < part->range.end) return true;
    }
    return false;
}

// Each letter goes to its own column, so a text from right to left needs nothing more.
static void row_draw(app *self, const blk_frame *frame, uint32_t index) {
    static blk_row_letter letters[COLUMNS_MAX * 4U];
    static const uint8_t *cells[COLUMNS_MAX];
    static uint32_t cell_letters[COLUMNS_MAX];
    const blk_frame_row *row = &frame->rows[index];
    const uint32_t width = self->columns - MARGIN;
    uint32_t count = 0;
    check(blk_view_letters(self->view, row->row, 0, letters, COLUMNS_MAX * 4U, &count), "a row");
    if (count > COLUMNS_MAX * 4U) count = COLUMNS_MAX * 4U;
    memset(cells, 0, sizeof(cells));
    for (uint32_t at = 0; at < count; at += 1) {
        if (letters[at].left < frame->scroll_left) continue;
        if (letters[at].right - frame->scroll_left > width) continue;
        const uint8_t *text = &frame->text[row->text + letters[at].range.start];
        const uint64_t column = letters[at].left - frame->scroll_left;
        if (letters[at].range.start == letters[at].range.end || is_order(text)) continue;
        cells[column] = text;
        cell_letters[column] = at;
    }
    for (uint32_t column = 0; column < width;) {
        if (cells[column] == NULL) {
            (void)putchar(' ');
            column += 1;
            continue;
        }
        const blk_row_letter *letter = &letters[cell_letters[column]];
        const bool is_marked = self->is_terminal && is_selected(frame, index, letter->range.start);
        if (is_marked) (void)fputs("\x1b[7m", stdout);
        (void)fwrite(cells[column], 1, letter->range.end - letter->range.start, stdout);
        if (is_marked) (void)fputs("\x1b[m", stdout);
        column += letter->right > letter->left ? (uint32_t)(letter->right - letter->left) : 1U;
    }
}

static uint32_t cursor_column(
    const app *self, const blk_frame *frame, const blk_frame_cursor *cursor) {
    static blk_row_letter letters[COLUMNS_MAX * 4U];
    const uint32_t row = frame->rows[cursor->row].row;
    uint32_t count = 0;
    check(blk_view_letters(self->view, row, 0, letters, COLUMNS_MAX * 4U, &count), "a row");
    if (count > COLUMNS_MAX * 4U) count = COLUMNS_MAX * 4U;
    uint64_t left = 0;
    for (uint32_t at = 0; at < count; at += 1) {
        if (letters[at].range.start >= cursor->at) {
            left = letters[at].left;
            break;
        }
        left = letters[at].right;
    }
    return left > frame->scroll_left ? (uint32_t)(left - frame->scroll_left) : 0U;
}

static void state_draw(app *self) {
    const blk_large_info info = info_of(self);
    char line[COLUMNS_MAX + 1U];
    if (self->asking != 0) {
        (void)snprintf(line, sizeof(line), "%s: %.*s", self->asking == 'f' ? "Find" : "Go to",
            (int)self->answer_bytes, self->answer);
    } else if (self->message[0] != 0) {
        (void)snprintf(line, sizeof(line), "%s", self->message);
    } else {
        const uint64_t byte = cursor_byte(self);
        const uint64_t part = info.bytes == 0 ? 100U : info.counted_bytes * 100U / info.bytes;
        (void)snprintf(line, sizeof(line), "%s%llu of %llu bytes, %llu lines%s",
            info.edits == self->edits_saved ? "" : "* ", (unsigned long long)byte,
            (unsigned long long)info.bytes, (unsigned long long)info.lines,
            part == 100U ? "" : " and counting");
    }
    (void)printf("%.*s", (int)self->columns, line);
}

// Where the window has to be for what is on the screen.
static void window_slide(app *self) {
    blk_frame frame = {.size = sizeof(frame)};
    check(blk_view_frame(self->view, &frame), "make a frame");
    if (frame.rows_count == 0) return;
    const blk_text *text = blk_document_text(self->document);
    uint64_t start = 0;
    uint64_t end = 0;
    uint64_t other = 0;
    check(blk_text_line(text, frame.rows[0].line, &start, &other), "a line");
    check(blk_text_line(text, frame.rows[frame.rows_count - 1U].line, &other, &end), "a line");
    const bool is_start = start == 0;
    const blk_result result = blk_large_slide(self->large, &start, &end);
    if (result == BLK_NOTHING_TO_DO || !went_well(self, result) || !is_start) return;
    blk_place place;
    check(blk_text_place(blk_document_text(self->document), start, &place), "a place");
    check(blk_view_scroll_set(self->view, place.line, frame.scroll_left), "scroll");
}

static void draw(app *self) {
    window_slide(self);
    blk_frame frame = {.size = sizeof(frame)};
    check(blk_view_frame(self->view, &frame), "make a frame");
    blk_large_place_info first = {.size = sizeof(first)};
    if (frame.rows_count > 0) {
        uint64_t start = 0;
        uint64_t end = 0;
        const blk_text *text = blk_document_text(self->document);
        check(blk_text_line(text, frame.rows[0].line, &start, &end), "a line");
        (void)went_well(self, blk_large_place(self->large, start, &first));
    }
    const char *next = self->is_terminal ? "\x1b[K\r\n" : "\n";
    if (self->is_terminal) (void)fputs("\x1b[?25l\x1b[H", stdout);
    for (uint32_t index = 0; index + 1U < self->rows; index += 1) {
        if (index < frame.rows_count) {
            const uint64_t line = first.line + (frame.rows[index].line - frame.rows[0].line) + 1U;
            // Until everything before it is counted, nobody knows its number.
            if (first.is_line_known != 0) {
                (void)printf("%*llu ", (int)MARGIN - 1, (unsigned long long)line);
            } else {
                (void)printf("%*s ", (int)MARGIN - 1, "?");
            }
            row_draw(self, &frame, index);
        }
        (void)fputs(next, stdout);
    }
    state_draw(self);
    if (!self->is_terminal) {
        (void)putchar('\n');
        return;
    }
    (void)fputs("\x1b[K", stdout);
    if (frame.cursors_count > 0 && self->asking == 0) {
        const uint32_t column = cursor_column(self, &frame, &frame.cursors[0]);
        (void)printf("\x1b[%u;%uH\x1b[?25h", frame.cursors[0].row + 1U, MARGIN + column + 1U);
    }
    (void)fflush(stdout);
}

// Keys --------------------------------------------------------------------------------------------

static uint32_t letter_bytes(uint8_t first) {
    if (first < 0xC0U) return 1;
    if (first < 0xE0U) return 2;
    return first < 0xF0U ? 3 : 4;
}

static void key_quit(app *self) {
    self->is_over = self->is_leaving || info_of(self).edits == self->edits_saved;
    self->is_leaving = true;
    if (!self->is_over) say(self, "It is not saved. Ctrl+Q again leaves it as it was");
}

static void ask(app *self, char question) {
    self->asking = question;
    self->answer_bytes = 0;
}

static void key_control(app *self, uint8_t key) {
    const bool is_leaving = self->is_leaving;
    self->is_leaving = false;
    if (key == CONTROL('Q')) {
        self->is_leaving = is_leaving;
        key_quit(self);
    } else if (key == '\r' || key == '\n') {
        command_run(self, BLK_DO_TYPE, 0, "\n", 1);
    } else if (key == 0x7FU || key == CONTROL('H')) {
        command_run(self, BLK_DO_DELETE_LEFT, 0, NULL, 0);
    } else if (key == CONTROL('Z')) {
        undo_run(self, 0);
    } else if (key == CONTROL('Y')) {
        undo_run(self, 1);
    } else if (key == CONTROL('S')) {
        file_save(self);
    } else if (key == CONTROL('F')) {
        ask(self, 'f');
    } else if (key == CONTROL('G')) {
        ask(self, 'g');
    } else if (key == CONTROL('K')) {
        marked_delete(self);
    } else if (key == CONTROL('B')) {
        self->mark = cursor_byte(self);
        self->has_mark = true;
        say(self, "Ctrl+K deletes from here to the cursor");
    }
}

typedef struct sequence {
    const char *keys; // After the Escape.
    uint32_t kind;
    uint32_t flags;
} sequence;

// One key that starts with Escape, and how many bytes it has. Zero if it is not all there yet.
static uint32_t key_sequence(app *self, const uint8_t *keys, uint32_t count) {
    static const sequence known[] = {{"[A", BLK_DO_UP, 0}, {"[B", BLK_DO_DOWN, 0},
        {"[C", BLK_DO_RIGHT, 0}, {"[D", BLK_DO_LEFT, 0}, {"[H", BLK_DO_HOME, 0},
        {"[F", BLK_DO_END, 0}, {"[3~", BLK_DO_DELETE_RIGHT, 0}, {"[5~", BLK_DO_UP, BLK_HOW_PAGED},
        {"[6~", BLK_DO_DOWN, BLK_HOW_PAGED}};
    if (count < 2U || (keys[1] != '[' && keys[1] != 'O')) {
        self->asking = 0;
        return 1;
    }
    uint32_t size = 2;
    while (size < count && keys[size] < 0x40U) size += 1;
    if (size == count) return 0;
    size += 1;
    const char *rest = (const char *)&keys[1];
    if (size == 6U && memcmp(rest, "[1;5H", 5) == 0) go_to_byte(self, 0);
    if (size == 6U && memcmp(rest, "[1;5F", 5) == 0) go_to_byte(self, info_of(self).bytes);
    if (size == 3U && memcmp(rest, "OR", 2) == 0) find_next(self);
    for (uint32_t index = 0; index < sizeof(known) / sizeof(known[0]); index += 1) {
        const size_t bytes = strlen(known[index].keys);
        if (size != bytes + 1U || memcmp(rest, known[index].keys, bytes) != 0) continue;
        command_run(self, known[index].kind, known[index].flags, NULL, 0);
    }
    return size;
}

static void answer_key(app *self, const uint8_t *keys, uint32_t bytes) {
    if (keys[0] == '\r' || keys[0] == '\n') {
        answer_take(self);
    } else if (keys[0] == 0x7FU || keys[0] == CONTROL('H')) {
        while (self->answer_bytes > 0) {
            self->answer_bytes -= 1;
            if (((uint8_t)self->answer[self->answer_bytes] & 0xC0U) != 0x80U) break;
        }
    } else if (keys[0] >= 0x20U && self->answer_bytes + bytes < sizeof(self->answer)) {
        memcpy(&self->answer[self->answer_bytes], keys, bytes);
        self->answer_bytes += bytes;
    }
}

// Takes the next key, and answers how many bytes it has. Zero if there are more to come.
static uint32_t key_take(app *self, const uint8_t *keys, uint32_t count) {
    self->message[0] = 0;
    if (keys[0] == 0x1BU) return key_sequence(self, keys, count);
    const uint32_t bytes = letter_bytes(keys[0]);
    if (bytes > count) return 0;
    if (self->asking != 0) {
        answer_key(self, keys, bytes);
        return bytes;
    }
    if (keys[0] < 0x20U || keys[0] == 0x7FU) {
        key_control(self, keys[0]);
        return 1;
    }
    // What was pasted is one command, and not one for each letter.
    uint32_t end = bytes;
    while (end < count && keys[end] >= 0x20U && keys[end] != 0x7FU &&
           end + letter_bytes(keys[end]) <= count) {
        end += letter_bytes(keys[end]);
    }
    command_run(self, BLK_DO_TYPE, 0, (const char *)keys, end);
    return end;
}

static void keys_take(app *self) {
    static uint8_t keys[4096];
    static uint32_t count;
    const ssize_t now = read(STDIN_FILENO, &keys[count], sizeof(keys) - count);
    if (now < 0 && errno == EINTR) return;
    if (now <= 0) {
        self->is_over = true;
        return;
    }
    count += (uint32_t)now;
    uint32_t at = 0;
    while (at < count && !self->is_over) {
        const uint32_t bytes = key_take(self, &keys[at], count - at);
        if (bytes == 0) break;
        at += bytes;
    }
    // More than this without an end is no key.
    if (at == 0 && count > 64U) at = count;
    count -= at;
    memmove(keys, &keys[at], count);
}

// Waits for a key, and does meanwhile what nobody waits for. False if the screen has to be drawn
// before.
static bool keys_wait(app *self) {
    for (uint32_t steps = 0;; steps += 1) {
        struct pollfd input = {.fd = STDIN_FILENO, .events = POLLIN};
        if (poll(&input, 1, self->is_counting ? 0 : 500) > 0) return true;
        if (screen_size(self) || file_follow(self)) return false;
        if (!self->is_counting) continue;
        const blk_result result = blk_large_count_run(self->large, 16);
        self->is_counting = result == BLK_OK;
        if (result != BLK_OK && result != BLK_NOTHING_TO_DO) (void)went_well(self, result);
        if (!self->is_counting || steps == 100U) return false;
    }
}

// Starting ----------------------------------------------------------------------------------------

static struct termios terminal_before;

static void terminal_restore(void) {
    static const char leave[] = "\x1b[m\x1b[?7h\x1b[?25h\x1b[?1049l";
    (void)!write(STDOUT_FILENO, leave, sizeof(leave) - 1U);
    (void)tcsetattr(STDIN_FILENO, TCSAFLUSH, &terminal_before);
}

static void terminal_raw(void) {
    if (tcgetattr(STDIN_FILENO, &terminal_before) != 0) return;
    struct termios raw = terminal_before;
    raw.c_iflag &= ~(tcflag_t)(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
    raw.c_oflag &= ~(tcflag_t)OPOST;
    raw.c_cflag |= (tcflag_t)CS8;
    raw.c_lflag &= ~(tcflag_t)(ECHO | ICANON | IEXTEN | ISIG);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    (void)tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
    (void)atexit(terminal_restore);
    (void)fputs("\x1b[?1049h\x1b[?7l", stdout);
}

static bool file_open(app *self, const char *path) {
    // A link stays as it is: what is saved is the file that it points to.
    self->path = realpath(path, NULL);
    if (self->path == NULL) return false;
    const size_t bytes = strlen(self->path) + sizeof(".saving");
    self->beside = malloc(bytes);
    if (self->beside == NULL) return false;
    (void)snprintf(self->beside, bytes, "%s.saving", self->path);
    self->file = open(self->path, O_RDONLY | O_CLOEXEC);
    struct stat now;
    if (self->file < 0 || fstat(self->file, &now) != 0) return false;
    if (!S_ISREG(now.st_mode)) errno = EINVAL;
    file_stamp(self);
    return S_ISREG(now.st_mode);
}

static void app_open(app *self) {
    const blk_large_options large = {.size = sizeof(large),
        .allocator = allocator,
        .read = file_read,
        .read_context = self,
        .file_bytes = self->file_bytes};
    check(blk_large_create(&large, &self->large), "open the file");
    check(blk_large_find_create(self->large, &self->find), "get ready to find");
    self->document = blk_large_document(self->large);
    const blk_editor_options editor = {
        .size = sizeof(editor), .allocator = allocator, .document = self->document};
    check(blk_editor_create(&editor, &self->editor), "make an editor");
    (void)screen_size(self);
    const blk_view_settings settings = settings_of(self);
    const blk_view_options view = {.size = sizeof(view),
        .allocator = allocator,
        .editor = self->editor,
        .settings = &settings};
    check(blk_view_create(&view, &self->view), "make a view");
    self->is_counting = true;
    go_to_byte(self, 0);
    self->edits_saved = info_of(self).edits;
}

static void app_close(app *self) {
    blk_view_destroy(self->view);
    blk_editor_destroy(self->editor);
    check(blk_large_find_destroy(self->find), "close the box of find");
    check(blk_large_destroy(self->large), "close the file");
    (void)close(self->file);
    free(self->path);
    free(self->beside);
}

int main(int count, char **arguments) {
    static app self = {.columns = 80, .rows = 24};
    const bool is_shown = count == 4 && strcmp(arguments[1], "--show") == 0;
    if (is_shown) {
        char *end = NULL;
        self.columns = (uint32_t)strtoul(arguments[2], &end, 10);
        self.rows = *end == 'x' ? (uint32_t)strtoul(&end[1], NULL, 10) : 0U;
    }
    const bool is_right = is_shown ? self.columns > MARGIN + 2U && self.columns <= COLUMNS_MAX &&
                                         self.rows > 2U && self.rows <= ROWS_MAX
                                   : count == 2;
    if (!is_right) {
        (void)fprintf(stderr, "usage: %s [--show COLUMNSxROWS] FILE\n", arguments[0]);
        return EXIT_FAILURE;
    }
    if (!file_open(&self, arguments[count - 1])) {
        perror(arguments[count - 1]);
        return EXIT_FAILURE;
    }
    self.is_terminal = !is_shown && isatty(STDIN_FILENO) == 1 && isatty(STDOUT_FILENO) == 1;
    app_open(&self);
    if (self.is_terminal) terminal_raw();
    while (!self.is_over) {
        if (self.is_terminal) {
            draw(&self);
            if (!keys_wait(&self)) continue;
        }
        keys_take(&self);
        // As if each group of keys had its frame.
        if (!self.is_terminal) window_slide(&self);
    }
    if (is_shown) {
        while (went_well(&self, blk_large_count_run(self.large, 256))) continue;
        draw(&self);
    }
    app_close(&self);
    return EXIT_SUCCESS;
}

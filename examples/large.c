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
// and Ctrl+Y undo and redo, Ctrl+S saves and Ctrl+Q quits. What is pasted is one step of undo, and
// if there is no room for all of it the last line says how much is missing.
//
// What has to read all of the file, as finding or going to a line, says how far it is, and any key
// stops it. The lines are counted while nobody writes a key, and what another program adds at the
// end comes in by itself. With `--show` the keys come from a file, and the last screen is printed.
#define BLK_UNSTABLE
#include <blinky.h>
#include <blinky_large.h>

#include "terminal_file.h"
#include "terminal_mode.h"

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
#include <time.h>
#include <unistd.h>

#define CANNOT_READ (-200) // Ours: the ones of `blinky_large.h` are from -100 to -103.
#define MARGIN 13U         // Columns of the number of the line.
#define COLUMNS_MAX 1024U
#define ROWS_MAX 500U
#define COPY_BYTES 1048576U
#define ENDS_BYTES 4096U   // Of the start and of the end of the file.
#define KEYS_BYTES 4096U   // What is read at once.
#define LETTERS_MAX 10000U // Of a row: the most that a view gives, unless its options say another.
#define STEP_PAGES 16U     // Of 64 KiB: what is done between two looks at the keys.
#define STEPS_DRAWN 100U   // And between two frames.
#define BESIDE ".saving-XXXXXX" // After the name of the file, for `mkstemp`.
#define CONTROL(letter) ((uint32_t)(letter) & 0x1FU)

// What goes on while no key waits.
enum work { WORK_NONE, WORK_LINE, WORK_FIND };

// What another program did with the file.
enum file_change { FILE_SAME, FILE_LONGER, FILE_CHANGED };

typedef struct app {
    char *path;
    char *beside; // Where it is saved before it takes the name of the other one.
    size_t beside_bytes;
    int file;
    struct stat seen;              // How the file was when it was opened, saved or followed.
    uint8_t ends[2U * ENDS_BYTES]; // Its first bytes then, and its last ones.
    bool is_stale;                 // A page has other bytes than the ones that it had.
    bool is_foreign;    // Another program changed it, and there are edits that are not saved.
    bool is_over_it;    // Ctrl+S was just pressed with that: once more saves over it.
    bool is_loss_taken; // And with something beside its text that the new file cannot have.
    blk_large *large;
    blk_large_find *find;
    blk_document *document;
    blk_editor *editor;
    blk_view *view;
    uint32_t columns;
    uint32_t rows;
    bool is_terminal;
    bool is_counting;
    bool is_leaving; // Ctrl+Q was just pressed with something that is not saved.
    bool is_over;
    bool has_mark;
    uint64_t mark;        // A byte of the file.
    uint64_t edits_saved; // `edits` of the large file when it was saved.
    enum work work;
    uint64_t line;       // The one of WORK_LINE.
    uint64_t find_from;  // Where WORK_FIND goes on.
    bool is_second_turn; // It went back to the start of the file.
    char asking;         // The letter of the question that is open, or zero.
    char answer[256];
    uint32_t answer_bytes;
    char pattern[256];
    uint32_t pattern_bytes;
    bool is_pasting;      // Between the two marks that a terminal puts around a paste.
    bool has_pasted;      // Some of it is there, and the rest is the same step of undo.
    bool is_after_return; // Its last part ended with `\r`. A `\n` after it is the same line break.
    uint64_t paste_lost;  // Its bytes that are not there, from the first one that was refused.
    char paste_refusal[100];
    char message[200];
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
        self->is_stale = true; // `file_follow` does what has to be done.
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

// Edits -------------------------------------------------------------------------------------------

// False if it was refused, and then the message says why.
static bool command_do(app *self, const blk_editor_command *command, uint32_t edited_flags) {
    blk_result result = blk_editor_do(self->editor, command, NULL);
    if (!went_well(self, result)) return result == BLK_NOTHING_TO_DO;
    result = blk_large_edited(self->large, edited_flags);
    if (went_well(self, result)) self->has_mark = false;
    const uint64_t place = cursor_place(self);
    check(blk_view_reveal(self->view, place, place, BLK_REVEAL_NEAREST, 0), "move the screen");
    return result == BLK_OK || result == BLK_NOTHING_TO_DO;
}

static void command_run(
    app *self, uint32_t kind, uint32_t flags, const char *text, uint64_t bytes) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = kind,
        .flags = flags,
        .text = (const uint8_t *)text,
        .text_bytes = bytes};
    (void)command_do(self, &command, 0);
}

static void undo_run(app *self, uint32_t is_redo) {
    blk_large_undone undone = {.size = sizeof(undone), .is_more = 1};
    while (undone.is_more != 0) {
        if (!went_well(self, blk_large_undo(self->large, is_redo, &undone))) return;
    }
    self->has_mark = false;
    // Not a selection: what is typed next would take its place.
    cursor_set(self, undone.end, undone.end, BLK_REVEAL_CENTER_OUTSIDE);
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

// What takes long ---------------------------------------------------------------------------------

// Some pages more until the line is known. Whether there is more to do.
static bool line_step(app *self) {
    uint64_t place = 0;
    const blk_result result = blk_large_show_line(self->large, self->line, &place);
    if (result == BLK_LARGE_NOT_COUNTED) {
        return went_well(self, blk_large_count_run(self->large, STEP_PAGES));
    }
    self->work = WORK_NONE;
    if (result == BLK_INVALID) {
        say(self, "The file does not have so many lines");
    } else if (went_well(self, result)) {
        cursor_set(self, place, place, BLK_REVEAL_CENTER_OUTSIDE);
    }
    return false;
}

static void found_show(app *self, const blk_large_found *found) {
    uint64_t place = 0;
    if (!went_well(self, blk_large_show(self->large, found->start, &place))) return;
    cursor_set(self, place, place + found->text_bytes, BLK_REVEAL_CENTER_OUTSIDE);
}

// Some pages more: up to the end, and then once more from the start. Whether there is more to do.
static bool find_step(app *self) {
    const blk_large_find_options options = {.size = sizeof(options),
        .pattern = (const uint8_t *)self->pattern,
        .pattern_bytes = self->pattern_bytes,
        .from = self->find_from,
        .pages = STEP_PAGES};
    blk_large_found found = {.size = sizeof(found)};
    const blk_result result = blk_large_find_next(self->find, &options, &found);
    self->find_from = found.next;
    if (result == BLK_OK && found.text_bytes == 0) return true;
    if (result == BLK_NOTHING_TO_DO && !self->is_second_turn) {
        self->is_second_turn = true;
        self->find_from = 0;
        return true;
    }
    self->work = WORK_NONE;
    if (result == BLK_NOTHING_TO_DO) {
        say(self, "It is not in the file");
    } else if (went_well(self, result)) {
        found_show(self, &found);
    }
    return false;
}

// What may have to read all of the file goes by steps while no key waits, and any key ends it.
static bool work_step(app *self) {
    if (self->work == WORK_LINE) return line_step(self);
    if (self->work == WORK_FIND) return find_step(self);
    return false;
}

static void work_start(app *self, enum work work) {
    self->work = work;
    // With the keys in a file nobody waits, and the next key is for after it.
    while (!self->is_terminal && work_step(self)) continue;
}

static void find_next(app *self) {
    if (self->pattern_bytes == 0) return;
    self->find_from = cursor_byte(self);
    self->is_second_turn = false;
    work_start(self, WORK_FIND);
}

static void go_to_line(app *self, uint64_t line) {
    self->line = line;
    work_start(self, WORK_LINE);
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

// The start and the end of what the file was, as they are now.
static bool ends_read(app *self, uint8_t *ends) {
    const uint64_t bytes = (uint64_t)self->seen.st_size;
    const uint64_t count = bytes < ENDS_BYTES ? bytes : ENDS_BYTES;
    uint64_t first = 0;
    uint64_t last = 0;
    memset(ends, 0, sizeof(self->ends));
    return file_read(self, 0, ends, count, &first) == BLK_OK && first == count &&
           file_read(self, bytes - count, &ends[ENDS_BYTES], count, &last) == BLK_OK &&
           last == count;
}

static void file_stamp(app *self) {
    if (fstat(self->file, &self->seen) != 0 || !ends_read(self, self->ends)) {
        say(self, "The file cannot be read");
    }
}

// Whether a file that is longer now is the one that it was with more at its end, as a log. One that
// was written again in the same place is longer too. If only its middle is another one, the page
// that is read there says it.
static bool file_has_grown(app *self) {
    static uint8_t now[sizeof(self->ends)];
    return ends_read(self, now) && memcmp(now, self->ends, sizeof(now)) == 0;
}

// Whether the name is of another file now, or somebody wrote in the one that it was. One that is
// gone is of nobody: what was opened can still be read, and saving makes it again.
static bool file_is_other(const app *self) {
    struct stat now;
    if (stat(self->path, &now) != 0) return false;
    const struct timespec before = written_at(&self->seen);
    const struct timespec after = written_at(&now);
    return now.st_dev != self->seen.st_dev || now.st_ino != self->seen.st_ino ||
           now.st_size != self->seen.st_size || after.tv_sec != before.tv_sec ||
           after.tv_nsec != before.tv_nsec;
}

// As most editors do, and logs that start again: the name goes to a new file, and the one that is
// open does not change any more. False if it is the same one.
static bool file_open_again(app *self) {
    struct stat now;
    const int file = open(self->path, O_RDONLY | O_CLOEXEC);
    const bool is_other = file >= 0 && fstat(file, &now) == 0 && S_ISREG(now.st_mode) &&
                          (now.st_dev != self->seen.st_dev || now.st_ino != self->seen.st_ino);
    if (!is_other) {
        if (file >= 0) (void)close(file);
        return false;
    }
    (void)close(self->file);
    self->file = file;
    return true;
}

// Looks if another program changed the file. What was edited stays.
static enum file_change file_follow(app *self) {
    // A page that is another one says it also if the file has the size and the time that it had.
    if (!self->is_stale && !file_is_other(self)) return FILE_SAME;
    const bool was_saved = info_of(self).edits == self->edits_saved;
    const uint64_t byte = cursor_byte(self);
    const off_t bytes_before = self->seen.st_size;
    self->message[0] = 0;
    bool is_longer = !file_open_again(self) && !self->is_stale && file_has_grown(self);
    file_stamp(self);
    const uint64_t bytes = (uint64_t)self->seen.st_size;
    is_longer = is_longer && self->seen.st_size > bytes_before;
    blk_result result = blk_large_file_set(
        self->large, bytes, is_longer ? 0U : BLK_LARGE_IS_REPLACED);
    if (result == BLK_LARGE_CHANGED && is_longer) { // The page of its end is another one.
        is_longer = false;
        result = blk_large_file_set(self->large, bytes, BLK_LARGE_IS_REPLACED);
    }
    self->is_stale = false;
    self->is_counting = true;
    if (!went_well(self, result)) return FILE_CHANGED;
    if (was_saved) self->edits_saved = info_of(self).edits;
    if (is_longer) return FILE_LONGER;
    self->work = WORK_NONE;
    self->is_foreign = !was_saved;
    self->is_over_it = false;
    const uint64_t end = info_of(self).bytes;
    go_to_byte(self, byte < end ? byte : end);
    say(self, "Another program changed the file");
    return FILE_CHANGED;
}

// Says why nothing was saved, with what the system says.
static void refusal_say(app *self, const char *what) {
    (void)snprintf(self->message, sizeof(self->message), "%s: %s", what,
        strerror(errno)); // NOLINT(concurrency-mt-unsafe): there is one thread.
}

// What a new file would take away without a word: what somebody else wrote, or a file that nobody
// may write.
static bool file_may_be_saved(app *self) {
    if (file_follow(self) == FILE_CHANGED && !self->is_foreign) return false;
    if (self->is_foreign && !self->is_over_it) {
        self->is_over_it = true;
        say(self, "Another program changed the file: Ctrl+S again to save over it");
        return false;
    }
    if (access(self->path, W_OK) != 0 && errno != ENOENT) {
        refusal_say(self, "The file cannot be written");
        return false;
    }
    return true;
}

// Gives the new file what the old one has now beside its text. What cannot be the same, or NULL.
static const char *file_dress(const app *self, int file) {
    struct stat old;
    if (fstat(self->file, &old) != 0) return "nobody knows whose it is";
    const bool is_owned = fchown(file, old.st_uid, old.st_gid) == 0;
    // Without its owner, what only the owner could do is for nobody.
    const mode_t mode = old.st_mode & (is_owned ? 07777U : 0777U);
    const bool is_moded = fchmod(file, mode) == 0;
    const bool has_all = file_attributes_copy(self->file, file);
    if (!is_owned) return "its owner or its group would be another one";
    if (!is_moded || !has_all) return "its permissions or its access list would be others";
    return old.st_nlink > 1 ? "its other names would keep the old text" : NULL;
}

// The new file does not take the name.
static void file_forget(const app *self, int file) {
    (void)close(file);
    (void)unlink(self->beside);
    terminal_mode_unfinished(NULL);
}

// Always to another file, as the old one is still where the pages are read from. Its name is one
// that nobody has, and it goes away if the example ends before it is whole.
static void file_save(app *self) {
    if (!file_may_be_saved(self)) return;
    (void)snprintf(self->beside, self->beside_bytes, "%s" BESIDE, self->path);
    terminal_mode_unfinished(self->beside);
    const int file = mkstemp(self->beside);
    if (file < 0) {
        terminal_mode_unfinished(NULL);
        refusal_say(self, "It cannot make a new file there");
        return;
    }
    (void)fcntl(file, F_SETFD, FD_CLOEXEC);
    const blk_large_info info = info_of(self);
    self->message[0] = 0;
    const char *loss = file_dress(self, file);
    if (loss != NULL && !self->is_loss_taken) {
        file_forget(self, file);
        self->is_loss_taken = true;
        (void)snprintf(self->message, sizeof(self->message),
            "Not saved: %s. Ctrl+S again to save it so", loss);
        return;
    }
    bool is_written = file_room_take(file, info.bytes) && copy_write(self, file, &info);
    if (!is_written && self->message[0] == 0) {
        refusal_say(self, "Not saved, and the file is as it was");
    }
    // The copy may take minutes.
    const bool is_other = is_written && file_is_other(self);
    if (is_written && !is_other && rename(self->beside, self->path) != 0) {
        refusal_say(self, "Not saved, and the file is as it was");
        is_written = false;
    }
    if (!is_written || is_other) {
        file_forget(self, file);
        if (is_other && file_follow(self) != FILE_SAME) {
            self->is_over_it = true;
            say(self, "Another program changed the file meanwhile: Ctrl+S again to save");
        }
        return;
    }
    terminal_mode_unfinished(NULL);
    (void)close(self->file);
    self->file = file;
    check(blk_large_saved(self->large, info.edits), "go on with the new file");
    self->edits_saved = info_of(self).edits;
    self->is_foreign = false;
    self->is_loss_taken = false;
    file_stamp(self);
    say(self, "Saved");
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
    settings.row_bytes_max = LETTERS_MAX;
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
    static blk_row_letter letters[LETTERS_MAX];
    static const uint8_t *cells[COLUMNS_MAX];
    static uint32_t cell_letters[COLUMNS_MAX];
    const blk_frame_row *row = &frame->rows[index];
    const uint32_t width = self->columns - MARGIN;
    uint32_t count = 0;
    check(blk_view_letters(self->view, row->row, 0, letters, LETTERS_MAX, &count), "a row");
    if (count > LETTERS_MAX) count = LETTERS_MAX;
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
    static blk_row_letter letters[LETTERS_MAX];
    const uint32_t row = frame->rows[cursor->row].row;
    uint32_t count = 0;
    check(blk_view_letters(self->view, row, 0, letters, LETTERS_MAX, &count), "a row");
    if (count > LETTERS_MAX) count = LETTERS_MAX;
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
    } else if (self->work != WORK_NONE) {
        const uint64_t done = self->work == WORK_FIND ? self->find_from : info.counted_bytes;
        (void)snprintf(line, sizeof(line), "%s: %llu%%. Any key stops it",
            self->work == WORK_LINE ? "Counting lines"
            : self->is_second_turn  ? "Finding from the start"
                                    : "Finding",
            (unsigned long long)(info.bytes == 0 ? 100U : done / (info.bytes / 100U + 1U)));
    } else {
        const uint64_t byte = cursor_byte(self);
        const uint64_t part = info.bytes == 0 ? 100U : info.counted_bytes * 100U / info.bytes;
        (void)snprintf(line, sizeof(line), "%s%llu of %llu bytes, %llu lines%s%s",
            info.edits == self->edits_saved ? "" : "* ", (unsigned long long)byte,
            (unsigned long long)info.bytes, (unsigned long long)info.lines,
            part == 100U ? "" : " and counting",
            info.newline_mixed == 0 ? "" : ". They end in two ways here: an edit leaves one");
    }
    // One that is in the text to find would leave there what was drawn before.
    for (char *tab = strchr(line, '\t'); tab != NULL; tab = strchr(tab, '\t')) *tab = ' ';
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

// A tab is a letter of the text, and not a command.
static bool is_control(uint8_t key) {
    return (key < 0x20U && key != '\t') || key == 0x7FU;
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
    if (key == CONTROL('Q')) {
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

static void answer_key(app *self, const uint8_t *keys, uint32_t bytes) {
    if (keys[0] == '\r' || keys[0] == '\n') {
        answer_take(self);
    } else if (keys[0] == 0x7FU || keys[0] == CONTROL('H')) {
        while (self->answer_bytes > 0) {
            self->answer_bytes -= 1;
            if (((uint8_t)self->answer[self->answer_bytes] & 0xC0U) != 0x80U) break;
        }
    } else if (!is_control(keys[0]) && self->answer_bytes + bytes < sizeof(self->answer)) {
        memcpy(&self->answer[self->answer_bytes], keys, bytes);
        self->answer_bytes += bytes;
    }
}

// Pasting -----------------------------------------------------------------------------------------

static void paste_start(app *self) {
    self->is_pasting = true;
    self->has_pasted = false;
    self->is_after_return = false;
    self->paste_lost = 0;
}

// The first line of it goes to the question that is open.
static void paste_answer(app *self, const uint8_t *text, uint32_t bytes) {
    for (uint32_t at = 0; at < bytes && !self->has_pasted;) {
        const uint32_t letter = letter_bytes(text[at]);
        self->has_pasted = text[at] == '\n' || letter > bytes - at;
        if (!self->has_pasted) answer_key(self, &text[at], letter);
        at += letter;
    }
}

// Some whole letters of it. After a part that is refused no other one is taken: a shorter one might
// fit, and there would be a hole before it that nobody sees.
static void paste_part(app *self, const uint8_t *keys, uint32_t count) {
    static uint8_t text[KEYS_BYTES];
    uint32_t bytes = 0;
    for (uint32_t at = 0; at < count; at += 1) {
        const bool is_same_break = keys[at] == '\n' && self->is_after_return;
        self->is_after_return = keys[at] == '\r';
        if (is_same_break) continue;
        text[bytes] = keys[at] == '\r' ? '\n' : keys[at];
        bytes += 1;
    }
    if (bytes == 0) return;
    if (self->asking != 0) {
        paste_answer(self, text, bytes);
        return;
    }
    const blk_editor_command command = {
        .size = sizeof(command), .kind = BLK_DO_PASTE, .text = text, .text_bytes = bytes};
    if (self->paste_lost == 0) {
        if (command_do(self, &command, self->has_pasted ? BLK_LARGE_CONTINUES : 0U)) {
            self->has_pasted = true;
            return;
        }
        (void)snprintf(self->paste_refusal, sizeof(self->paste_refusal), "%s", self->message);
    }
    self->paste_lost += bytes;
}

// How many bytes the letter at the start has. Zero if the rest of it may still come.
static uint32_t paste_letter(const uint8_t *keys, uint32_t count) {
    const uint32_t bytes = letter_bytes(keys[0]);
    uint32_t at = 1;
    while (at < bytes && at < count && (keys[at] & 0xC0U) == 0x80U) at += 1;
    return at < bytes && at == count ? 0U : at;
}

// What there is of it, up to its end. Nothing in it is a key. Zero if there is more to come.
static uint32_t paste_take(app *self, const uint8_t *keys, uint32_t count) {
    static const uint8_t end[] = {0x1BU, '[', '2', '0', '1', '~'};
    uint32_t at = 0;
    bool is_end = false;
    while (at < count) {
        const uint32_t left = count - at;
        is_end = memcmp(&keys[at], end, left < sizeof(end) ? left : sizeof(end)) == 0;
        const uint32_t bytes = is_end ? 0U : paste_letter(&keys[at], left);
        if (bytes == 0) break;
        at += bytes;
    }
    paste_part(self, keys, at);
    if (!is_end || count - at < sizeof(end)) return at;
    self->is_pasting = false;
    if (self->paste_lost > 0) {
        (void)snprintf(self->message, sizeof(self->message),
            "The last %llu bytes of the paste are not there. %s",
            (unsigned long long)self->paste_lost, self->paste_refusal);
    }
    return at + (uint32_t)sizeof(end);
}

// Taking the keys ---------------------------------------------------------------------------------

typedef struct sequence {
    const char *keys; // After the Escape.
    uint32_t kind;
    uint32_t flags;
} sequence;

// Whether more bytes come soon. The ones of a key may not come together over a slow network.
static bool more_comes(void) {
    struct pollfd input = {.fd = STDIN_FILENO, .events = POLLIN};
    int ready = 0;
    do {
        ready = poll(&input, 1, 30);
    } while (ready < 0 && errno == EINTR);
    return ready > 0;
}

// One key that starts with Escape, and how many bytes it has. Zero if it is not all there yet.
static uint32_t key_sequence(app *self, const uint8_t *keys, uint32_t count) {
    static const sequence known[] = {{"[A", BLK_DO_UP, 0}, {"[B", BLK_DO_DOWN, 0},
        {"[C", BLK_DO_RIGHT, 0}, {"[D", BLK_DO_LEFT, 0}, {"[H", BLK_DO_HOME, 0},
        {"[F", BLK_DO_END, 0}, {"[3~", BLK_DO_DELETE_RIGHT, 0}, {"[5~", BLK_DO_UP, BLK_HOW_PAGED},
        {"[6~", BLK_DO_DOWN, BLK_HOW_PAGED}};
    if (count == 1U && more_comes()) return 0;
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
    if (size == 6U && memcmp(rest, "[200~", 5) == 0) paste_start(self);
    for (uint32_t index = 0; index < sizeof(known) / sizeof(known[0]); index += 1) {
        const size_t bytes = strlen(known[index].keys);
        if (size != bytes + 1U || memcmp(rest, known[index].keys, bytes) != 0) continue;
        command_run(self, known[index].kind, known[index].flags, NULL, 0);
    }
    return size;
}

// Takes the next key, and answers how many bytes it has. Zero if there are more to come.
static uint32_t key_take(app *self, const uint8_t *keys, uint32_t count) {
    self->message[0] = 0;
    self->work = WORK_NONE;
    // Only the same key just after a question is an answer to it.
    if (keys[0] != CONTROL('Q') || self->is_pasting) self->is_leaving = false;
    if (keys[0] != CONTROL('S') || self->is_pasting) {
        self->is_over_it = false;
        self->is_loss_taken = false;
    }
    if (self->is_pasting) return paste_take(self, keys, count);
    if (keys[0] == 0x1BU) return key_sequence(self, keys, count);
    const uint32_t bytes = letter_bytes(keys[0]);
    if (bytes > count) return 0;
    if (self->asking != 0) {
        answer_key(self, keys, bytes);
        return bytes;
    }
    if (is_control(keys[0])) {
        key_control(self, keys[0]);
        return 1;
    }
    // What was pasted is one command, and not one for each letter.
    uint32_t end = bytes;
    while (end < count && !is_control(keys[end]) && end + letter_bytes(keys[end]) <= count) {
        end += letter_bytes(keys[end]);
    }
    command_run(self, BLK_DO_TYPE, 0, (const char *)keys, end);
    return end;
}

static void keys_take(app *self) {
    static uint8_t keys[KEYS_BYTES];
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
        struct pollfd files[] = {
            {.fd = STDIN_FILENO, .events = POLLIN}, {.fd = terminal_mode_file(), .events = POLLIN}};
        const bool is_busy = self->is_counting || self->is_stale || self->work != WORK_NONE;
        const int ready = poll(files, 2, is_busy ? 0 : 500);
        if (ready > 0 && files[0].revents != 0) return true;
        const bool is_new = terminal_mode_is_new();
        if (screen_size(self) || is_new || file_follow(self) != FILE_SAME) return false;
        if (steps == STEPS_DRAWN) return false;
        if (self->work != WORK_NONE) {
            if (!work_step(self)) return false;
            continue;
        }
        if (!self->is_counting) continue;
        const blk_result result = blk_large_count_run(self->large, STEP_PAGES);
        self->is_counting = result == BLK_OK;
        if (result != BLK_OK && result != BLK_NOTHING_TO_DO) (void)went_well(self, result);
        if (!self->is_counting) return false;
    }
}

// Starting ----------------------------------------------------------------------------------------

static bool file_open(app *self, const char *path) {
    // A link stays as it is: what is saved is the file that it points to.
    self->path = realpath(path, NULL);
    if (self->path == NULL) return false;
    self->beside_bytes = strlen(self->path) + sizeof(BESIDE);
    self->beside = malloc(self->beside_bytes);
    if (self->beside == NULL) return false;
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
        .file_bytes = (uint64_t)self->seen.st_size};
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
    static const char enter[] = "\x1b[?1049h\x1b[?7l\x1b[?2004h";
    static const char leave[] = "\x1b[m\x1b[?2004l\x1b[?7h\x1b[?25h\x1b[?1049l";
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
    if (self.is_terminal) terminal_mode_enter(enter, leave);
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

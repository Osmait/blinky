# Files larger than memory

`blinky_large` is a library of its own, with its header `blinky_large.h`. It opens files that are larger than
the memory, and an app that does not link it pays nothing.

```cmake
target_link_libraries(app PRIVATE blinky::blinky blinky::blinky_large)
```

With the usual limits, a file of 10 GB asks the allocator for 81 MiB: 43 for the file, 20 for the editor and 18 for the view.
With 1 TiB they are 182. An app with a fixed pool of memory needs all of it at the start, and 8 MiB more to find, or 51 with
1 TiB. Much less is touched: some 32 MiB after the first frame in a Linux with pages of 2 MiB, and 4 with pages of 4 KiB.
Smaller limits in `blk_large_options`, `blk_editor_options` and `blk_view_options` ask for less.

**It keeps an ordinary document with a part of the file**, the window, of 1 MiB around the screen. The app makes its editor,
its view and its colours for that document as for any other. The window moves with the screen, and nothing in them knows that
there is more.

An app decides by size. Below some tens of megabytes the ordinary document is better, because it knows the whole text. Above,
or when the memory is not enough, this one is.

## The app reads the file

It gives a function that copies some bytes of the file. The module calls it only from the functions whose comment says
**Reads**. The one of this page makes its bytes, so that the page needs no file of 5 GB. A real one calls `pread`.

```c
#define BLK_UNSTABLE
#include "app.h"

#include <blinky_large.h>

#define LINE_BYTES 50U
#define FILE_BYTES 5000000000U

// The line 12 is `line 0000000012......`, with 50 bytes.
static uint8_t made_byte(uint64_t byte) {
    static const char shape[] = "line ........................................... ";
    uint64_t line = byte / LINE_BYTES;
    const uint32_t at = (uint32_t)(byte % LINE_BYTES);
    if (at == LINE_BYTES - 1U) return '\n';
    if (at < 5U || at > 14U) return (uint8_t)shape[at];
    for (uint32_t digit = 14; digit > at; digit -= 1) line /= 10U;
    return (uint8_t)('0' + (line % 10U));
}

static blk_result app_read(
    void *context, uint64_t byte, uint8_t *buffer, uint64_t bytes, uint64_t *read_bytes) {
    (void)context;
    const uint64_t left = byte < FILE_BYTES ? FILE_BYTES - byte : 0;
    *read_bytes = bytes < left ? bytes : left;
    for (uint64_t at = 0; at < *read_bytes; at += 1) buffer[at] = made_byte(byte + at);
    return BLK_OK;
}
```

- **It may say "not yet"**, with `BLK_LARGE_WAITS`, as in a browser or with a file in another computer. The function that
  needed the bytes answers the same, and the app calls it again when they are there. A key and a frame never wait: only
  what moves the window, saving and finding read.
- If it has fewer bytes than what was asked, the answer is `BLK_LARGE_CHANGED`: the file is shorter now.
- **Do not map the file.** If another program cuts it, as the rotation of a log does, a mapped file ends the app.

## The screen

A byte is a place of the file, with 64 bits. A place of the document is one of the window. `blk_large_show` goes from the
first to the second, and `blk_large_place` back.

Before each frame the app says which part of the document is on the screen, and the window slides if there is little text
around it. What is seen does not move, but its places do.

```c
typedef struct app {
    blk_large *large;
    blk_document *document;
    blk_editor *editor;
} app;

static void app_open(app *self) {
    const blk_large_options options = {.size = sizeof(options),
        .allocator = app_allocator,
        .read = app_read,
        .file_bytes = FILE_BYTES};
    check(blk_large_create(&options, &self->large), "open the file");
    self->document = blk_large_document(self->large);
    const blk_editor_options editor = {
        .size = sizeof(editor), .allocator = app_allocator, .document = self->document};
    check(blk_editor_create(&editor, &self->editor), "make an editor");
}

static void app_go(app *self, uint64_t byte) {
    uint64_t place = 0;
    check(blk_large_show(self->large, byte, &place), "go to a byte");
    const blk_selection cursor = {.anchor = place, .cursor = place};
    check(blk_editor_select(self->editor, &cursor, 1, NULL), "move the cursor");
}

// `start` and `end` are the ones of the text on the screen, from the last frame.
static void app_before_frame(app *self, uint64_t start, uint64_t end) {
    const blk_result result = blk_large_slide(self->large, &start, &end);
    if (result != BLK_NOTHING_TO_DO) check(result, "slide the window");
}
```

## Edits and undo

The app edits with its editor, and calls `blk_large_edited` after each command. That writes down what changed. **Undo is the
one of `blk_large`**: the ones of the editor and of the document do nothing here, because their places are of a window that
may have moved. After a long paste, some text that is far from it may leave the window, so an app reads the places again from
its editor and does not keep the ones of before.

If the document refuses an edit with `BLK_SNAPSHOT_HOLDS_MEMORY`, it is because of a snapshot of the app. The app lets it go,
calls `blk_large_edited` and edits again.

Two answers say that the edit cannot be, and the document is again as it was: `BLK_LIMIT_REACHED`, if there is no room for
more edited text until the file is saved, and `BLK_LARGE_NOT_UTF8`. A page with something that is not UTF-8 is seen with
U+FFFD, and saving would write that in the place of the bytes that were there. An app that gives a long paste in parts, with
`BLK_LARGE_CONTINUES` after the first one, stops at the one that is refused and says it: a shorter one after it might fit.

A part of the file whose lines end in more than one way is saved with one of them after an edit in it, so some lines change that
nobody touched. `newline_mixed` of `blk_large_info_get` says that the document has such a part, for an app that tells the person.

```c
static void app_type(app *self, const char *text) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text)};
    check(blk_editor_do(self->editor, &command, NULL), "type");
    check(blk_large_edited(self->large, 0), "write it down");
}

static void app_undo(app *self) {
    blk_large_undone undone = {.size = sizeof(undone), .is_more = 1};
    // A long step comes in parts, and an app may draw between two of them.
    while (undone.is_more != 0) check(blk_large_undo(self->large, 0, &undone), "undo");
    // Not a selection of what came back: the next letter would take its place.
    const blk_selection cursor = {.anchor = undone.end, .cursor = undone.end};
    check(blk_editor_select(self->editor, &cursor, 1, NULL), "go to what came back");
}

static void app_print(app *self, uint64_t byte) {
    uint8_t line[LINE_BYTES];
    uint64_t copied = 0;
    check(blk_large_copy(self->large, byte, line, sizeof(line), &copied), "copy");
    (void)printf("%.*s\n", 22, (const char *)line);
}
```

A selection that is longer than the window is two bytes that the app keeps. `blk_large_copy` copies it, and
`blk_large_erase` deletes it, also when it has gigabytes: whole pages go away without being read.

## Saving

It always goes to **another** file, because the old one is still read:

1. Keep `edits` of `blk_large_info_get`, and write the mark if `has_mark` says that there is one.
2. Call `blk_large_copy` from byte zero until it copies nothing, and write what it gives.
3. **Look at `edits` again.** Copying 10 GB takes minutes, and an app that draws meanwhile may let a person type. With another
   number, the new file has parts of two moments: go back to the first step, and let nobody edit this time, or it might never end.
4. Give the new file the name of the old one, and make the function that reads use it.
5. Call `blk_large_saved` with the `edits` of the first step. All the room of the edits is free again, and undo goes on.

From the third step to the last one nobody edits, and the app does not draw.

```c
// A file of the disk. The ones of this page are in memory, and a real app has both of them open.
typedef struct stored {
    uint8_t *bytes;
    uint64_t count;
} stored;

typedef struct journal {
    app app;
    stored file;       // The one that has the name, which the function reads.
    stored beside;     // The one that is written.
    const char *typed; // What a person types while it is copied.
    bool keys_wait;    // Nobody edits until it is saved.
} journal;

static blk_result journal_read(
    void *context, uint64_t byte, uint8_t *buffer, uint64_t bytes, uint64_t *read_bytes) {
    const journal *self = context;
    const uint64_t left = byte < self->file.count ? self->file.count - byte : 0;
    *read_bytes = bytes < left ? bytes : left;
    if (*read_bytes > 0) memcpy(buffer, &self->file.bytes[byte], (size_t)*read_bytes);
    return BLK_OK;
}

static uint64_t journal_edits(const journal *self) {
    blk_large_info info = {.size = sizeof(info)};
    check(blk_large_info_get(self->app.large, &info), "look");
    return info.edits;
}

// Between two parts the app draws, and does what the keys say.
static void journal_frame(journal *self) {
    if (self->typed == NULL || self->keys_wait) return;
    app_go(&self->app, 100);
    app_type(&self->app, self->typed);
    self->typed = NULL;
}

static void journal_copy(journal *self) {
    uint64_t copied = 1;
    self->beside.count = 0;
    while (copied > 0) {
        uint8_t *part = &self->beside.bytes[self->beside.count];
        check(blk_large_copy(self->app.large, self->beside.count, part, 1048576, &copied), "copy");
        self->beside.count += copied;
        if (self->beside.count > 3000000) journal_frame(self);
    }
}

static void journal_save(journal *self) {
    uint64_t edits = journal_edits(self);
    journal_copy(self);
    if (journal_edits(self) != edits) {
        (void)printf("somebody typed: all again\n");
        self->keys_wait = true;
        edits = journal_edits(self);
        journal_copy(self);
    }
    const stored old = self->file;
    self->file = self->beside; // It has the name now, and the function reads it.
    self->beside = old;
    check(blk_large_saved(self->app.large, edits), "go on with the new file");
    self->keys_wait = false;
    (void)printf("%llu bytes saved\n", (unsigned long long)self->file.count);
}
```

**With `BLK_LARGE_CHANGED`, `blk_large_saved` did nothing**: Blinky still looks for the pages that nobody edited at the places of the
old file, and it has to be the one that the function reads. With the new one there, what is seen and what is saved next is wrong.
So an app that did not look before gives the function the old file again, which it can still read while it has it open, and saves
again. `BLK_LARGE_IS_REPLACED` is no way out of this: the pages that were edited stay, and the new file has their text already.

<!-- c
// The file has to have what a person sees, also after it is saved with somebody typing in the
// middle, and after it is saved again.
static void journal_check(const journal *self, const uint8_t *expected, uint64_t bytes) {
    if (self->file.count == bytes && memcmp(self->file.bytes, expected, (size_t)bytes) == 0) return;
    (void)printf("the file is wrong: %llu bytes\n", (unsigned long long)self->file.count);
}

static void expected_write(uint8_t *expected, uint64_t *bytes, uint64_t at, const char *text) {
    const size_t more = strlen(text);
    memmove(&expected[at + more], &expected[at], (size_t)(*bytes - at));
    memcpy(&expected[at], text, more);
    *bytes += more;
}

#define JOURNAL_BYTES 8000000U
#define JOURNAL_ROOM (JOURNAL_BYTES + 1048576U)

static void journal_open(void) {
    journal self = {.typed = NULL};
    uint8_t *expected = malloc(JOURNAL_ROOM);
    self.file.bytes = malloc(JOURNAL_ROOM);
    self.beside.bytes = malloc(JOURNAL_ROOM);
    if (expected == NULL || self.file.bytes == NULL || self.beside.bytes == NULL) {
        check(BLK_OUT_OF_MEMORY, "make the files");
        return;
    }
    uint64_t bytes = JOURNAL_BYTES;
    for (uint64_t at = 0; at < bytes; at += 1) expected[at] = made_byte(at);
    memcpy(self.file.bytes, expected, JOURNAL_BYTES);
    self.file.count = bytes;
    const blk_large_options options = {.size = sizeof(options),
        .allocator = app_allocator,
        .read = journal_read,
        .read_context = &self,
        .file_bytes = bytes};
    check(blk_large_create(&options, &self.app.large), "open the file");
    self.app.document = blk_large_document(self.app.large);
    const blk_editor_options editor = {
        .size = sizeof(editor), .allocator = app_allocator, .document = self.app.document};
    check(blk_editor_create(&editor, &self.app.editor), "make an editor");
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        app_go(&self.app, 5000000);
        app_type(&self.app, "in the middle ");
        expected_write(expected, &bytes, 5000000, "in the middle ");
        self.typed = "typed ";
        expected_write(expected, &bytes, 100, self.typed);
        journal_save(&self);
        journal_check(&self, expected, bytes);
    }
    blk_editor_destroy(self.app.editor);
    check(blk_large_destroy(self.app.large), "close");
    free(self.file.bytes);
    free(self.beside.bytes);
    free(expected);
}
-->

## Finding

What an editor finds is only in the window. `blk_large_find` goes over the file, some pages in each call, and
`blk_large_replace` replaces all of the matches as one step of undo, or as several if it had to be saved to go on. They look
for a text and not for a pattern.

```c
static void app_find(app *self, const char *text, uint64_t from) {
    blk_large_find *find = NULL;
    check(blk_large_find_create(self->large, &find), "get ready to find");
    blk_large_find_options options = {.size = sizeof(options),
        .pattern = (const uint8_t *)text,
        .pattern_bytes = strlen(text),
        .from = from};
    blk_large_found found = {.size = sizeof(found)};
    blk_result result = BLK_OK;
    while (result == BLK_OK && found.text_bytes == 0) {
        result = blk_large_find_next(find, &options, &found); // Some pages: draw between two.
        options.from = found.next;
    }
    check(result, "find");
    (void)printf("%s: byte %llu\n", text, (unsigned long long)found.start);
    check(blk_large_find_destroy(find), "stop finding");
}
```

## Lines

Nobody knows the number of a line until all that is before it was read. Until then `is_line_known` is zero, the app leaves
its margin empty, and `blk_large_show_line` says `BLK_LARGE_NOT_COUNTED`. The bytes are always known, so the scroll bar goes
by them and does not jump.

With one thread the app calls `blk_large_count_run` while nobody types. With more, `blk_large_ask` says which page to read,
any thread reads it and calls `blk_large_count`, and the thread of the document gives the answer to `blk_large_counted`.

```c
int main(void) {
    app self = {.large = NULL};
    app_open(&self);
    app_go(&self, 4000000000U);
    app_before_frame(&self, 0, 1);
    app_print(&self, 4000000000U);
    app_type(&self, "new ");
    app_print(&self, 4000000000U);
    app_go(&self, 0);
    app_undo(&self); // The window goes back there.
    app_print(&self, 4000000000U);
    app_find(&self, "0080000123", 4000000000U);

    check(blk_large_count_run(self.large, 4), "count some lines");
    blk_large_info info = {.size = sizeof(info)};
    check(blk_large_info_get(self.large, &info), "look");
    (void)printf("all is counted: %d\n", info.counted_bytes == info.bytes);

    blk_editor_destroy(self.editor);
    check(blk_large_destroy(self.large), "close");
    journal_open(); // A person types while it is saved, twice.
    return 0;
}
```

```output
line 0080000000.......
new line 0080000000...
line 0080000000.......
0080000123: byte 4000006155
all is counted: 0
somebody typed: all again
8000020 bytes saved
somebody typed: all again
8000040 bytes saved
```

## When the file changes

Before it draws, the app looks at the size and the time of the file, and tells `blk_large_file_set`:

- **It is longer**, as a log: the new bytes are at the end, and what is on the screen stays. A file that was written again in
  the same place may be longer too. An app that keeps its first and its last bytes sees that they are others.
- **It is another one**, or it is shorter: with `BLK_LARGE_IS_REPLACED` everything is forgotten but the pages that were
  edited. The document is empty until the app calls `blk_large_show`. The answer `BLK_LARGE_CHANGED` of any function means
  this too, but the one of `blk_large_saved`: that one is of an edit of the app, as [Saving](#saving) says.

## What is only of the window

| What | What there is |
| --- | --- |
| Colours | They start at the first line of the window. A comment that began before is wrong until it ends. In a log it is all the same |
| Folds, brackets and sticky lines | The ones of the window |
| Several cursors | All of them inside of the window |
| Finding a pattern | Only with the box of the editor, in the window |
| The scroll bar | It goes by bytes. Lines that wrap are measured in the window |
| A line longer than the window | It is seen in parts |
| A diff, a language server | Nothing: they need all of the text |
| The lines that end with `\r\n` | A page keeps its own. In one that is edited, all of its lines are saved with one ending |

`examples/large.c` is a small app with all of this, in a terminal.

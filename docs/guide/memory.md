# Memory and limits

Each object asks for its memory once, when it is made, and never again. So a key never waits for an allocator, and an app
knows what a document costs before anybody writes in it. What an object cannot do is grow by itself: when a limit is full the answer
is `BLK_LIMIT_REACHED`, and **nothing changed**. There is one exception, a text that is typed: its letters go in one by one, so some
of them may be there already ([below](#when-the-text-does-not-fit)).

Most limits have a usual value, which is zero, and an app never thinks of them. These follow the size of the file, and an
app has to choose them:

| Limit | Where | What it has to be |
| --- | --- | --- |
| `text_bytes_max` | `blk_document_options` | The bytes of the file, and room for what is written and its undo: 1 MiB is a good start |
| `edits_max` | `blk_editor_options` | The lines of the file. Indenting all of them is one edit for each, of 168 bytes. The usual one is 16,384 |
| `undo_steps_max` | `blk_document_options` | Four times that. It counts edits and not commands. The usual one is 65,536 |
| `text_bytes_max` | `blk_editor_options` | What one command writes by itself: for `camelCase` to `snake_case`, the text of before and the one of after. Three times the file is enough. The usual one is 1 MiB |
| `sort_lines_max` | `blk_editor_options` | The lines of the file, to sort them or to delete the ones that are twice. The usual one is 100,000 |
| `spans_max` | `blk_view_options` | One for each 65,535 bytes that the document may ever have, and two for each fold. The usual one is enough for any text |

**`blk_document_options` has an `edits_max` too, and it is another one: leave it at zero.** It is how many changes of a
command are told one by one to who follows the text, and it does not follow the size of the file. Each one takes 1 KiB:

| `edits_max` of a document | What it takes |
| --- | --- |
| Zero: 16,384 changes are told, and there is always room for the undo of 1,000 | 1.7 MiB |
| 16,384, written by hand | 16 MiB |
| 200,000, as the lines of a large file | 199 MiB |

**With the usual limits a file of 20,000 lines opens, and the first command over all of it is refused.** So count the lines
first:

```c
#define BLK_UNSTABLE
#include "app.h"

typedef struct file_limits {
    uint64_t text_bytes_max;
    uint32_t edits_max;
    uint32_t undo_steps_max;
    uint32_t written_bytes_max;
    uint32_t sort_lines_max;
} file_limits;

static uint32_t at_least(uint64_t wanted, uint32_t least) {
    const uint64_t most = 1U << 28U;
    if (wanted < least) return least;
    return (uint32_t)(wanted < most ? wanted : most);
}

static file_limits limits_of(const char *text, uint64_t bytes) {
    uint64_t lines = 1;
    for (uint64_t at = 0; at < bytes; at += 1) lines += text[at] == '\n' ? 1 : 0;
    file_limits limits = {.text_bytes_max = bytes + 1048576};
    limits.edits_max = at_least(lines + lines / 4, 16384); // Some more lines than now.
    limits.undo_steps_max = at_least(4 * (uint64_t)limits.edits_max, 65536);
    limits.written_bytes_max = at_least(3 * bytes + 128 * (uint64_t)limits.edits_max, 1048576);
    limits.sort_lines_max = at_least(limits.edits_max, 100000);
    return limits;
}
```

Each edit costs 32 bytes in the document and some 170 in the editor.

**What is reserved is not what is used.** Blinky asks for the worst case, and writes only in what it needs: with 155,000 lines
commented at once, the reserves add up to more than 1 GiB and the program uses 100 MiB. The system gives the rest when it is
written, so an allocator should not fill what it gives. The ones of Zig do in a safe build: there, use `rawAlloc` and `rawFree`.

**On Linux, ask for small pages.** Many systems give pages of 2 MB by themselves to any large block, and then one byte that is
written takes 2 MB. An empty file with its editor, its colours and its view took 12 MB for that, and 0.5 MB without it. In
the allocator, after asking for a block of more than some tens of KiB:

    madvise(start, bytes, MADV_NOHUGEPAGE); // From the first whole page of the block to the last one.

Replacing a word in each line of 12 MB took from 5 to 8% longer with small pages. So leave the large ones for blocks of 64 MiB or more, of
which most is text. `memory_take` of `examples/terminal.c` does all of it.

## When the text does not fit

The room of a document is the only thing that can grow. `blk_document_reserve` asks the allocator for one block more, and
nothing that was there moves. `missing_bytes` of the answer says how much a command needs, or zero if it is not a matter of bytes: then no
memory helps, and `limit_full` says which limit it was. `room_make` of [app.h](app.h) asks for twice as much, then only for
what is missing, and says whether there was room.

```c
static uint32_t times_grown = 0;

static blk_result command_run(
    blk_document *document, blk_editor *editor, blk_editor_command command) {
    for (;;) {
        blk_editor_answer answer = {.size = sizeof(answer)};
        const blk_result result = blk_editor_do(editor, &command, &answer);
        // It changes the command to what is left of it.
        const uint32_t next = blk_editor_command_next(&command, result, &answer);
        if (next == BLK_NEXT_ROOM && room_make(document, answer.missing_bytes)) {
            times_grown += 1;
            continue;
        }
        if (answer.is_almost_full != 0) (void)blk_document_reserve(document, 1048576);
        return result;
    }
}
```

- **Never run the same command again by yourself.** Of a text with `BLK_HOW_KEYBOARD`, the first `text_done` bytes are in the
  document when there is no room for the next letter, and they would be typed twice. `blk_editor_command_next` leaves only the
  rest. An app with colours, or with widths of letters, does two more things there: [Code](code.md) has the whole loop.

- **`is_almost_full`** comes before that, at 75%. Reserving then, between two keys, is better than in the middle of one.
- A command that a person types forgets the oldest undo before it asks for more, and `undo_forgotten` says how much. An app
  that wants to keep all of it reserves when `is_almost_full`. It never forgets the start of its own step, as the first
  keys of a word: then it asks for more.
- **`BLK_SNAPSHOT_HOLDS_MEMORY`** has `missing_bytes` too, so look at that number and not at the result. Waiting for the
  snapshot to go away is not always a way out: a client of language servers keeps one of each document that is open in it.
- It can be done 31 times, so each one has to be larger than the one before: double what you reserve.
- **A document has 3.6 GiB at most, and twice as much may not fit when what is missing does.** A command asks for some 2 KB for
  each place that it changes, as if each one were far from the others. So one command changes some 1,900,000 places at most,
  whatever the memory: with more, as when all of a larger file is indented, it is `BLK_LIMIT_REACHED`. Nothing changed, and the
  app tells the person.
- The colours, the brackets and the indentation of the document grow in the same call, with one block of their own allocator
  each, also if the app chose their limit. What was known and what was folded stays so. All of them grow or none does: with
  `BLK_OUT_OF_MEMORY` everything is as it was.
- A text whose lines are shorter than usual may fill them before the document: 8 bytes for the colours, 16 for the
  indentation, and 10 for each bracket. Then `is_full` of `blk_document_colours_info`, `blk_document_brackets_info` or
  `blk_document_indents_info` is 1, the lines that are left are plain, and reserving makes room for them.

<!-- c
// A long text that is typed goes in once, however many times the document has to grow for it.
static void letters_fit(uint64_t text_bytes_max, uint32_t letters) {
    char *text = malloc(letters);
    if (text == NULL) exit(EXIT_FAILURE);
    memset(text, 'a', letters);
    const blk_document_options options = {
        .size = sizeof(options), .allocator = app_allocator, .text_bytes_max = text_bytes_max};
    blk_document *document = NULL;
    check(blk_document_create(&options, &document), "open");
    const blk_editor_options editor_options = {
        .size = sizeof(editor_options), .allocator = app_allocator, .document = document};
    blk_editor *editor = NULL;
    check(blk_editor_create(&editor_options, &editor), "make an editor");
    const blk_editor_command type = {.size = sizeof(type),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = (const uint8_t *)text,
        .text_bytes = letters};
    check(command_run(document, editor, type), "type");
    const uint64_t bytes = blk_text_end(blk_document_text(document)).byte;
    if (bytes != letters || times_grown == 0) {
        (void)printf("%u letters, and the text has %llu after it grew %u times\n", letters,
            (unsigned long long)bytes, times_grown);
    }
    blk_editor_destroy(editor);
    check(blk_document_destroy(document), "close");
    free(text);
}

// What the page says that one command may change.
#define PLACES_MOST 1900000U

// The commands from one to another over all of a text of so many lines. None may be refused for its
// size, but the ones with more lines than that.
static void commands_fit(uint32_t lines, uint32_t line_bytes, uint32_t first, uint32_t last) {
    const size_t bytes = (size_t)lines * line_bytes;
    char *text = malloc(bytes + 1);
    if (text == NULL) exit(EXIT_FAILURE);
    for (size_t at = 0; at < bytes; at += 1) {
        const size_t inside = at % line_bytes;
        const size_t first_letter = inside % 7 == 3 ? 'A' : 'a';
        text[at] = inside % 7 == 6 ? ' ' : (char)(first_letter + (at * 7 + at / line_bytes) % 26);
        if (inside == line_bytes - 1) text[at] = '\n';
    }
    text[bytes] = '\0';
    const file_limits limits = limits_of(text, bytes);
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator,
        .text = (const uint8_t *)text,
        .text_bytes = bytes,
        .text_bytes_max = limits.text_bytes_max,
        .undo_steps_max = limits.undo_steps_max};
    blk_document *document = NULL;
    check(blk_document_create(&options, &document), "open");
    const blk_editor_options editor_options = {.size = sizeof(editor_options),
        .allocator = app_allocator,
        .document = document,
        .edits_max = limits.edits_max,
        .text_bytes_max = limits.written_bytes_max,
        .sort_lines_max = limits.sort_lines_max};
    blk_editor *editor = NULL;
    check(blk_editor_create(&editor_options, &editor), "make an editor");
    blk_editor_focus_set(editor, 1);
    for (uint32_t kind = first; kind <= last; kind += 1) {
        for (uint32_t way = 0; way < (kind == BLK_DO_CASE ? 7U : 1U); way += 1) {
            const blk_editor_command all = {.size = sizeof(all), .kind = BLK_DO_SELECT_ALL};
            const blk_editor_command one = {.size = sizeof(one),
                .kind = kind,
                .way = way,
                .text = (const uint8_t *)"a",
                .text_bytes = 1};
            const blk_editor_command undo = {.size = sizeof(undo), .kind = BLK_DO_UNDO};
            (void)blk_editor_do(editor, &all, NULL);
            blk_editor_answer answer = {.size = sizeof(answer)};
            blk_result result = blk_editor_do(editor, &one, &answer);
            for (uint32_t turn = 0; turn < 4; turn += 1) {
                if (!room_make(document, answer.missing_bytes)) break;
                result = blk_editor_do(editor, &one, &answer);
            }
            // What find looks for has a limit that does not follow the size of a file.
            const bool fits = result != BLK_LIMIT_REACHED || answer.limit_full == BLK_FULL_FIND;
            if (fits != (lines <= PLACES_MOST)) {
                (void)printf("command %u of %u lines: %d, and %u is full\n", (unsigned)kind,
                    (unsigned)lines, (int)result, (unsigned)answer.limit_full);
            }
            if (answer.is_edited != 0) (void)blk_editor_do(editor, &undo, NULL);
        }
    }
    blk_editor_destroy(editor);
    check(blk_document_destroy(document), "close");
    free(text);
}
-->

```c
int main(void) {
    // 20,000 lines of three bytes.
    static char text[60001];
    for (uint32_t at = 0; at < 60000; at += 1) text[at] = at % 3 == 2 ? '\n' : 'a';
    const file_limits limits = limits_of(text, strlen(text));
    (void)printf("%u edits, %u of undo\n", limits.edits_max, limits.undo_steps_max);

    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text),
        .text_bytes_max = limits.text_bytes_max,
        .undo_steps_max = limits.undo_steps_max};
    blk_document *document = NULL;
    check(blk_document_create(&options, &document), "open");
    const blk_editor_options editor_options = {.size = sizeof(editor_options),
        .allocator = app_allocator,
        .document = document,
        .edits_max = limits.edits_max,
        .text_bytes_max = limits.written_bytes_max,
        .sort_lines_max = limits.sort_lines_max};
    blk_editor *editor = NULL;
    check(blk_editor_create(&editor_options, &editor), "make an editor");

    const blk_editor_command all = {.size = sizeof(all), .kind = BLK_DO_SELECT_ALL};
    check(command_run(document, editor, all), "select");
    const blk_editor_command indent = {.size = sizeof(indent), .kind = BLK_DO_INDENT};
    check(command_run(document, editor, indent), "indent");
    (void)printf("%llu bytes, and it had to grow: %u\n",
        (unsigned long long)blk_text_end(blk_document_text(document)).byte, times_grown);

    blk_editor_destroy(editor);
    check(blk_document_destroy(document), "close");
    times_grown = 0;
    letters_fit(12288, 60000);
    commands_fit(16500, 3, 0, BLK_DO_LINE_BREAK);
    commands_fit(101000, 4, BLK_DO_DELETE_DUPLICATES, BLK_DO_DELETE_DUPLICATES);
    commands_fit(1500, 900, BLK_DO_CASE, BLK_DO_CASE);
// 32 bits have no such memory, and the sanitizers of clang take minutes.
#if UINTPTR_MAX > UINT32_MAX && !defined(__clang__)
    commands_fit(980000, 3, BLK_DO_INDENT, BLK_DO_INDENT);
    commands_fit(1950000, 3, BLK_DO_INDENT, BLK_DO_INDENT);
#endif
    return 0;
}
```

```output
25001 edits, 100004 of undo
140000 bytes, and it had to grow: 1
```

## Other limits

- `cursors_max` of an editor, and `anchors_max` of its document: two anchors for each cursor, and more while a command keeps
  selections. The usual ones are for 10,000 cursors in one editor. A document with several editors needs more anchors.
- `BLK_FOLLOWERS_MAX`, 32: how many objects follow one document, as its views, its brackets and its boxes of find. The
  comment over it says how many each one counts. A program of ours never comes near it, and one that shows the same document
  in twenty panes does.
- 16 snapshots at once ([Threads and snapshots](threads.md)).

`reserved_bytes` of `blk_document_info` says all that a document has asked for.

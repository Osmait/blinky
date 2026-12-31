# What changed

`blk_diff` compares two texts and says which lines changed, and which part of them. It is for two texts side by side, and
for the marks beside the lines that are not as they were saved. The answer is the one of the diff editor of Monaco.

## Two texts

The texts come from two snapshots, so the document may change meanwhile, and another thread may do the work
([Threads and snapshots](threads.md)). Here one was taken when the file was saved:

```c
#define BLK_UNSTABLE
#include "app.h"

static const char *kind_of(const blk_diff_lines *lines) {
    if (lines->original.start == lines->original.end) return "added";
    return lines->modified.start == lines->modified.end ? "deleted" : "changed";
}

static void changes_print(blk_diff *diff, const blk_snapshot *saved, const blk_snapshot *now) {
    const blk_diff_question question = {.size = sizeof(question),
        .original = blk_snapshot_text(saved),
        .modified = blk_snapshot_text(now),
        .steps_max = 500000000};
    check(blk_diff_open(diff, &question), "start to compare");
    while (blk_diff_run(diff, 100000) == 0) continue; // An app paints between two of them.

    blk_diff_info info = {.size = sizeof(info)};
    check(blk_diff_info_get(diff, &info), "ask for the answer");
    for (uint32_t at = 0; at < info.changes_count; at += 1) {
        blk_diff_change change;
        (void)blk_diff_changes(diff, at, &change, 1);
        (void)printf("%s: lines %u to %u were %u to %u\n", kind_of(&change.lines),
            change.lines.modified.start, change.lines.modified.end, change.lines.original.start,
            change.lines.original.end);
        for (uint32_t one = 0; one < change.parts_count; one += 1) {
            blk_diff_part part;
            (void)blk_diff_parts(diff, change.parts_first + one, &part, 1);
            (void)printf("  bytes %llu to %llu\n", (unsigned long long)part.modified.start,
                (unsigned long long)part.modified.end);
        }
    }
}
```

- Lines start at zero, and `end` is the one after the last. When `start` and `end` are the same there are no lines on that
  side, and the change goes before that one.
- `steps_max` is a number of comparisons and not a time, so the same texts have the same answer in every computer. With
  `is_late`, the steps ended before and some changes are larger than they should. They are still right.
- `BLK_DIFF_MOVES` also looks for lines that went to another place: `blk_diff_moves`.
- One object compares any number of pairs, one after another. It is made for as many lines as the longest text has.

## The edits of a formatter

Many formatters answer with the whole text again. Written as it comes, the cursor goes to the end, the marks are lost, and
undo keeps two copies. `blk_smaller` leaves only what is different:

```c
static void text_format(blk_document *document, const char *formatted) {
    const blk_smaller_options options = {.size = sizeof(options), .allocator = app_allocator};
    blk_smaller *smaller = NULL; // An app makes it once.
    check(blk_smaller_create(&options, &smaller), "make what makes edits smaller");
    const blk_edit whole = {.start = 0,
        .end = blk_text_end(blk_document_text(document)).byte,
        .text = (const uint8_t *)formatted,
        .text_bytes = strlen(formatted)};
    const blk_smaller_question question = {
        .size = sizeof(question), .edits = &whole, .count = 1, .steps_max = 50000000};
    blk_smaller_answer answer = {.size = sizeof(answer)};
    check(blk_smaller_run(smaller, document, &question, &answer), "make them smaller");
    for (uint32_t at = 0; at < answer.count; at += 1) {
        const blk_edit *edit = &answer.edits[at];
        (void)printf("bytes %llu to %llu: '%.*s'\n", (unsigned long long)edit->start,
            (unsigned long long)edit->end, (int)edit->text_bytes, (const char *)edit->text);
    }
    if (answer.count > 0) {
        const blk_command command = {
            .size = sizeof(command), .edits = answer.edits, .count = answer.count};
        check(blk_document_edit(document, &command, NULL), "format");
    }
    blk_smaller_destroy(smaller);
}

int main(void) {
    blk_document *document = document_open("one\ntwo\nthree\nfour\n");
    blk_snapshot *saved = NULL;
    check(blk_snapshot_take(document, &saved), "remember what was saved");

    const blk_edit edits[] = {{.start = 4, .end = 8}, // Without its second line.
        {.start = 8, .end = 13, .text = (const uint8_t *)"x=  3", .text_bytes = 5},
        {.start = 19, .end = 19, .text = (const uint8_t *)"five\n", .text_bytes = 5}};
    const blk_command command = {.size = sizeof(command), .edits = edits, .count = 3};
    check(blk_document_edit(document, &command, NULL), "edit");
    text_format(document, "one\nx = 3\nfour\nfive\n");

    blk_snapshot *now = NULL;
    check(blk_snapshot_take(document, &now), "take a snapshot");
    const blk_diff_options options = {.size = sizeof(options),
        .lines_max = 1000,
        .text_bytes_max = 65536,
        .allocator = app_allocator};
    blk_diff *diff = NULL;
    check(blk_diff_create(&options, &diff), "make what compares");
    changes_print(diff, saved, now);

    blk_diff_destroy(diff);
    blk_snapshot_release(now);
    blk_snapshot_release(saved);
    check(blk_document_destroy(document), "close");
    return 0;
}
```

```output
bytes 5 to 5: ' '
bytes 6 to 7: ''
changed: lines 1 to 2 were 1 to 3
  bytes 4 to 9
added: lines 3 to 4 were 4 to 4
  bytes 15 to 20
```

`steps_max` says how long the app may wait, because `blk_smaller_run` does all of its work in one call: with 50,000,000 it is
less than a third of a second. A text that needs more, as a JSON file of 20 KB that was in one line, is written as it came,
in one edit (`is_coarse`). With zero there is no limit, and that file with 50 KB takes some seconds.

The snapshot of what was saved holds its old text while it is alive, so an app with little memory keeps the file instead,
and opens it as another document to compare.

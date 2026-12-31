# Find and replace

There are two ways. A **search** reads a text and gives its matches, and it is for looking in many files. A **box of find**
goes over an editor: it knows its cursor, paints the matches, replaces them and follows what somebody writes.

Neither of them looks at all of a long text in one call. The app says how much work to do each time, so a screen never
waits.

## A search

It needs no memory of its own, and works over a snapshot in another thread ([Threads and snapshots](threads.md)):

```c
#define BLK_UNSTABLE
#include "app.h"

static uint32_t matches_count(const blk_text *text, const char *pattern) {
    const blk_search_options options = {.size = sizeof(options),
        .flags = BLK_SEARCH_IGNORES_CASE,
        .pattern = (const uint8_t *)pattern,
        .pattern_bytes = strlen(pattern),
        .end = blk_text_end(text).byte};
    blk_search search;
    check(blk_search_open(text, &options, &search), "open a search");
    uint32_t count = 0;
    for (;;) {
        blk_match match;
        const uint32_t found = blk_search_next(&search, 1U << 20U, &match);
        if (found == BLK_SEARCH_END) return count;
        // With BLK_SEARCH_MORE it did its work: a moment to look whether somebody cancelled it.
        if (found == BLK_SEARCH_FOUND) count += 1;
    }
}
```

## A box of find

One is enough for all the editors of an app. It searches a text or a pattern of JavaScript, only whole words, and only in
some parts. What a command starts goes on in `blk_finding_step`:

```c
// An app with a screen calls the step once in each frame, and paints meanwhile.
static blk_finding_state find_finish(blk_finding *finding) {
    while (blk_finding_step(finding, 10000) == 0) continue;
    blk_finding_state state = {.size = sizeof(state)};
    check(blk_finding_get(finding, &state), "ask for the state");
    return state;
}

static void find_ask(blk_finding *finding, const char *pattern, const char *replacement) {
    const blk_finding_asked asked = {.size = sizeof(asked),
        .flags = BLK_FINDING_REGEX | BLK_FINDING_LOOPING | BLK_FINDING_MOVING,
        .text = {.text = (const uint8_t *)pattern, .text_bytes = strlen(pattern)},
        .replacement = {.text = (const uint8_t *)replacement, .text_bytes = strlen(replacement)}};
    check(blk_finding_change(finding, &asked), "ask");
}
```

- `pattern` of the state says whether the pattern is good. While a person writes one it is wrong most of the time, and
  that is no error of the app.
- `blk_view_finding_set` puts the matches in the frames of a view, with the looks that the box was made with.
- After a command of the editor call `blk_finding_moved`, and after an edit ask for `BLK_FINDING_SEARCH` a moment later.
- Replacing all is one step of undo, and it is all or nothing. If the document lacks room, `result` of the state is
  `BLK_LIMIT_REACHED` and `missing_bytes` says how much to reserve before asking again. When it is nothing, the cursors are
  where they were too.
- Replacing all reads a snapshot of its own. With the 16 that a document may have in the hands of the app,
  `blk_finding_do` itself answers `BLK_LIMIT_REACHED`, and it works again when one is released.
- `edits_max` of the box is not above the one of its editor. They have the same usual value.

```c
int main(void) {
    blk_document *document = document_open("one(1);\ntwo(2);\nOne(3);\n");
    (void)printf("%u in the text\n", matches_count(blk_document_text(document), "one"));

    const blk_editor_options editor_options = {.size = sizeof(editor_options),
        .allocator = app_allocator,
        .document = document};
    blk_editor *editor = NULL;
    check(blk_editor_create(&editor_options, &editor), "make an editor");
    const blk_finding_options options = {.size = sizeof(options), .allocator = app_allocator};
    blk_finding *finding = NULL;
    check(blk_finding_create(&options, &finding), "make a box of find");
    check(blk_finding_open(finding, editor), "open it");

    find_ask(finding, "(\\w+)\\((\\d)\\)", "$1[$2]");
    blk_finding_state state = find_finish(finding);
    (void)printf("%u matches, in number %u\n", state.count, state.at);
    check(blk_finding_do(finding, BLK_FINDING_NEXT, 0), "go to the next one");
    state = find_finish(finding);
    blk_range match;
    check(blk_finding_match(finding, state.at - 1, &match), "look for the match");
    (void)printf("number %u starts at %llu\n", state.at, (unsigned long long)match.start);
    check(blk_finding_do(finding, BLK_FINDING_REPLACE_ALL, 0), "replace all");
    state = find_finish(finding);
    check(state.result, "replace all");
    text_print(blk_document_text(document));

    blk_finding_close(finding);
    blk_finding_destroy(finding);
    blk_editor_destroy(editor);
    check(blk_document_destroy(document), "close");
    return 0;
}
```

```output
2 in the text
3 matches, in number 1
number 2 starts at 8
one[1];
two[2];
One[3];
```

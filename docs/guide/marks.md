# Marks and decorations

Whatever an app paints over the code, as an error, a breakpoint or a match, has to stay with its text while somebody
writes before it. There are two ways, and none of them is to move numbers by hand.

- An **anchor** is one place that follows the text, in every edit, undo and redo. It is for what nobody paints: where a
  person was, or where an answer has to go.
- A **decoration** is a range that follows the text, and says how it is painted. The views of the document put it in their
  frames.

## A decoration

`look` is a number of the app, which knows what colour or what picture it is. `paint` says which parts it paints, and `marks`
what it does when somebody writes just at its ends: without anything, the text at its start is in and the one at its end is
out.

```c
#define BLK_UNSTABLE
#include "app.h"

#define LOOK_ERROR 1

static blk_mark error_add(blk_decorations *decorations, uint64_t start, uint64_t end) {
    const blk_decoration_options options = {.size = sizeof(options),
        .start = start,
        .end = end,
        .marks = BLK_MARK_START_AFTER, // What is written at its ends is not of the error.
        .decoration = {.look = LOOK_ERROR,
            .paint = BLK_PAINT_BACK | BLK_PAINT_RULER,
            .flags = BLK_DECORATION_IS_PROBLEM}};
    blk_mark mark;
    check(blk_decorations_add(decorations, &options, &mark), "add an error");
    return mark;
}

static void error_print(const blk_decorations *decorations, blk_mark mark) {
    blk_decoration_options now = {.size = sizeof(now)};
    check(blk_decorations_get(decorations, mark, &now), "look for the error");
    (void)printf("the error is from %llu to %llu\n", (unsigned long long)now.start,
        (unsigned long long)now.end);
}
```

A view paints the ones of `blk_view_decorations_set`. In a frame, `decorations` of a row has its parts there, and `looks`
of a piece the ones that change its letters (`BLK_PAINT_TEXT`). `blk_decorations_find` has all the ones of a range, for the
box that comes when the mouse stops over an error.

`owner` of a decoration is the number of one view, for something that only one of them shows. `blk_decorations_clear` takes
out the ones of an owner: the simple way when a server says all the errors again.

## An anchor

`BLK_SIDE_BEFORE` and `BLK_SIDE_AFTER` say where it stays when something is written just there.

```c
static void line_insert(blk_document *document, const char *text) {
    const blk_edit edit = {.text = (const uint8_t *)text, .text_bytes = strlen(text)};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    check(blk_document_edit(document, &command, NULL), "write at the start");
}

int main(void) {
    blk_document *document = document_open("int one = tow;\n");
    blk_decorations *decorations = NULL;
    check(blk_decorations_create(&app_allocator, document, 1000, &decorations), "make them");
    const blk_mark mark = error_add(decorations, 10, 13);
    blk_anchor anchor;
    check(blk_anchor_add(document, 4, BLK_SIDE_AFTER, &anchor), "add an anchor");

    line_insert(document, "// new\n");
    error_print(decorations, mark);
    uint64_t place = 0;
    check(blk_anchor_place(document, anchor, &place), "look for the anchor");
    (void)printf("the anchor is at %llu\n", (unsigned long long)place);

    check(blk_document_undo(document, NULL), "undo");
    error_print(decorations, mark);

    check(blk_anchor_remove(document, anchor), "remove the anchor");
    blk_decorations_destroy(decorations);
    check(blk_document_destroy(document), "close");
    return 0;
}
```

```output
the error is from 17 to 20
the anchor is at 11
the error is from 10 to 13
```

## Which one to use

| What | With |
| --- | --- |
| Errors, breakpoints, changes of git, the word under the cursor | A decoration |
| All the places where a name is | `blk_echoes`, which finds and paints them |
| Matches of a search | The box of find, which has its own ([Find and replace](find.md)) |
| Colours that a language server says | `blk_given`, one for each token |
| A text that is not in the document, as the type of a name | `blk_view_hint_add` |
| Room between two lines | `blk_view_zone_add` |

`count_max` of `blk_decorations_create` is reserved, 56 bytes for each one, and one more is `BLK_LIMIT_REACHED`: an app
shows the first ones and says that there are more.

# Places, views and files

Five things that every editor has, and where the first code that one writes does something else: going to a line, opening
a file as it was left, a text that nobody writes, selecting a rectangle, and one file in two parts of the window.

```c
#define BLK_UNSTABLE
#include "app.h"

#define SCREEN_HEIGHT 200
#define ROW_HEIGHT 20

// A part of the window. Several of them may show one document.
typedef struct part {
    blk_editor *editor;
    blk_view *view;
    blk_folds *folds;
} part;

static void part_open(part *self, blk_document *document, blk_document_indents *indents) {
    const blk_editor_options editor = {
        .size = sizeof(editor), .allocator = app_allocator, .document = document};
    check(blk_editor_create(&editor, &self->editor), "make an editor");
    check(blk_editor_indents_set(self->editor, indents), "its indentation");
    blk_view_settings settings = {.size = sizeof(settings)};
    check(blk_view_settings_usual(&settings), "ask for the usual settings");
    settings.width = 400;
    settings.height = SCREEN_HEIGHT;
    settings.row_height = ROW_HEIGHT;
    settings.units = 1;
    settings.narrow = 10; // Each letter of ASCII has 10 pixels.
    settings.wide = 20;
    settings.control = 10;
    const blk_view_options view = {.size = sizeof(view),
        .allocator = app_allocator,
        .editor = self->editor,
        .settings = &settings};
    check(blk_view_create(&view, &self->view), "make a view");
    const blk_folds_options folds = {
        .size = sizeof(folds), .allocator = app_allocator, .editor = self->editor};
    check(blk_folds_create(&folds, &self->folds), "make its folds");
}

static void part_close(const part *self) {
    blk_folds_destroy(self->folds);
    blk_view_destroy(self->view);
    blk_editor_destroy(self->editor);
}

// All of the work that a real app does in parts, after each frame: `code.md`.
static void part_run(const part *self, blk_document_indents *indents) {
    while (blk_document_indents_run(indents, 4000) == 0) {}
    uint32_t state = BLK_FOLDS_MORE;
    while (state == BLK_FOLDS_MORE) check(blk_folds_step(self->folds, &state), "look for folds");
}
```

## Going to a line

For an error, a result of a search or `file.c:403`. `BLK_DO_MOVE_TO` is a click: it goes to a place that is seen, so in a
closed fold it ends in another line. Three calls go anywhere, in this order: the selection, then what hides it opens, and
then the screen goes there. `blk_editor_select` alone does not move the screen.

After an edit the folds have steps left, which an app does after a frame. Until they end, `blk_folds_reveal` is `BLK_BUSY`, as
`blk_folds_do`, so they end here first.

```c
static void folds_end(const part *self) {
    uint32_t state = BLK_FOLDS_MORE;
    while (state == BLK_FOLDS_MORE) check(blk_folds_step(self->folds, &state), "look for folds");
}

static void place_go(const part *self, const blk_text *text, blk_position position) {
    uint64_t place = 0;
    check(blk_text_position_find(text, position, BLK_ENCODING_UTF16, &place), "find the place");
    const blk_selection selection = {.anchor = place, .cursor = place};
    check(blk_editor_select(self->editor, &selection, 1, NULL), "select");
    folds_end(self);
    const blk_result opened = blk_folds_reveal(self->folds);
    if (opened != BLK_NOTHING_TO_DO) check(opened, "open its folds");
    check(blk_view_reveal(self->view, place, place, BLK_REVEAL_CENTER_OUTSIDE, 0), "show it");
}
```

With `BLK_REVEAL_CENTER_OUTSIDE` nothing moves if the place is already on the screen.

## A file as it was left

The folds, the cursors and the scroll are of the app to keep. They go back in that order: closing a fold takes out the
cursors that are inside, and moves all that is under it, so a scroll that was set before is another part of the text.

```c
typedef struct file_left {
    blk_fold_saved folds[100];
    uint32_t folds_count;
    uint32_t has_folded_imports;
    blk_selection selections[100];
    uint32_t selections_count;
    uint64_t scroll_top;
} file_left;

static void file_leave(const part *self, file_left *left) {
    blk_folds_info folds = {.size = sizeof(folds)};
    check(blk_folds_info_get(self->folds, &folds), "ask the folds");
    left->has_folded_imports = folds.has_folded_imports;
    left->folds_count = blk_folds_save(self->folds, left->folds, 100);
    if (left->folds_count > 100) left->folds_count = 100; // A real app asks again with more room.
    left->selections_count = blk_editor_selections(self->editor, left->selections, 100);
    if (left->selections_count > 100) left->selections_count = 100;
    blk_view_info view = {.size = sizeof(view)};
    check(blk_view_info_get(self->view, &view), "ask the view");
    left->scroll_top = view.scroll_top;
}

static void file_back(const part *self, const file_left *left) {
    check(blk_folds_restore(
              self->folds, left->folds, left->folds_count, left->has_folded_imports),
        "fold");
    check(blk_editor_select(self->editor, left->selections, left->selections_count, NULL),
        "select");
    check(blk_view_scroll_set(self->view, left->scroll_top, 0), "scroll");
}
```

If the file may have changed in between, a place may be past its end now, and then `blk_editor_select` is `BLK_INVALID`.
An app that keeps lines and columns asks for the places with `blk_text_position_find`, which always gives one.

## A text that nobody writes

A log, or the output of a program. `BLK_SETTING_READ_ONLY` is for the person **and** for `blk_editor_edit`, which answers
`BLK_NOTHING_TO_DO`. With [the keys of Vim](vim.md), what would change the text says E21. The app adds its lines with
`blk_document_edit`, and the cursors of every editor go with the text.

```c
static void log_open(const part *self) {
    blk_editor_settings settings = {.size = sizeof(settings)};
    check(blk_editor_settings_get(self->editor, &settings), "ask");
    settings.flags |= BLK_SETTING_READ_ONLY;
    check(blk_editor_settings_set(self->editor, &settings), "set");
}

static void log_add(blk_document *document, const char *line) {
    const uint64_t end = blk_text_end(blk_document_text(document)).byte;
    const blk_edit edit = {.start = end,
        .end = end,
        .text = (const uint8_t *)line,
        .text_bytes = strlen(line)};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    check(blk_document_edit(document, &command, NULL), "add a line");
}
```

## Selecting a rectangle

With Shift and Alt down, or with the middle button. Where it starts is `BLK_DO_COLUMN_SELECT`, and each move of the mouse
is the same command with `BLK_HOW_CONTINUING`, and not with `BLK_HOW_SELECTING` as a plain selection. Its column is
`visible` of the hit, for the mouse may be at the right of a short line.

```c
static void rectangle_drag(const part *self, int32_t x, int32_t y, bool is_first) {
    blk_view_hit hit = {.size = sizeof(hit)};
    check(blk_view_hit_get(self->view, x, y, &hit), "ask what is there");
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_COLUMN_SELECT,
        .flags = is_first ? 0 : BLK_HOW_CONTINUING,
        .place = hit.place,
        .aside = hit.aside,
        .visible = hit.visible};
    check(blk_editor_do(self->editor, &command, NULL), "select a rectangle");
}
```

## One file in two parts of the window

It is two editors over one document, each one with its view and its folds. What is written in one is in the other at once.

| Of each editor | Of the document, so of both |
| --- | --- |
| Cursors, scroll, folds and settings | The text, undo, colours, brackets and marks |
| Its proposals and its box of find | The tab size, if both have the same `blk_document_indents` |

Only one has the keyboard. `blk_editor_focus_set` says which one each time that it changes: undo gives the cursors back to
that one.

```c
static void focus_change(const part *from, const part *to) {
    blk_editor_focus_set(from->editor, 0);
    blk_editor_focus_set(to->editor, 1);
}
```

## All of it

```c
static void part_print(const part *self, const blk_text *text, const char *name) {
    blk_selection selections[8];
    const uint32_t count = blk_editor_selections(self->editor, selections, 8);
    blk_position position = {.line = 0};
    check(blk_text_position_of(text, selections[0].cursor, BLK_ENCODING_UTF16, &position), "ask");
    blk_view_info info = {.size = sizeof(info)};
    check(blk_view_info_get(self->view, &info), "ask the view");
    (void)printf("%s: line %u, column %u, %u selections, %u pixels down\n", name,
        (uint32_t)position.line, (uint32_t)position.column, count, (uint32_t)info.scroll_top);
}

int main(void) {
    static char code[20000];
    size_t used = 0;
    for (uint32_t at = 0; at < 200; at += 1) {
        used += (size_t)snprintf(&code[used], sizeof(code) - used, "int f%u(void) {\n", at);
        used += (size_t)snprintf(&code[used], sizeof(code) - used, "    int a = 1;\n    return a;\n}\n");
    }
    blk_document *document = document_open(code);
    const blk_text *text = blk_document_text(document);
    const blk_document_indents_options options = {
        .size = sizeof(options), .allocator = app_allocator, .document = document};
    blk_document_indents *indents = NULL;
    check(blk_document_indents_create(&options, &indents), "indentation");
    part left = {.editor = NULL};
    part right = {.editor = NULL};
    part_open(&left, document, indents);
    part_open(&right, document, indents);
    part_run(&left, indents);
    part_run(&right, indents);
    blk_editor_focus_set(left.editor, 1);

    const uint32_t closed[] = {20, 400};
    const blk_folds_command fold = {.size = sizeof(fold), .lines_count = 2, .lines = closed};
    check(blk_folds_do(left.folds, &fold), "fold");
    log_add(document, "// Written just now.\n"); // And no frame came after it.
    place_go(&left, text, (blk_position){.line = 402, .column = 2});
    part_print(&left, text, "gone to a line");

    // The other part shows the same, as when the app starts again.
    static file_left kept;
    file_leave(&left, &kept);
    file_back(&right, &kept);
    part_print(&right, text, "as it was left");

    check(blk_view_scroll_set(right.view, 0, 0), "scroll");
    focus_change(&left, &right);
    rectangle_drag(&right, 40, 10, true);
    rectangle_drag(&right, 80, 70, false);
    part_print(&right, text, "a rectangle");
    part_print(&left, text, "the other part");

    log_open(&left);
    log_add(document, "done\n");
    (void)printf("%u lines\n", (uint32_t)blk_text_end(text).line + 1U);
    part_close(&right);
    part_close(&left);
    blk_document_indents_destroy(indents);
    check(blk_document_destroy(document), "close");
    return 0;
}
```

```output
gone to a line: line 402, column 2, 1 selections, 7910 pixels down
as it was left: line 402, column 2, 1 selections, 7910 pixels down
a rectangle: line 0, column 8, 3 selections, 0 pixels down
the other part: line 402, column 2, 1 selections, 7910 pixels down
803 lines
```

# Around the text

A view knows three things that are not in its frame, and that an app asks for if it wants them: the lines that **stay at the top**
while the code inside of them moves, the **ruler** beside the scroll bar with a mark for each error of the file, and the text
that a **screen reader** has. This page has the three over one file.

```c
#define BLK_UNSTABLE
#include "app.h"

#define SCREEN_HEIGHT 160
#define ROW_HEIGHT 20
#define LOOK_ERROR 1

typedef struct app {
    blk_document *document;
    blk_document_indents *indents;
    blk_decorations *errors;
    blk_editor *editor;
    blk_view *view;
    blk_folds *folds;
    blk_sticky *sticky;
} app;
```

## The lines that stay at the top

They are the first lines of the folds that the screen is in, the function and the `if` where somebody reads. So an app makes
`blk_folds` before ([Colours, brackets and folds](code.md)), and without them there are none.

```c
static void sticky_open(app *self) {
    // Three lines at most, and never more than a quarter of the screen.
    const blk_sticky_options options = {.size = sizeof(options),
        .lines_max = 3,
        .allocator = app_allocator,
        .view = self->view};
    check(blk_sticky_create(&options, &self->sticky), "the lines that stay");
}
```

After the frame of the view, `blk_sticky_frame` gives another one, small, with a row for each line. It is painted as the first
one ([The frame](frame.md)), over it, with a back that is not transparent. Its rows go **from the last one to the first**: when
what a line starts ends, that line goes up under the one before it.

```c
static void sticky_paint(app *self) {
    blk_frame frame = {.size = sizeof(frame)};
    check(blk_view_frame(self->view, &frame), "make a frame");
    (void)printf("the first line on the screen is %u\n", frame.rows[0].line + 1);
    uint32_t ends[BLK_STICKY_MAX];
    check(blk_sticky_frame(self->sticky, &frame, ends), "ask for the lines");
    for (uint32_t at = frame.rows_count; at > 0; at -= 1) {
        const blk_frame_row *row = &frame.rows[at - 1];
        // It may be above the top, so this is a number with a sign.
        const int64_t y = (int64_t)row->top - (int64_t)frame.scroll_top;
        (void)printf("  over it at %lld: '%.*s', up to line %u\n", (long long)y, (int)row->bytes,
            (const char *)&frame.text[row->text], ends[at - 1] + 1);
    }
}
```

A click there goes to the line of its row. And the cursor may be **under** them: the app sets `rows_around` of the view to
`lines_max` or more, so that what a command shows is always below.

## The ruler

Any decoration with `BLK_PAINT_RULER` has a mark there ([Marks and decorations](marks.md)), and so do the matches of the box of
find and the other places of a word, if their looks say it. `blk_view_ruler` puts all the text in the pixels that the app
has, and gives each mark at least `height_min`, so that one error in a long file is still seen.

```c
static void ruler_paint(const app *self) {
    blk_ruler_mark marks[16];
    const uint32_t count = blk_view_ruler(self->view, SCREEN_HEIGHT, 4, marks, 16);
    // With more than fit, `count` is larger than the room, and an app asks again.
    for (uint32_t at = 0; at < count && at < 16; at += 1) {
        (void)printf("a mark of %u from pixel %u to %u\n", marks[at].look, marks[at].part.from,
            marks[at].part.to);
    }
}
```

`lane` is of the app, as the column of a mark when there are several kinds. With thousands of marks it takes longer than a
frame: ask for it some time after an edit, and not before each frame.

## A screen reader

The system asks an app what text there is and where the cursor is, and says it aloud. All of the file is too much to give, so
the app gives a page around the main cursor. `blk_view_reader_page` says which one: `start` and `end` are places of the
document, and 10 rows is what Monaco has.

```c
static void reader_tell(const app *self) {
    blk_reader_page page = {.size = sizeof(page)};
    check(blk_view_reader_page(self->view, 3, &page), "ask for the page");
    char text[256];
    uint64_t copied = 0;
    const uint64_t bytes = page.end - page.start;
    if (bytes >= sizeof(text)) exit(EXIT_FAILURE); // A real app has room for a page.
    check(blk_text_read(blk_document_text(self->document), page.start, (uint8_t *)text, bytes,
              &copied), "read it");
    (void)printf("the reader has %llu bytes from %llu, and the cursor is at %llu of them:\n%.*s",
        (unsigned long long)copied, (unsigned long long)page.start,
        (unsigned long long)(page.selection.cursor - page.start), (int)copied, text);
}
```

- Give it again after each command that moves the cursor or changes the text.
- After a long selection, what is from `skipped_start` to `skipped_end` is not given: Monaco puts `…` there.
- With `is_last_line_empty` the app adds one line break at the end, or the reader does not know that there is an empty line.
- How it gets to the system is of each one: UI Automation on Windows, AT-SPI on Linux and NSAccessibility on macOS. In a web
  page, a `<textarea>` that nobody sees has the text and the selection.

What each command wrote or deleted is in `blk_document_changes`, for an app that says it by itself.

## All together

```c
static void app_open(app *self, const char *text) {
    self->document = document_open(text);
    const blk_document_indents_options indents = {.size = sizeof(indents),
        .language = BLK_LANGUAGE_UNKNOWN, // Folds by indentation, which any text has.
        .allocator = app_allocator,
        .document = self->document};
    check(blk_document_indents_create(&indents, &self->indents), "indentation");
    const blk_editor_options editor = {
        .size = sizeof(editor), .allocator = app_allocator, .document = self->document};
    check(blk_editor_create(&editor, &self->editor), "make an editor");
    check(blk_editor_indents_set(self->editor, self->indents), "its indentation");
    blk_view_settings settings = {.size = sizeof(settings)};
    check(blk_view_settings_usual(&settings), "ask for the usual settings");
    settings.width = 400;
    settings.height = SCREEN_HEIGHT;
    settings.row_height = ROW_HEIGHT;
    settings.units = 1;
    settings.narrow = 10; // Each letter of ASCII has 10 pixels.
    settings.wide = 20;
    settings.control = 10;
    settings.rows_around = 3;
    const blk_view_options view = {.size = sizeof(view),
        .allocator = app_allocator,
        .editor = self->editor,
        .settings = &settings};
    check(blk_view_create(&view, &self->view), "make a view");
    const blk_folds_options folds = {
        .size = sizeof(folds), .allocator = app_allocator, .editor = self->editor};
    check(blk_folds_create(&folds, &self->folds), "make its folds");
    check(blk_decorations_create(&app_allocator, self->document, 100, &self->errors), "marks");
    check(blk_view_decorations_set(self->view, self->errors), "show them");
    sticky_open(self);
    // A real app does this in parts, between two frames: `code.md`.
    while (blk_document_indents_run(self->indents, 4000) == 0) {}
    uint32_t state = BLK_FOLDS_MORE;
    while (state == BLK_FOLDS_MORE) check(blk_folds_step(self->folds, &state), "look for folds");
}

static void app_close(const app *self) {
    blk_sticky_destroy(self->sticky);
    check(blk_view_decorations_set(self->view, NULL), "leave the marks");
    blk_folds_destroy(self->folds);
    blk_view_destroy(self->view);
    blk_editor_destroy(self->editor);
    blk_decorations_destroy(self->errors);
    blk_document_indents_destroy(self->indents);
    check(blk_document_destroy(self->document), "close");
}

int main(void) {
    app self = {.document = NULL};
    app_open(&self, "def total(list):\n"
                    "    sum = 0\n"
                    "    for one in list:\n"
                    "        if one > 0:\n"
                    "            sum += one\n"
                    "        else:\n"
                    "            sum -= one\n"
                    "    return sum\n"
                    "\n"
                    "print(total([1, -2, 3]))\n");
    const blk_decoration_options error = {.size = sizeof(error),
        .start = 17,
        .end = 28,
        .decoration = {.look = LOOK_ERROR, .paint = BLK_PAINT_BACK | BLK_PAINT_RULER}};
    blk_mark mark;
    check(blk_decorations_add(self.errors, &error, &mark), "add an error");

    check(blk_view_scroll_set(self.view, 4 * ROW_HEIGHT, 0), "scroll");
    sticky_paint(&self);
    ruler_paint(&self);
    const blk_editor_command down = {.size = sizeof(down), .kind = BLK_DO_DOWN, .count = 4};
    check(blk_editor_do(self.editor, &down, NULL), "go down");
    reader_tell(&self);
    app_close(&self);
    return 0;
}
```

```output
the first line on the screen is 5
  over it at 20: '    for one in list:', up to line 7
  over it at 0: 'def total(list):', up to line 9
a mark of 1 from pixel 8 to 17
the reader has 57 bytes from 50, and the cursor is at 20 of them:
        if one > 0:
            sum += one
        else:
```

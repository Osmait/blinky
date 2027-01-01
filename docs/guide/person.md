# What a person does

The first day of any editor: typing, copying, undoing, turning the wheel, selecting with the mouse, and writing an accent.
All of it is a command of `blk_editor_do`, or one call of the view. Which key does each one is of the app, and
[Which key does what](keys.md) has the usual ones.

```c
#define BLK_UNSTABLE
#include "app.h"

#define SCREEN_HEIGHT 100
#define ROW_HEIGHT 20

typedef struct app {
    blk_document *document;
    blk_editor *editor;
    blk_view *view;
    char clipboard[4096]; // Of the system, in a real app.
    uint32_t is_line;     // What was copied is a line without a selection.
} app;

static void command_do(const app *self, uint32_t kind, uint32_t flags, const char *text) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = kind,
        .flags = flags,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text)};
    const blk_result result = blk_editor_do(self->editor, &command, NULL);
    // Undo without a step, or an arrow at the end of the text.
    if (result != BLK_NOTHING_TO_DO) check(result, "do");
}
```

[Memory and limits](memory.md) says what to do with `BLK_LIMIT_REACHED`: the document may have to grow.

## Typing, undo and redo

A letter is `BLK_DO_TYPE` with `BLK_HOW_KEYBOARD`, which is what closes brackets and indents after Enter. Enter is a `\n`
that is typed, and Tab is `BLK_DO_TAB`. A word that is typed is one step of undo.

**In a terminal**, Enter and each line break of a paste come as `\r`. Change each one for a `\n` before you give the text. In a
file of Windows, a `\r` that goes in at the end of a line is taken as half of the `\r\n` that is there, and nothing is written.

With an editor, undo is `BLK_DO_UNDO` and `BLK_DO_REDO`, and not `blk_document_undo`: the editor also gives back the
cursors and selections, if it has the keyboard. Say that with `blk_editor_focus_set`.

## Copy, cut and paste

`blk_editor_copied` says which parts of the text go to the clipboard, and the app reads them. There are three things to know:

- An empty selection copies its line, and its line break is not in the range: the app adds it. A paste of that has
  `BLK_HOW_WHOLE_LINE_TEXT`, and goes over the line of the cursor and not in the middle of it.
- Several selections are several parts, with a line break between each two. If the app remembers them and gives them in
  `texts`, a paste with as many cursors gives one to each. Here there is only one.
- What came from another app has no flag: it is only text.

Cutting is copying, and then `BLK_DO_CUT`.

```c
static void clipboard_copy(app *self) {
    const blk_text *text = blk_document_text(self->document);
    blk_copied parts[8];
    uint32_t count = blk_editor_copied(self->editor, parts, 8);
    if (count > 8) count = 8; // A real app asks again with more room.
    size_t used = 0;
    for (uint32_t at = 0; at < count; at += 1) {
        if (at > 0) self->clipboard[used++] = '\n';
        for (uint64_t from = parts[at].start; from < parts[at].end;) {
            uint64_t copied = 0;
            uint64_t room = parts[at].end - from;
            if (room > sizeof(self->clipboard) - used - 2) exit(EXIT_FAILURE); // Too long here.
            check(blk_text_read(text, from, (uint8_t *)&self->clipboard[used], room, &copied),
                "read");
            used += (size_t)copied;
            from += copied;
        }
        if (parts[at].is_line != 0) self->clipboard[used++] = '\n';
    }
    self->clipboard[used] = '\0';
    self->is_line = count == 1 ? parts[0].is_line : 0;
}

static void clipboard_paste(const app *self) {
    const uint32_t flags = self->is_line != 0 ? BLK_HOW_WHOLE_LINE_TEXT : 0;
    command_do(self, BLK_DO_PASTE, flags, self->clipboard);
}
```

## The mouse

`blk_view_hit_get` says what is under a pixel ([The frame](frame.md)). A click is `BLK_DO_MOVE_TO` there, or
`BLK_DO_CREATE_CURSOR` with Alt down, which leaves the other cursors where they are. A second click is
`BLK_DO_WORD_SELECT` and a third one `BLK_DO_LINE_SELECT`. With Alt they are `BLK_DO_LAST_WORD_SELECT` and
`BLK_DO_LAST_LINE_SELECT`. If Shift is down, they have `BLK_HOW_SELECTING`.

While the button is down, each move of the mouse is for the last cursor: `BLK_DO_LAST_MOVE_TO`, or the two `LAST` ones for
words and lines, with `BLK_HOW_SELECTING`. The commands without `LAST` leave only one cursor. With them, one pixel of
movement after an Alt and a click selects all the text between the two cursors, and the next letter deletes it. How to
select a rectangle is in [Places, views and files](places.md).

**Dragging text.** If the button goes down over what is selected (`blk_editor_selections`), the app does nothing yet. If it goes up
in the same place it was a click, and `BLK_DO_DROP_NOTHING` leaves a cursor there. If the mouse moved, `BLK_DO_DROP` takes the
selection where the button went down, which is its `from`, to `place`. With `BLK_HOW_COPYING` it also stays where it was: it is
for Ctrl, or Alt on a Mac. A text that comes from another app is a `BLK_DO_PASTE`, after `blk_editor_select` at that place.

The wheel asks the view for a scroll. Any place past the end is the end, but the view keeps what was asked and goes there
when more text comes, so an app that adds turns stays inside by itself:

```c
static void mouse_do(const app *self, uint32_t kind, int32_t x, int32_t y) {
    blk_view_hit hit = {.size = sizeof(hit)};
    check(blk_view_hit_get(self->view, x, y, &hit), "ask what is there");
    const blk_editor_command command = {.size = sizeof(command),
        .kind = kind,
        .flags = kind == BLK_DO_LAST_MOVE_TO ? BLK_HOW_SELECTING : 0,
        .place = hit.place,
        .aside = hit.aside};
    check(blk_editor_do(self->editor, &command, NULL), "move there");
}

static void text_drag(const app *self, uint64_t from, uint64_t place, bool is_copying) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_DROP,
        .flags = is_copying ? BLK_HOW_COPYING : 0,
        .place = place,
        .from = from};
    const blk_result result = blk_editor_do(self->editor, &command, NULL);
    // Inside of itself, or where nothing is selected.
    if (result != BLK_NOTHING_TO_DO) check(result, "drop");
}

static void wheel_turn(const app *self, int64_t pixels) {
    blk_view_info info = {.size = sizeof(info)};
    check(blk_view_info_get(self->view, &info), "ask the view");
    const int64_t last = (int64_t)info.height - SCREEN_HEIGHT;
    int64_t top = (int64_t)info.scroll_top + pixels;
    if (top > last) top = last;
    if (top < 0) top = 0;
    check(blk_view_scroll_set(self->view, (uint64_t)top, info.scroll_left), "scroll");
}
```

**A drag that leaves the view.** A command of the mouse does not move the screen, and `blk_view_hit_get` also answers for a row that is under it. So an
app that only sends each move selects lines that nobody sees, and the next key deletes them. While the button is down and the mouse
is out, also if it is still, the app moves the text in each frame, and then selects up to the nearest place that is seen.
In Monaco the text goes as many lines each second as the screen has, and that again for each line of distance, with no less
than 30. From a line and a half on it is one screen more, with no less than 60, and from three on it is seven screens, and that again for
each line, with no less than 200. If the lines do not wrap, it is the same to the sides, in letters. It ends when the button goes up, when
the system takes the mouse away, and when the app shows another document.

```c
// For each frame while the button is down. This one has the first speed, and the least one.
static void drag_frame(const app *self, int32_t x, int32_t y, int64_t milliseconds) {
    const int32_t last = SCREEN_HEIGHT - 1;
    int32_t seen = y;
    if (y < 0) seen = 0;
    if (y > last) seen = last;
    if (seen != y) {
        const int64_t lines_out = (y < 0 ? seen - y : y - seen) / ROW_HEIGHT;
        const int64_t least = (int64_t)30 * ROW_HEIGHT;
        int64_t speed = SCREEN_HEIGHT * (1 + lines_out); // Pixels each second.
        if (speed < least) speed = least;
        wheel_turn(self, (y < 0 ? -speed : speed) * milliseconds / 1000);
    }
    mouse_do(self, BLK_DO_LAST_MOVE_TO, x, seen);
}
```

## Accents and other alphabets

A dead key, or an input method for Japanese or Chinese, writes something that changes until the person accepts it. The
system says the text of now each time, and the app gives it in place of the one from before, whose length is in units of
UTF-16. At the end it is one step of undo.

```c
static void compose(const app *self, const char *text, uint32_t units_before) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_COMPOSE,
        .units_before = units_before,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text)};
    check(blk_editor_do(self->editor, &command, NULL), "compose");
}
```

If something is selected when it starts, its first letters go in with `BLK_DO_TYPE`, which writes over the selection, and
the next ones with `BLK_DO_COMPOSE`.

`units_before` takes away what is before the cursor, whatever it is. Between two texts of the system the app may show another
document, change this one for a server, or move the cursor, and then those units are not of the word. So an app that does any of these
keeps where the word is, as with two anchors (`blk_anchor_add`), and looks before each `BLK_DO_COMPOSE` that the word still ends at the
cursor of the same editor. If not, the word ends where it is, with `BLK_DO_COMPOSE_END`, and what comes next is another one, with
nothing before it.

## All of it

```c
static void app_open(app *self, const char *text) {
    self->document = document_open(text);
    const blk_editor_options options = {
        .size = sizeof(options), .allocator = app_allocator, .document = self->document};
    check(blk_editor_create(&options, &self->editor), "make an editor");
    blk_editor_focus_set(self->editor, 1);
    blk_view_settings settings = {.size = sizeof(settings)};
    check(blk_view_settings_usual(&settings), "ask for the usual settings");
    settings.width = 400;
    settings.height = SCREEN_HEIGHT;
    settings.row_height = ROW_HEIGHT;
    settings.units = 1;
    settings.narrow = 10; // Each letter of ASCII has 10 pixels.
    settings.wide = 20;
    settings.control = 10;
    const blk_view_options view_options = {.size = sizeof(view_options),
        .allocator = app_allocator,
        .editor = self->editor,
        .settings = &settings};
    check(blk_view_create(&view_options, &self->view), "make a view");
}

static void app_close(const app *self) {
    blk_view_destroy(self->view);
    blk_editor_destroy(self->editor);
    check(blk_document_destroy(self->document), "close");
}

static void show(const app *self, const char *what) {
    (void)printf("%s:\n", what);
    text_print(blk_document_text(self->document));
    (void)printf("\n");
}

int main(void) {
    app self = {.document = NULL};
    app_open(&self, "one two\nthree\n");

    // The button goes down before "two", and up after it.
    mouse_do(&self, BLK_DO_MOVE_TO, 40, 10);
    mouse_do(&self, BLK_DO_LAST_MOVE_TO, 70, 10);
    clipboard_copy(&self);
    command_do(&self, BLK_DO_CUT, 0, "");
    command_do(&self, BLK_DO_BOTTOM, 0, "");
    clipboard_paste(&self);
    show(&self, "cut and pasted");

    // Nothing is selected, so the line is copied, and it goes over the one of the cursor.
    mouse_do(&self, BLK_DO_MOVE_TO, 20, 30);
    clipboard_copy(&self);
    clipboard_paste(&self);
    show(&self, "a whole line");

    command_do(&self, BLK_DO_UNDO, 0, "");
    command_do(&self, BLK_DO_UNDO, 0, "");
    command_do(&self, BLK_DO_REDO, 0, "");
    show(&self, "undone twice, and done again");

    // A dead key: the accent, and then the letter with it.
    command_do(&self, BLK_DO_BOTTOM, 0, "");
    command_do(&self, BLK_DO_COMPOSE_START, BLK_HOW_KEYBOARD, "");
    compose(&self, "\xC2\xB4", 0);
    compose(&self, "\xC3\xA9", 1);
    command_do(&self, BLK_DO_COMPOSE_END, BLK_HOW_KEYBOARD, "");
    show(&self, "with an accent");

    // "one" goes to the end of the text: the button goes down in the middle of it.
    mouse_do(&self, BLK_DO_MOVE_TO, 0, 10);
    mouse_do(&self, BLK_DO_LAST_MOVE_TO, 30, 10);
    text_drag(&self, 1, 16, false);
    show(&self, "dragged");

    command_do(&self, BLK_DO_BOTTOM, 0, "");
    for (uint32_t line = 0; line < 10; line += 1) command_do(&self, BLK_DO_TYPE, 0, "\n");
    wheel_turn(&self, 30);
    wheel_turn(&self, 10000);
    wheel_turn(&self, -30);
    blk_view_info info = {.size = sizeof(info)};
    check(blk_view_info_get(self.view, &info), "ask the view");
    (void)printf("%llu pixels, from %llu\n", (unsigned long long)info.height,
        (unsigned long long)info.scroll_top);

    // The button goes down in the last line, and the mouse waits above the view.
    mouse_do(&self, BLK_DO_MOVE_TO, 0, 50);
    for (uint32_t frame = 0; frame < 20; frame += 1) drag_frame(&self, 0, -10, 16);
    check(blk_view_info_get(self.view, &info), "ask the view");
    blk_selection selected;
    (void)blk_editor_selections(self.editor, &selected, 1);
    (void)printf("dragged to %llu, from pixel %llu\n", (unsigned long long)selected.cursor,
        (unsigned long long)info.scroll_top);
    app_close(&self);
    return 0;
}
```

```output
cut and pasted:
one 
three
two
a whole line:
one 
three
three
two
undone twice, and done again:
one 
three
two
with an accent:
one 
three
twoé
dragged:
 
three
twoéone
340 pixels, from 210
dragged to 2, from pixel 30
```

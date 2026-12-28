# Text from right to left

Arabic and Hebrew are written from right to left, and their numbers and the code around them from left to right. A view
puts the letters of each row in the order of Unicode (UAX #9). The app shapes them, with its font, and paints them.

A view does it only if it has memory for it. `bidi_bytes_max` is how long a line may be, in bytes, to be ordered whole, and
a longer one is ordered row by row. Without it nothing changes: every letter goes to the right.

- `direction` of the settings says to which side the lines go. `BLK_DIRECTION_FROM_LEFT` is the one of Monaco, and
  `BLK_DIRECTION_BY_TEXT` looks at the first letter of each line. A decoration may say it for some lines, with
  `BLK_DECORATION_FROM_RIGHT` or `BLK_DECORATION_FROM_LEFT`.
- A line from right to left is against the right side of the screen, before the bar (`bar_width`).
- In a line of code, a token that has some letter from right to left is apart from the others. So `["א", "ב"]` has its
  first text first, as in Monaco.

In a web page the package does most of this: [In a web page](web.md) says how.

## What an app does

A row that has letters from right to left has the flag `BLK_FRAME_ROW_IS_ORDERED`. The others are painted as
[the frame](frame.md) says, and nothing else is needed for them. In one that has it:

1. **Letters**: `blk_view_runs` gives its runs, from the left of the screen. The letters of a run go to one side, and all of
   them are together. Cut the pieces of the row where a run ends, and give each part to what shapes the text (HarfBuzz,
   DirectWrite, Core Text) with the direction of its run: from right to left if `level` is odd. Paint it at the `left` of
   the box that `blk_view_boxes` gives for its bytes: inside of one run there is only one, or none if no letter of the part
   has a width, as the marks of direction. The library does not turn letters around: the text of a part goes to the font as
   it is.
2. **Brackets**: in a run from right to left, `(` is painted as `)`. What shapes the text does it, if it knows the direction.
   An app that paints letters one by one has to.
3. **Selections and decorations**: a range of letters may be in several places. `blk_view_boxes` gives them.
4. **Cursor**: `blk_view_box_get` says where it is. A cursor as wide as a letter goes over the box of the letter, which is
   the one of `blk_view_boxes` for its bytes. `BLK_BOX_IS_FROM_RIGHT` says to which side the text goes there, for an app
   that paints a small flag on its cursor. At the start of a line from right to left it is at the right side of the view, so
   paint it before that side, or leave some pixels with `bar_width`.

The width of a letter is asked alone (`BLK_VIEW_MEASURES_LETTERS`), and in Arabic a letter has other forms beside others.
Give the width that the font has for it alone. If a part is narrower or wider when it is shaped, stretch it to the place
that it has, or leave the blank at its end: the next one has its own place.

`stamp`, the mouse, the arrows and the wrapping need nothing. A click gives a place, and the left arrow goes to the left in a
line from right to left. In a word of the other side it goes back in the text, as in Monaco. With the Vim module, `<Left>`,
`<Right>`, `h` and `l` go to the side that they say too when a person types them, as in Neovim with `'rightleft'`. The keys of
a mapping and of `:normal` go by the text. `blk_view_box.flags` has `BLK_BOX_LINE_FROM_RIGHT` for the line of a place.

The boxes of a suggested edit (`blk_next_edit_show`) are over the letters of these rows too, and in a line from right to left
all of it is a mirror: the arrow points to the left, and what goes beside is at the left. A box of letters goes to one side.
If it is to the left its kind is `BLK_BOX_TEXT_FROM_RIGHT` or `BLK_BOX_TEXT_OLD_FROM_RIGHT`, and the arrow is
`BLK_BOX_ARROW_FROM_RIGHT`. Paint them as a run with an odd level.

```c
#define BLK_UNSTABLE
#include "app.h"

#define UNITS 64

static void runs_paint(blk_view *view, const blk_frame *frame, const blk_frame_row *row) {
    blk_row_run runs[32];
    uint32_t count = 0;
    check(blk_view_runs(view, row->row, 0, runs, 32, &count), "ask for the runs");
    for (uint32_t at = 0; at < count && at < 32; at += 1) {
        const blk_row_run *run = &runs[at];
        (void)printf("%s from %llu to %llu: '%.*s'\n", run->level % 2 == 1 ? "left" : "right",
            (unsigned long long)(run->left / UNITS), (unsigned long long)(run->right / UNITS),
            (int)(run->range.end - run->range.start),
            (const char *)&frame->text[row->text + run->range.start]);
    }
}

static void selections_paint(blk_view *view, const blk_frame *frame) {
    for (uint32_t at = 0; at < frame->selections_count; at += 1) {
        const blk_frame_selection *part = &frame->selections[at];
        blk_row_box boxes[32];
        uint32_t count = 0;
        const uint32_t row = frame->rows[part->row].row;
        check(blk_view_boxes(view, row, part->range, boxes, 32, &count), "ask for the boxes");
        for (uint32_t box = 0; box < count && box < 32; box += 1) {
            (void)printf("selected from %llu to %llu\n",
                (unsigned long long)(boxes[box].left / UNITS),
                (unsigned long long)(boxes[box].right / UNITS));
        }
    }
}

int main(void) {
    blk_document *document = document_open("say שלום (3) now");
    const blk_editor_options editor_options = {.size = sizeof(editor_options),
        .allocator = app_allocator,
        .document = document};
    blk_editor *editor = NULL;
    check(blk_editor_create(&editor_options, &editor), "make an editor");
    blk_view_settings settings = {.size = sizeof(settings)};
    check(blk_view_settings_usual(&settings), "ask for the usual settings");
    settings.width = 400;
    settings.height = 200;
    settings.row_height = 20;
    settings.units = UNITS;
    settings.narrow = 10 * UNITS;
    settings.wide = 20 * UNITS;
    settings.control = 10 * UNITS;
    settings.direction = BLK_DIRECTION_BY_TEXT;
    const blk_view_options options = {.size = sizeof(options),
        .allocator = app_allocator,
        .editor = editor,
        .settings = &settings,
        .bidi_bytes_max = 10000};
    blk_view *view = NULL;
    check(blk_view_create(&options, &view), "make a view");

    // `y`, the blank and the first two letters of the word: 2 bytes each one.
    const blk_selection some = {.anchor = 2, .cursor = 8};
    check(blk_editor_select(editor, &some, 1, NULL), "select");
    blk_frame frame = {.size = sizeof(frame)};
    check(blk_view_frame(view, &frame), "make a frame");
    if ((frame.rows[0].flags & BLK_FRAME_ROW_IS_ORDERED) != 0) {
        runs_paint(view, &frame, &frame.rows[0]);
    }
    selections_paint(view, &frame);
    blk_view_box box = {.size = sizeof(box)};
    check(blk_view_box_get(view, some.cursor, 0, &box), "ask where the cursor is");
    (void)printf("cursor at %llu\n", (unsigned long long)box.left);

    blk_view_destroy(view);
    blk_editor_destroy(editor);
    check(blk_document_destroy(document), "close");
    return 0;
}
```

```output
right from 0 to 40: 'say '
left from 40 to 50: ')'
right from 50 to 60: '3'
left from 60 to 120: 'שלום ('
right from 120 to 160: ' now'
selected from 20 to 40
selected from 100 to 120
cursor at 100
```

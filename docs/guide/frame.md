# The frame

A view turns a document into rows: it wraps, folds, scrolls and follows the cursor. `blk_view_frame` gives what is on the
screen, and the app paints it. The library knows no font, no colour and no window.

## Pixels and units

Heights, widths of the screen and scrolls are in pixels. What is narrower than a pixel is in **units**: `units` says how
many are in a pixel, and `narrow` how many a letter of ASCII takes. A letter of 8.4 pixels is 84 units with ten in each
pixel. Take 64 units, or 256, and round.

By default each letter is `narrow` or `wide`, as in a font where all the letters are the same. For any other font, the
view asks for the width of each letter that it does not know, once, with `BLK_VIEW_MEASURES_LETTERS`:

```c
#define BLK_UNSTABLE
#include "app.h"

#define UNITS 64

// What the font of the app says. Here, a letter of ASCII has 8 pixels, and any other one 10.
static uint32_t font_measure(const uint8_t *letter, uint32_t bytes) {
    return letter[0] < 0x80 && bytes == 1 ? 8 * UNITS : 10 * UNITS;
}

static void widths_give(blk_view *view) {
    blk_letter_width letters[64];
    uint32_t count = blk_view_widths_missing(view, letters, 64);
    if (count > 64) count = 64; // The next turn has the others.
    for (uint32_t at = 0; at < count; at += 1) {
        letters[at].width = font_measure(letters[at].text, letters[at].text_bytes);
    }
    check(blk_view_widths_set(view, letters, count), "give widths");
}

static blk_frame frame_make(blk_view *view) {
    blk_frame frame = {.size = sizeof(frame)};
    bool has_cleared = false;
    for (;;) {
        const blk_result result = blk_view_frame(view, &frame);
        if (result == BLK_NEEDS_WIDTHS) {
            widths_give(view);
        } else if (result == BLK_OK && frame.widths_left_out > 0 && !has_cleared) {
            blk_view_widths_clear(view); // Only the letters of the screen come back.
            has_cleared = true;
        } else {
            check(result, "make a frame");
            return frame;
        }
    }
}
```

Any call of a view, and a command of its editor that moves by rows, may answer `BLK_NEEDS_WIDTHS`: the app gives them and
asks again. Only a frame has `widths_left_out`. A view keeps the width of `letters_max` letters, 16,384 if the app does not
say it, and one that comes later has the usual width until the app forgets the others. The frame that comes after it shows again
what the first one had to show, as the cursor of a command, which with other widths may be in another row.

## Painting it

A frame is a few lists, and the parts of each row say where they are in them. Paint in this order:

1. `decorations` of each row, the ones that are first at the start: the back of a match, a wave under an error.
2. `selections`: the part of each one that is in a row, from a byte to another one.
3. `pieces`: letters in a row with one colour. `token` is its type, as `keyword.c` (`blk_document_colours_type`), and a
   theme looks for the longest start of it that it knows. `looks` are numbers of the app, from its decorations.
4. `zones`: the room between two lines for something of the app.
5. `cursors`.

What each of them has is bytes of the row. `blk_view_letters` says where each letter of the row is, with its tabs, so an
app never adds up widths:

```c
// Where a byte of a row is, in pixels from the left of the screen.
static double x_of(blk_view *view, const blk_frame *frame, const blk_frame_row *row, uint32_t at) {
    blk_row_letter letters[128];
    uint32_t count = 0;
    check(blk_view_letters(view, row->row, 0, letters, 128, &count), "ask for the letters");
    if (count > 128) count = 128; // An app with longer rows asks for the rest.
    uint64_t units = row->width;
    for (uint32_t one = count; one > 0; one -= 1) {
        if (letters[one - 1].range.start >= at) units = letters[one - 1].left;
    }
    return (double)units / UNITS - frame->scroll_left;
}

static void frame_paint(blk_view *view, const blk_frame *frame) {
    for (uint32_t at = 0; at < frame->rows_count; at += 1) {
        const blk_frame_row *row = &frame->rows[at];
        const uint64_t y = row->top - frame->scroll_top;
        (void)printf("y %llu, line %u:", (unsigned long long)y, row->line + 1);
        for (uint32_t one = 0; one < row->pieces_count; one += 1) {
            const blk_row_piece *piece = &frame->pieces[row->pieces + one];
            (void)printf(" '%.*s' at %.1f", (int)(piece->range.end - piece->range.start),
                (const char *)&frame->text[row->text + piece->range.start],
                x_of(view, frame, row, piece->range.start));
        }
        (void)printf("\n");
    }
    for (uint32_t at = 0; at < frame->selections_count; at += 1) {
        const blk_frame_selection *part = &frame->selections[at];
        const blk_frame_row *row = &frame->rows[part->row];
        (void)printf("selected in line %u from %.1f to %.1f\n", row->line + 1,
            x_of(view, frame, row, part->range.start), x_of(view, frame, row, part->range.end));
    }
    for (uint32_t at = 0; at < frame->cursors_count; at += 1) {
        const blk_frame_cursor *cursor = &frame->cursors[at];
        const blk_frame_row *row = &frame->rows[cursor->row];
        (void)printf("cursor in line %u at %.1f\n", row->line + 1,
            x_of(view, frame, row, cursor->at));
    }
}
```

With Arabic or Hebrew a row goes to both sides, and [Text from right to left](direction.md) says what changes.

## The mouse, and painting less

- `blk_view_hit_get` says what is under a pixel: its `place` and its `aside` go as they are in the command, as
  `BLK_DO_MOVE_TO` for a click.
- `stamp` of a row is another number only if something that is painted in it changed. An app that keeps the rows painted
  only paints the others again. Its `top` may change without it: that is scrolling.
- `is_late` says that some colours are not there yet, because the lines before are still being read. Paint it, and ask for
  the next frame. It is only of the lines on the screen: a bracket may have its pair below, where a quote that was just
  deleted changed the colours too. So an app also goes on with [the work between two frames](code.md) until it ends, and then
  asks for one more.
- When nobody writes, `blk_view_step` measures lines that nobody saw. Until it answers 1, the height of all the text is a
  guess, and only the bar at the side notices.
- All that a frame points to is good until the next one, also if the text changes.

```c
int main(void) {
    blk_document *document = document_open("one\n\tdos a\xC3\xB1os\n");
    const blk_editor_options editor_options = {.size = sizeof(editor_options),
        .allocator = app_allocator,
        .document = document};
    blk_editor *editor = NULL;
    check(blk_editor_create(&editor_options, &editor), "make an editor");
    blk_view_options options = {
        .size = sizeof(options), .allocator = app_allocator, .editor = editor};
    blk_view_settings settings = {.size = sizeof(settings)};
    options.settings = &settings;
    check(blk_view_settings_usual(&settings), "ask for the usual settings");
    settings.flags |= BLK_VIEW_MEASURES_LETTERS;
    settings.width = 400;
    settings.height = 200;
    settings.row_height = 20;
    settings.units = UNITS;
    settings.narrow = 8 * UNITS;
    settings.wide = 16 * UNITS;
    settings.control = 8 * UNITS;
    blk_view *view = NULL;
    check(blk_view_create(&options, &view), "make a view");

    // A click over the second line, and the word there.
    blk_view_hit hit = {.size = sizeof(hit)};
    (void)frame_make(view); // With the widths of what is on the screen.
    check(blk_view_hit_get(view, 70, 30, &hit), "ask what is there");
    const blk_editor_command word = {.size = sizeof(word),
        .kind = BLK_DO_WORD_SELECT,
        .place = hit.place,
        .aside = hit.aside};
    check(blk_editor_do(editor, &word, NULL), "select a word");
    const blk_frame frame = frame_make(view);
    frame_paint(view, &frame);

    blk_view_destroy(view);
    blk_editor_destroy(editor);
    check(blk_document_destroy(document), "close");
    return 0;
}
```

```output
y 0, line 1: 'one' at 0.0
y 20, line 2: '	dos años' at 0.0
y 40, line 3:
selected in line 2 from 64.0 to 98.0
cursor in line 2 at 98.0
```

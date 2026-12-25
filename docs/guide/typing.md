# While somebody types

Five things that an editor shows by itself: the arguments of a function, the text that a source suggests, an edit that it
suggests somewhere else, the other places of a word, and the lines that a formatter puts right. Each one is an object over an editor. **None of them asks anybody and
none has a clock**: after each command the app looks at their state, asks its source if there is a request, and gives the
answer. An answer that comes late is `BLK_NOTHING_TO_DO`, and the app forgets it.

The answers of this page are written by hand. With a language server they come from its messages
([Proposals and language servers](servers.md)).

```c
#define BLK_UNSTABLE
#include "app.h"

#include <stdbool.h>

static blk_piece piece_of(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static void editor_run(blk_editor *editor, uint32_t kind, const char *typed) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = kind,
        .flags = kind == BLK_DO_TYPE ? BLK_HOW_KEYBOARD : 0,
        .text = (const uint8_t *)typed,
        .text_bytes = strlen(typed)};
    check(blk_editor_do(editor, &command, NULL), "run a command");
}
```

## The arguments of a function

A letter of the server opens them, as `(`, and others only ask again, as `)`. The app keeps the texts and paints them. Here
is only how many there are, which one is seen, and when to ask:

```c
static void signatures_look(blk_signatures *signatures) {
    blk_signatures_state state = {.size = sizeof(state)};
    check(blk_signatures_state_get(signatures, &state), "look at the signatures");
    if (state.is_waiting != 0) {
        blk_signatures_tick(signatures); // An app waits 120 ms first, and again if `turn` changes.
        check(blk_signatures_state_get(signatures, &state), "look at them again");
    }
    if (state.request != 0) {
        (void)printf("asked at line %u, unit %u\n", state.line, state.unit);
        check(blk_signatures_answer(signatures, state.request, 2, 0), "say that there are two");
        check(blk_signatures_state_get(signatures, &state), "look at what is seen");
    }
    (void)printf("signatures: %u\n", state.count);
}
```

- The place of a request is as LSP wants it, in lines and in units of UTF-16.
- Up and down are `blk_signatures_select`, and Escape is `blk_signatures_cancel`.
- An answer with none closes them, and so does an error of the source.

## A suggestion inside of the text

The app asks its sources when the text or the cursor changes, after a delay, and gives all the answers together. The state
says which letters to paint, and where. Nothing of it is in the document until somebody accepts it:

```c
static void suggestion_print(blk_suggestions *suggestions) {
    blk_suggestions_state state = {.size = sizeof(state)};
    check(blk_suggestions_state_get(suggestions, 0, &state), "look at the suggestion");
    for (uint32_t at = 0; at < state.parts_count; at += 1) {
        const blk_ghost_part *part = &state.parts[at];
        (void)printf("suggested at byte %llu: '%.*s'\n", (unsigned long long)part->place,
            (int)part->text.text_bytes, (const char *)part->text.text);
    }
    if (state.parts_count == 0) (void)printf("nothing is suggested\n");
}
```

- It follows what is typed: with the same letters less of it is left, and with others it goes away.
- `blk_suggestions_accept` takes all of it, a word or a line. All of it clears the list.
- While a list of proposals is open, `blk_suggestions_behind` says what its proposal would write. Then only a suggestion that
  goes on from there is seen.

## An edit somewhere else

`blk_next_edit` has one edit, anywhere in the text. Its editor needs a view, and it needs `boxes_max`. After each frame, the
app asks what to paint over it:

```c
static const char *const ways[] = {"nothing", "letters in a row", "more rows", "what goes out",
    "words", "lines", "both sides", "a mark", "a place", "a label"};

static void next_edit_paint(blk_next_edit *next_edit) {
    blk_next_edit_shown shown = {.size = sizeof(shown)};
    const blk_result result = blk_next_edit_show(next_edit, 0, &shown);
    if (result == BLK_NEEDS_WIDTHS) return; // As with a frame: measure the letters, and ask again.
    check(result, "ask what to paint");
    (void)printf("%s in line %u, %s\n", ways[shown.way], shown.line,
        shown.side == BLK_SIDE_SEEN ? "on the screen" : "out of the screen");
    for (uint32_t at = 0; at < shown.boxes_count; at += 1) {
        const blk_next_edit_box *box = &shown.boxes[at];
        if (box->kind != BLK_BOX_TEXT) continue; // The others are backgrounds and borders.
        (void)printf("  '%.*s' at %u, %llu\n", (int)box->text_bytes,
            (const char *)&shown.text[box->text], box->left, (unsigned long long)box->top);
    }
}
```

- The boxes come in the order in which they are painted, in pixels from the start of everything, as `blk_view_box`. Each
  kind has a colour of the app, and `BLK_BOX_NEW` and `BLK_BOX_FAR` hide what is under them. The letters have colours of the
  language, in `colours`. In a view with `bidi_bytes_max` there are three kinds more, for
  [letters from right to left](direction.md).
- With `room_height`, the app adds a zone after `room_line`, so that the new lines cover nothing. With `room_width`, a hint
  at `room_place`. When the answer has no room any more, it takes them out.
- If the edit is out of the screen, a small window beside the cursor shows it (`BLK_BOX_FAR`), and `side` is where the arrow
  of the margin points.

Tab has two uses, and the core says which one it is now. If it is none, it goes to the editor. Escape is
`blk_next_edit_reject`:

```c
static bool next_edit_tab(blk_next_edit *next_edit) {
    const uint32_t key = blk_next_edit_key(next_edit);
    if (key == BLK_KEY_JUMP) check(blk_next_edit_jump(next_edit), "go to it");
    if (key == BLK_KEY_ACCEPT) check(blk_next_edit_accept(next_edit, NULL), "accept it");
    return key != BLK_KEY_NONE;
}
```

A source learns from what happens with what it suggests. The app knows that one was shown because `is_first` is 1, and asks
how the others ended:

```c
static void next_edit_tell(blk_next_edit *next_edit) {
    static const char *const endings[] = {"ignored", "accepted", "rejected"};
    blk_next_edit_end end = {.size = sizeof(end)};
    while (blk_next_edit_end_get(next_edit, &end) == BLK_OK) {
        (void)printf("%u was %s\n", end.id, endings[end.ending]);
    }
}
```

`blk_next_edit_set` is enough for an edit. `blk_next_edit_offer` also says that it is a rename, that it is only a place to go
to, that it is told in another place (`label`), or that the person asked for it. If the cursor goes to a line in a fold,
`blk_folds_reveal` opens it, as after any other move.

## The other places of a word

`blk_echoes` marks them. No call looks at all of the text: `blk_echoes_step` goes on for as many steps as the app gives it,
between two frames, and answers 1 at the end. `blk_view_echoes_set` gives them to a view, which paints them and puts them in
its ruler.

```c
static void echoes_print(blk_echoes *echoes, const blk_text *text) {
    while (blk_echoes_step(echoes, 10000) == 0) {} // An app draws a frame in between.
    blk_echo found[8];
    const uint32_t count = blk_echoes_find(echoes, 0, blk_text_end(text).byte, found, 8);
    (void)printf("places:");
    for (uint32_t at = 0; at < count && at < 8; at += 1) {
        (void)printf(" %llu", (unsigned long long)found[at].range.start);
    }
    (void)printf("\n");
}
```

An app has two objects: one for what is selected (`blk_echoes_of_selection`, after each command) and one for the word at the
cursor (`blk_echoes_of_word`, some time after it moves). With a server, `blk_echoes_give` takes the ones that it answers,
which know the difference between reading and writing.

## A formatter

It is asked after a letter of the server, after pasting, or by hand. The answer is a step of undo of its own, and the cursor
stays where it was:

```c
static void formatting_look(blk_formatting *formatting, const blk_edit *edits, uint32_t count) {
    blk_formatting_state state = {.size = sizeof(state)};
    check(blk_formatting_state_get(formatting, &state), "look at the formatter");
    if (state.request == 0) return;
    (void)printf("format bytes %llu to %llu\n", (unsigned long long)state.start,
        (unsigned long long)state.end);
    blk_editor_answer answer = {.size = sizeof(answer)};
    const blk_result result =
        blk_formatting_answer(formatting, state.request, edits, count, &answer);
    if (result != BLK_NOTHING_TO_DO) check(result, "format"); // It came late: nothing to do.
}
```

If a formatter answers with the whole text again, make its edits smaller first ([What changed](diff.md)). Before saving, ask
with `blk_formatting_ask`, and save when it was answered or when it took too long.

## All together

```c
int main(void) {
    blk_document *document = document_open("total=1;\ntotal = 2;\n");
    const blk_editor_options options = {.size = sizeof(options),
        .allocator = app_allocator,
        .document = document};
    blk_editor *editor = NULL;
    check(blk_editor_create(&options, &editor), "make an editor");

    const blk_echoes_options echoes_options = {
        .size = sizeof(echoes_options), .allocator = app_allocator};
    blk_echoes *echoes = NULL;
    check(blk_echoes_create(&echoes_options, &echoes), "make the marks");
    check(blk_echoes_open(echoes, editor), "follow the editor");
    check(blk_echoes_of_word(echoes), "mark the word at the cursor");
    echoes_print(echoes, blk_document_text(document));

    const blk_formatting_options formatting_options = {
        .size = sizeof(formatting_options), .allocator = app_allocator, .editor = editor};
    blk_formatting *formatting = NULL;
    check(blk_formatting_create(&formatting_options, &formatting), "make the formatter");
    check(blk_formatting_ask(formatting, NULL), "ask for all of the text");
    const blk_edit spaces[] = {
        {.start = 5, .end = 6, .text = (const uint8_t *)" = ", .text_bytes = 3}};
    formatting_look(formatting, spaces, 1);
    text_print(blk_document_text(document));

    const blk_signatures_options signatures_options = {.size = sizeof(signatures_options),
        .flags = BLK_SIGNATURES_AUTOMATIC,
        .allocator = app_allocator,
        .editor = editor};
    blk_signatures *signatures = NULL;
    check(blk_signatures_create(&signatures_options, &signatures), "make the signatures");
    check(blk_signatures_letters_set(signatures, piece_of("("), piece_of(")")), "say its letters");
    editor_run(editor, BLK_DO_BOTTOM, "");
    editor_run(editor, BLK_DO_TYPE, "print(");
    signatures_look(signatures);
    blk_signatures_cancel(signatures);

    const blk_suggestions_options suggestions_options = {.size = sizeof(suggestions_options),
        .mode = BLK_SUGGESTIONS_SUBWORD_SMART,
        .allocator = app_allocator,
        .editor = editor};
    blk_suggestions *suggestions = NULL;
    check(blk_suggestions_create(&suggestions_options, &suggestions), "make the suggestions");
    const uint64_t end = blk_text_end(blk_document_text(document)).byte;
    const blk_suggestion one = {.start = end, .end = end, .text = piece_of("total + 1);"), .id = 1};
    check(blk_suggestions_set(suggestions, &one, 1, 0), "give the answer of a source");
    suggestion_print(suggestions);
    editor_run(editor, BLK_DO_TYPE, "to");
    suggestion_print(suggestions);
    check(blk_suggestions_accept(suggestions, BLK_SUGGESTIONS_ALL, NULL, 0, NULL), "accept it");
    suggestion_print(suggestions);
    text_print(blk_document_text(document));
    (void)printf("\n");

    blk_view_settings settings = {.size = sizeof(settings)};
    check(blk_view_settings_usual(&settings), "ask for the usual settings");
    settings.width = 400;
    settings.height = 200;
    settings.row_height = 20;
    settings.units = 1;
    settings.narrow = 8;
    settings.wide = 16;
    settings.control = 8;
    const blk_view_options view_options = {.size = sizeof(view_options),
        .allocator = app_allocator,
        .editor = editor,
        .settings = &settings};
    blk_view *view = NULL;
    check(blk_view_create(&view_options, &view), "make a view");
    const blk_next_edit_options next_options = {.size = sizeof(next_options),
        .allocator = app_allocator,
        .editor = editor,
        .boxes_max = 1024};
    blk_next_edit *next_edit = NULL;
    check(blk_next_edit_create(&next_options, &next_edit), "make the next edit");
    const blk_suggestion sum = {.start = 0, .end = 5, .text = piece_of("sum"), .id = 7};
    check(blk_next_edit_set(next_edit, &sum), "give the answer of a source");
    next_edit_paint(next_edit);
    while (next_edit_tab(next_edit)) (void)printf("Tab\n");
    next_edit_tell(next_edit);
    text_print(blk_document_text(document));
    (void)printf("\n");

    blk_next_edit_destroy(next_edit);
    blk_view_destroy(view);
    blk_suggestions_destroy(suggestions);
    blk_signatures_destroy(signatures);
    blk_formatting_destroy(formatting);
    blk_echoes_destroy(echoes);
    blk_editor_destroy(editor);
    check(blk_document_destroy(document), "close");
    return 0;
}
```

```output
places: 0 9
format bytes 0 to 20
total = 1;
total = 2;
asked at line 2, unit 6
signatures: 2
suggested at byte 28: 'total + 1);'
suggested at byte 30: 'tal + 1);'
nothing is suggested
total = 1;
total = 2;
print(total + 1);
words in line 0, on the screen
  'sum' at 24, 24
Tab
Tab
7 was accepted
sum = 1;
total = 2;
print(total + 1);
```

All of these objects are destroyed before their editor.

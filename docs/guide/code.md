# Colours, brackets and folds

A document of code has more than its text: its **colours**, its **brackets**, how its lines are **indented**, and its
**folds**. Each one is an object that the app makes, or not. The first three are of the document, so all its editors share
them, and the folds are of one editor.

| Object | Needs | Who uses it |
| --- | --- | --- |
| `blk_document_colours` | The languages | The frames, and the commands that have to know whether they are in a string or in a comment |
| `blk_document_brackets` | The colours, or only the languages | The pair of the cursor, the colours of the pairs, and what Enter and a bracket do |
| `blk_document_indents` | Nothing | The guides and the folds |
| `blk_folds` | An editor with the indentation | The arrows, the lines that are hidden, and the ones that stay at the top |

This page names its language, TypeScript. For a file that a person opens, `blk_grammars_of_file` gives the grammars that it
needs by its name and its first line, before any is loaded. The first one is its own, so its language is the number 0.

The **indentation of the file** is of the settings of the editor, so an app asks for it after it makes the document and
before the editor. `blk_text_guess_indentation` looks at the lines: the app gives what it uses for a new file, and gets the
size of a tab, and in `inserts_spaces` whether the file has spaces. That is `tab_size`, and `BLK_SETTING_TABS` if it is 0. A
file without any indentation yet says nothing, so the app starts from tabs for the languages that need them, as a Makefile, or Go.

An app opens them in that order, and destroys them in the other one:

```c
#define BLK_UNSTABLE
#include "app.h"

#include <blinky_grammars.h>

#include <stdbool.h>

typedef struct code {
    blk_languages *languages;
    blk_document *document;
    blk_document_colours *colours;
    blk_document_brackets *brackets;
    blk_document_indents *indents;
    blk_editor *editor;
    blk_view *view;
    blk_folds *folds;
} code;

static void document_code_open(code *self) {
    const blk_grammar *grammars[] = {blk_grammar_typescript()};
    check(blk_languages_create(&app_allocator, grammars, 1, &self->languages), "languages");
    // An app with more languages looks for the one of a file: `blk_language_find`.
    const uint32_t language = 0;
    const blk_document_colours_options colours = {.size = sizeof(colours),
        .language = language,
        .allocator = app_allocator,
        .languages = self->languages,
        .document = self->document};
    check(blk_document_colours_create(&colours, &self->colours), "colours");
    const blk_document_brackets_options brackets = {.size = sizeof(brackets),
        .allocator = app_allocator,
        .colours = self->colours,
        .document = self->document};
    check(blk_document_brackets_create(&brackets, &self->brackets), "brackets");
    const blk_document_indents_options indents = {.size = sizeof(indents),
        .language = language,
        .allocator = app_allocator,
        .document = self->document,
        .languages = self->languages};
    check(blk_document_indents_create(&indents, &self->indents), "indentation");
}

static void editor_code_open(code *self) {
    const blk_editor_options options = {.size = sizeof(options),
        .allocator = app_allocator,
        .document = self->document};
    check(blk_editor_create(&options, &self->editor), "an editor");
    check(blk_editor_language_set(self->editor, self->languages, 0), "its language");
    check(blk_editor_colours_set(self->editor, self->colours), "its colours");
    check(blk_editor_brackets_set(self->editor, self->brackets), "its brackets");
    check(blk_editor_indents_set(self->editor, self->indents), "its indentation");
    blk_view_options view = {
        .size = sizeof(view), .allocator = app_allocator, .editor = self->editor};
    blk_view_settings settings = {.size = sizeof(settings)};
    view.settings = &settings;
    check(blk_view_settings_usual(&settings), "the usual settings");
    settings.width = 640;
    settings.height = 400;
    settings.row_height = 20;
    settings.narrow = 8; // One unit in each pixel.
    settings.wide = 16;
    settings.control = 8;
    check(blk_view_create(&view, &self->view), "a view");
    const blk_folds_options folds = {
        .size = sizeof(folds), .allocator = app_allocator, .editor = self->editor};
    check(blk_folds_create(&folds, &self->folds), "folds");
}
```

## The work between two frames

None of them reads a long file at once. Each one has a call that does a part, and says whether there is more. An app calls
them after an edit, and while nobody touches it until all of them end. This one is enough for both:

```c
// True if there is nothing left to do.
static bool code_step(code *self) {
    const bool has_colours = blk_document_colours_run(self->colours, 200) == 1;
    const bool has_brackets = blk_document_brackets_run(self->brackets, 1000) == 1;
    const bool has_indents = blk_document_indents_run(self->indents, 4000) == 1;
    uint32_t folds = BLK_FOLDS_DONE;
    check(blk_folds_step(self->folds, &folds), "look for folds");
    return has_colours && has_brackets && has_indents && folds == BLK_FOLDS_DONE;
}
```

- How long a line takes to colour depends on its language. An app that draws looks at its clock between two calls, and not
  at a number of lines.
- An edit moves the colours, the pairs and the folds that there are, so what is painted before the next step is nearly right.
- A command that needs the colours of its line makes them by itself, up to `command_lines`. Past that it answers
  `BLK_NEEDS_TOKENS`, and `line_needed` of the answer says up to where. The next part is about that.
- With `BLK_FOLDS_NEEDS_RANGES` the app gives the ranges, as the ones of a language server: `blk_folds_give`.
- They have room for the lines that the document may have, and `blk_document_reserve` gives them more with it. An app does
  nothing else ([Memory and limits](memory.md)).

## A command that waits for something

A command may need colours that are not there yet, widths of letters, or room for the text. `blk_editor_command_next` looks
at its answer, changes the command to what is left of it, and says what the app does before running it again. So the loop
of every app is this one:

```c
static blk_result command_run(code *self, blk_editor_command command) {
    for (;;) {
        blk_editor_answer answer = {.size = sizeof(answer)};
        const blk_result result = blk_editor_do(self->editor, &command, &answer);
        const uint32_t next = blk_editor_command_next(&command, result, &answer);
        if (next == BLK_NEXT_COLOURS) {
            // A key waits for so many lines and no more. Without them, a quote may not close.
            const uint32_t is_done = blk_document_colours_run(self->colours, 2000);
            if (is_done == 0) command.flags |= BLK_HOW_WITHOUT_TOKENS;
        } else if (next == BLK_NEXT_ROOM) {
            // `room_make` is in `app.h`: twice as much, or only that. Without it, nothing changed.
            if (!room_make(self->document, answer.missing_bytes)) return result;
        } else {
            return result; // `BLK_NEXT_WIDTHS` is only for a view with `BLK_VIEW_MEASURES_LETTERS`.
        }
    }
}
```

What is left may be less than the whole: the letters of a text that went in are not typed again, and a paste that waits in
the middle goes on with `BLK_DO_SEQUENCE_CONTINUE`.

## Asking and folding

```c
static void pair_print(code *self, uint64_t place) {
    blk_bracket_pair pair;
    const blk_result found = blk_document_brackets_pair(
        self->brackets, BLK_BRACKET_ENCLOSING, place, &pair);
    if (found == BLK_NOTHING_TO_DO) {
        (void)printf("no pair around %llu\n", (unsigned long long)place);
        return;
    }
    check(found, "look for a pair");
    (void)printf("around %llu: from %llu to %llu, inside of %u\n", (unsigned long long)place,
        (unsigned long long)pair.open.start, (unsigned long long)pair.close.end, pair.level);
}

static void folds_print(code *self) {
    blk_folds_info info = {.size = sizeof(info)};
    check(blk_folds_info_get(self->folds, &info), "ask for the folds");
    for (uint32_t at = 0; at < info.count; at += 1) {
        blk_fold fold;
        check(blk_folds_get(self->folds, at, &fold), "ask for a fold");
        (void)printf("lines %u to %u%s\n", fold.start_line + 1, fold.end_line + 1,
            fold.is_collapsed == 1 ? ", folded" : "");
    }
}

static void lines_print(code *self) {
    blk_frame frame = {.size = sizeof(frame)};
    check(blk_view_frame(self->view, &frame), "make a frame");
    (void)printf("on the screen:");
    for (uint32_t at = 0; at < frame.rows_count; at += 1) {
        (void)printf(" %u", frame.rows[at].line + 1);
    }
    (void)printf("\n");
}

int main(void) {
    code self = {.document = document_open("function add(a, b) {\n"
                                           "  if (a > 0) {\n"
                                           "    return \")\" + a;\n"
                                           "  }\n"
                                           "  return b;\n"
                                           "}\n")};
    document_code_open(&self);
    editor_code_open(&self);
    while (!code_step(&self)) continue;

    pair_print(&self, 46); // The bracket in the string is not one.
    pair_print(&self, 0);
    const uint32_t line = 1;
    const blk_folds_command fold = {.size = sizeof(fold),
        .kind = BLK_FOLDS_DO_FOLD,
        .lines_count = 1,
        .lines = &line};
    check(blk_folds_do(self.folds, &fold), "fold");
    folds_print(&self);
    lines_print(&self);
    const blk_editor_command type = {.size = sizeof(type),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = (const uint8_t *)"// ",
        .text_bytes = 3};
    check(command_run(&self, type), "type");

    blk_folds_destroy(self.folds);
    blk_view_destroy(self.view);
    blk_editor_destroy(self.editor);
    blk_document_indents_destroy(self.indents);
    blk_document_brackets_destroy(self.brackets);
    blk_document_colours_destroy(self.colours);
    blk_languages_destroy(self.languages);
    check(blk_document_destroy(self.document), "close");
    return 0;
}
```

```output
around 46: from 34 to 59, inside of 1
no pair around 0
lines 1 to 5
lines 2 to 3, folded
on the screen: 1 2 4 5 6 7
```

## Painting them

- **Pairs by colour, and the pair beside the cursor:** `blk_view_brackets_set` with the looks of the app. They come in the
  `looks` of each piece and in the decorations of the frame, as any other one ([Marks and decorations](marks.md)).
- **Guides:** `blk_view_guides`, after the frame, gives the lines that go down and across, with their level for the colour.
- **Arrows:** `blk_folds_at_line` gives the fold that starts in the line of a row, or `BLK_NOTHING_TO_DO`, also between an
  edit and the next `blk_folds_step`. For a click there is `blk_folds_press_do`.
- **Lines that stay at the top:** `blk_sticky_frame` is a small frame that goes over the other one, with the first lines of
  the folds that the screen is in. Each row has its `height`, as the ones of the view: `blk_view_tall_add` is for both.

An app keeps the folds of a file from one day to the next with `blk_folds_save` and `blk_folds_restore`: a fold comes back
only if its lines are still the same.

## Finer colours, with tree-sitter

The colours of this page know words and signs, as the ones of Monaco do: they do not say whether a name is a function or a
type. A language server says it ([servers.md](servers.md)). For small files without one there is another library,
`blinky_treesitter`, for C, C++, Go, JavaScript, JSON, Python, Rust, TypeScript and Zig. What it finds goes over these colours,
through a `blk_given`, and its header is `include/blinky_treesitter.h`.

It is not in what `cmake --install` leaves nor in the package for Zig: an app gets it with this repository inside of its own
and `BLK_TREE_SITTER` on, and [its page of design](../budgets/tree-sitter.md) says how to link it and what it costs.

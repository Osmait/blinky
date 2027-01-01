# Getting started

Blinky is a library in C. With CMake, put this repository inside of yours, or install it and look for it. To build it alone and
install it, give `-D BLK_DEVELOPER=OFF`, which leaves out its tests and its tools: they are most of what there is to compile.

```cmake
add_subdirectory(blinky) # Or: find_package(blinky 0.8 REQUIRED CONFIG)
target_link_libraries(app PRIVATE blinky::blinky blinky::blinky_grammars)
```

`blinky_grammars` has the colours of 95 languages, and an app that wants none leaves it out. An app without CMake compiles
the files of `src/` with its own, with `include/` and `src/` in its path, and one file of `grammars/` for each language. Two
things need care there:

- Files of different folders have the same name, as `src/api/document.c` and `src/text/document.c`. So each object keeps its
  folder, or one is written over the other.
- `src/features/diff_table.c`, `src/features/diff_join.c`, `src/language/tints.c`, `src/language/tint_forms.c` and
  `src/language/tint_write.c` need `-ffp-contract=off`, and on x86 of 32 bits `-msse2 -mfpmath=sse` too. Without it the last
  bit of a number may be another one, and so may a difference of two texts or a colour.

`build.zig` is a package for Zig. An app imports one of its modules: `blinky`, with what is stable, or `blinky_all`, with all
the headers together. With two of them, the document of one is another type for the other.

From another language, the target `blinky_shared` of CMake is one library that a program loads while it runs, as Python does with
`ctypes`. `blk_layout_json` gives the size of each struct of `blinky.h` and the place of each field, so that nobody copies them by
hand; the ones of the modules are only in their headers. Some languages have a package already: JavaScript, `@osmait/blinky`
([An editor in a page](page.md)), Rust ([In Rust](rust.md)), Swift ([In an app of Swift](swift.md)), Go
([In an app of Go](go.md)), Python ([In Python](python.md)), and Kotlin and Java ([In Kotlin and Java](kotlin.md)).

This page is a whole program. It opens a text, changes it, draws it and saves it.

## Memory

The core never asks for memory by itself. The app gives it two functions:

```c
#define BLK_UNSTABLE // Editors and views may still change: see stable.md.
#include <blinky.h>
#include <blinky_grammars.h>

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void *app_allocate(void *context, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    const uint64_t rounded = (size_bytes + alignment_bytes - 1) / alignment_bytes;
    return aligned_alloc((size_t)alignment_bytes, (size_t)(rounded * alignment_bytes));
}

static void app_release(
    void *context, void *memory, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    (void)size_bytes;
    (void)alignment_bytes;
    free(memory);
}

static const blk_allocator allocator = {.allocate = app_allocate, .release = app_release};
```

Each function that may fail answers a `blk_result`. This program ends at the first one:

```c
static void check(blk_result result) {
    if (result == BLK_OK) return;
    (void)fprintf(stderr, "error %d\n", (int)result);
    exit(EXIT_FAILURE);
}
```

<!-- c
static blk_document *document_open(void);
static blk_languages *languages_open(void);
static blk_editor *editor_open(blk_document *document);
static blk_view *view_open(blk_editor *editor);
static void letters_type(blk_editor *editor, const char *text);
static void frame_draw(blk_view *view, const blk_document_colours *colours);
static void file_save(blk_document *document);
-->

## A document

A document is the text and its undo. Each struct with a field `size` is filled with its `sizeof`, and what is not said is
zero, which is always the usual thing:

```c
static blk_document *document_open(void) {
    const char *text = "int main(void) {\n    return 0;\n}\n";
    const blk_document_options options = {.size = sizeof(options),
        .allocator = allocator,
        .text = (const uint8_t *)text, // Copied.
        .text_bytes = strlen(text),
        .text_bytes_max = strlen(text) + 1048576}; // With what is written, and the undo.
    blk_document *document = NULL;
    check(blk_document_create(&options, &document));
    return document;
}
```

`text_bytes_max` is the only limit without a usual value. [Memory and limits](memory.md) says how to choose it.

## An editor

An editor has the cursors over a document, and the commands that a person knows: they do what Monaco does. The language
says how to indent, which brackets close and how to comment:

```c
static blk_languages *languages_open(void) {
    const blk_grammar *const grammars[] = {blk_grammar_c()};
    blk_languages *languages = NULL;
    check(blk_languages_create(&allocator, grammars, 1, &languages));
    return languages;
}

static blk_editor *editor_open(blk_document *document) {
    const blk_editor_options options = {.size = sizeof(options),
        .allocator = allocator,
        .document = document}; // Without `settings`, it has the usual ones.
    blk_editor *editor = NULL;
    check(blk_editor_create(&options, &editor));
    return editor;
}
```

Everything that a person does is one function, `blk_editor_do`, and the kind of the command. A key is `BLK_DO_TYPE` with
`BLK_HOW_KEYBOARD`, so Enter indents and a bracket brings the other one:

```c
static void letters_type(blk_editor *editor, const char *text) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text)};
    check(blk_editor_do(editor, &command, NULL));
}
```

What the app writes by itself, as an import, a rename of a server or a file that changed in the disk, is
`blk_editor_edit`. All of the edits are one step of undo, and the cursors go with their text:

```c
static void include_add(blk_editor *editor) {
    static const char line[] = "#include <stdio.h>\n\n";
    const blk_edit edit = {.start = 0,
        .end = 0, // It takes nothing out.
        .text = (const uint8_t *)line,
        .text_bytes = sizeof(line) - 1U};
    check(blk_editor_edit(editor, &edit, 1, NULL));
}
```

A real app looks at three more answers. With `BLK_LIMIT_REACHED`, when the document has to grow
([Memory and limits](memory.md)), and with `BLK_NEEDS_TOKENS`, when the line colours are late, it tries again:
`blk_editor_command_next` says how ([Code](code.md)). And `BLK_NOTHING_TO_DO` is no error.

## A view and its frame

A view knows how big the screen is, and which rows are on it. All the sizes are of the app. Here a letter is one pixel, as
in a terminal:

```c
static blk_view *view_open(blk_editor *editor) {
    blk_view_options options = {.size = sizeof(options), .allocator = allocator, .editor = editor};
    blk_view_settings settings = {.size = sizeof(settings)};
    options.settings = &settings;
    check(blk_view_settings_usual(&settings));
    settings.width = 60;
    settings.height = 10;
    settings.row_height = 1;
    settings.narrow = 1;
    settings.wide = 2;
    settings.control = 1;
    blk_view *view = NULL;
    check(blk_view_create(&options, &view));
    return view;
}
```

An app keeps no copy of the settings. It asks for the ones that there are, changes one and gives them back, as when the
window has another size. An editor, the proposals and the rest have the same:

```c
static void view_resize(blk_view *view, uint32_t width, uint32_t height) {
    blk_view_settings settings = {.size = sizeof(settings)};
    check(blk_view_settings_get(view, &settings));
    settings.width = width;
    settings.height = height;
    check(blk_view_settings_set(view, &settings));
}
```

A frame is a list of rows, and each row is a list of pieces with their type of colour. The library paints nothing:

```c
static void frame_draw(blk_view *view, const blk_document_colours *colours) {
    blk_frame frame = {.size = sizeof(frame)};
    check(blk_view_frame(view, &frame));
    for (uint32_t at = 0; at < frame.rows_count; at += 1) {
        const blk_frame_row *row = &frame.rows[at];
        (void)printf("%u|", (unsigned)(row->line + 1));
        for (uint32_t one = 0; one < row->pieces_count; one += 1) {
            const blk_row_piece *piece = &frame.pieces[row->pieces + one];
            const uint8_t *type = NULL;
            uint64_t type_bytes = 0;
            check(blk_document_colours_type(colours, piece->token, &type, &type_bytes));
            const bool is_keyword = type_bytes >= 7 && memcmp(type, "keyword", 7) == 0;
            const int letters = (int)(piece->range.end - piece->range.start);
            const uint8_t *text = &frame.text[row->text + piece->range.start];
            (void)printf(is_keyword ? "<%.*s>" : "%.*s", letters, (const char *)text);
        }
        (void)printf("\n");
    }
}
```

## Saving

`blk_text_save` writes the file part by part, with the line breaks and the mark that it had:

```c
static void file_save(blk_document *document) {
    blk_document_info info = {.size = sizeof(info)};
    check(blk_document_info_get(document, &info));
    blk_save save = {.size = sizeof(save),
        .newline = info.newline,
        .flags = info.has_mark != 0 ? BLK_SAVE_MARK : 0};
    uint8_t part[4096];
    uint64_t bytes = 0;
    do {
        check(blk_text_save(blk_document_text(document), &save, part, sizeof(part), &bytes));
        (void)fwrite(part, 1, (size_t)bytes, stdout); // To a file.
    } while (bytes > 0);
}
```

Opening a file to write it cuts it, so if the disk has no room for all the text, the old one is lost too. An app writes another file
beside it, waits until the disk has it, and only then gives it the name of the old one. If something fails it says so and stays open, as
the editor has the only copy of what was written. `examples/terminal.c` does it, also through a link and with the permissions of the
file, and `rust/blinky/examples/terminal.rs` does it in Rust.

Inside there is only `\n`, so all the lines are saved with one ending, the one that most of them had. If the file had more
than one, or a `\r` alone, `info.newline_mixed` says so. Then saving changes lines that nobody edited, and an app tells it to
the person when it opens the file, as with one that is not UTF-8.

`info.content` is a number that says which text it is. An app keeps the one that it saved: while they are the same,
nothing is left to save, also after undo. The numbers start again after 4,294,967,296 edits. An app that may write so much
by itself, as one that shows the output of a server for weeks, keeps `info.version` too: the same number is the same text if
the two versions are less than that apart.

What an app does after each edit, as searching again or telling a server, is for a command whose `blk_editor_answer` has
`is_edited`. It may have it without being `BLK_OK`: a text that was typed goes in letter by letter, until one does not fit.

## All together

What was made last goes first. A view goes before its editor, and an editor before its document:

```c
int main(void) {
    blk_languages *languages = languages_open();
    blk_document *document = document_open();
    const blk_document_colours_options options = {.size = sizeof(options),
        .language = 0, // The first grammar.
        .allocator = allocator,
        .languages = languages,
        .document = document};
    blk_document_colours *colours = NULL;
    check(blk_document_colours_create(&options, &colours));
    blk_editor *editor = editor_open(document);
    check(blk_editor_language_set(editor, languages, 0));
    check(blk_editor_colours_set(editor, colours));
    blk_view *view = view_open(editor);

    const blk_selection cursor = {.anchor = 16, .cursor = 16}; // After the first bracket.
    check(blk_editor_select(editor, &cursor, 1, NULL));
    include_add(editor); // The cursor stays after its bracket.
    letters_type(editor, "\nputs(\"hi\");");
    view_resize(view, 72, 12);
    frame_draw(view, colours);
    (void)printf("--\n");
    file_save(document);

    blk_view_destroy(view);
    blk_editor_destroy(editor);
    blk_document_colours_destroy(colours);
    check(blk_document_destroy(document));
    blk_languages_destroy(languages);
    return 0;
}
```

It prints the frame, with the keywords between angles, and then the file:

```output
1|<#include> <<>stdio.h<>>
2|
3|<int> main(<void>) {
4|    puts("hi");
5|    <return> 0;
6|}
7|
--
#include <stdio.h>

int main(void) {
    puts("hi");
    return 0;
}
```

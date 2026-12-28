# Snippets and linked ranges

Both are places of a text that are written together. A **snippet** is a template with places to fill, which one goes over
with the tab key. **Linked ranges** are parts that always say the same, as the two names of a tag of HTML.

## A snippet

The template is the one of VS Code and TextMate: `$1` is a place, `${1:name}` one with a text, `$0` the last one, and
`${1|a,b|}` one with options. The same number twice is written once. It goes in at each cursor, indented as its line:

```c
#define BLK_UNSTABLE
#include "app.h"

static blk_piece piece_of(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static void snippet_write(blk_editor *editor, const char *template_text) {
    const blk_snippet snippet = {.size = sizeof(snippet),
        .text = piece_of(template_text),
        // What only the app knows. A variable without a value says what the template has in it.
        .path = piece_of("/project/shapes.c")};
    check(blk_editor_snippet(editor, &snippet, NULL), "write a snippet");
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

While it is open, `blk_editor_snippet_state` has `is_open`, and the tab key of the app is `BLK_DO_SNIPPET_NEXT` and not a
tab. Shift and the tab is `BLK_DO_SNIPPET_PREVIOUS`, and Escape `BLK_DO_SNIPPET_LEAVE`. It ends by itself at the last
place, when the cursor leaves its places, and when undo takes it out.

- With options at the place, `options_count` says how many, and `blk_editor_snippet_option` gives each one. The app shows
  them, and types the one that somebody takes.
- `BLK_UNSUPPORTED` is for a pattern in the template that only JavaScript has. Nothing was written then.
- A proposal of a server that is a snippet needs none of this: accepting it writes the snippet
  ([Proposals and language servers](servers.md)).

## Linked ranges

A server says which ones they are (`textDocument/linkedEditingRange`), or the app knows it. They last until the cursor leaves
its range, or until what is in it is not a word, or until something else changes one of them, as an edit of the app:

```c
int main(void) {
    blk_document *document = document_open("");
    const blk_editor_options options = {.size = sizeof(options),
        .allocator = app_allocator,
        .document = document};
    blk_editor *editor = NULL;
    check(blk_editor_create(&options, &editor), "make an editor");

    snippet_write(editor, "// $TM_FILENAME\nfor (${1:i} = 0; $1 < ${2:count}; $1++) $0\n");
    editor_run(editor, BLK_DO_TYPE, "at"); // In the three places of the first one.
    editor_run(editor, BLK_DO_SNIPPET_NEXT, "");
    editor_run(editor, BLK_DO_TYPE, "9");
    editor_run(editor, BLK_DO_SNIPPET_NEXT, "");
    editor_run(editor, BLK_DO_TYPE, "{}");
    blk_snippet_state state = {.size = sizeof(state)};
    check(blk_editor_snippet_state(editor, &state), "ask for the snippet");
    text_print(blk_document_text(document));
    (void)printf("open: %u\n", state.is_open);

    const uint64_t start = blk_text_end(blk_document_text(document)).byte;
    editor_run(editor, BLK_DO_BOTTOM, "");
    editor_run(editor, BLK_DO_TYPE, "<b>one</b>");
    const blk_selection cursor = {.anchor = start + 2, .cursor = start + 2};
    check(blk_editor_select(editor, &cursor, 1, NULL), "go after the first name");
    const blk_range names[] = {{.start = start + 1, .end = start + 2},
        {.start = start + 8, .end = start + 9}};
    check(blk_editor_link(editor, names, 2, NULL, NULL), "link both names");
    editor_run(editor, BLK_DO_TYPE, "ig");
    text_print(blk_document_text(document));
    (void)printf("\n");

    blk_editor_destroy(editor);
    check(blk_document_destroy(document), "close");
    return 0;
}
```

```output
// shapes.c
for (at = 0; at < 9; at++) {}
open: 0
// shapes.c
for (at = 0; at < 9; at++) {}
<big>one</big>
```

What is typed in one of them is in all of them, in one step of undo. After an edit somewhere else, or when the cursor goes
to another name, the app asks its server again.

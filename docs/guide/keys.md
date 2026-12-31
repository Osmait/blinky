# Which key does what

Blinky does not know what a key is: the app reads the keyboard, and asks for a command. An editor has some hundred of them, and
these are the ones that people miss when they are not there, with the keys that VS Code gives them on Linux and Windows.

```c
#define BLK_UNSTABLE
#include "app.h"

typedef struct key {
    const char *name;
    uint32_t kind;  // BLK_DO_...
    uint32_t flags; // BLK_HOW_...
    uint32_t way;   // Of the words, the cases and the comments.
} key;

// With Shift they do the same, and select.
static const key moves[] = {
    {"Left", BLK_DO_LEFT, 0, 0},
    {"Right", BLK_DO_RIGHT, 0, 0},
    {"Up", BLK_DO_UP, 0, 0},
    {"Down", BLK_DO_DOWN, 0, 0},
    {"PageUp", BLK_DO_UP, BLK_HOW_PAGED, 0},
    {"PageDown", BLK_DO_DOWN, BLK_HOW_PAGED, 0},
    {"Home", BLK_DO_HOME, 0, 0}, // To the first letter, and then to the start.
    {"End", BLK_DO_END, 0, 0},
    {"Ctrl+Left", BLK_DO_WORD_LEFT, 0, BLK_WORD_START_FAST},
    {"Ctrl+Right", BLK_DO_WORD_RIGHT, 0, BLK_WORD_END},
    {"Ctrl+Home", BLK_DO_TOP, 0, 0},
    {"Ctrl+End", BLK_DO_BOTTOM, 0, 0},
};

static const key others[] = {
    {"Tab", BLK_DO_TAB, 0, 0},
    {"Shift+Tab", BLK_DO_OUTDENT, 0, 0},
    {"Backspace", BLK_DO_DELETE_LEFT, 0, 0},
    {"Delete", BLK_DO_DELETE_RIGHT, 0, 0},
    {"Ctrl+Backspace", BLK_DO_WORD_DELETE_LEFT, BLK_HOW_SPACING, BLK_WORD_START},
    {"Ctrl+Delete", BLK_DO_WORD_DELETE_RIGHT, BLK_HOW_SPACING, BLK_WORD_END},
    {"Ctrl+A", BLK_DO_SELECT_ALL, 0, 0},
    {"Ctrl+Z", BLK_DO_UNDO, 0, 0},
    {"Ctrl+Y", BLK_DO_REDO, 0, 0}, // And Ctrl+Shift+Z.
    // Lines.
    {"Ctrl+L", BLK_DO_EXPAND_LINE, 0, 0},
    {"Ctrl+Enter", BLK_DO_LINE_AFTER, 0, 0},
    {"Ctrl+Shift+Enter", BLK_DO_LINE_BEFORE, 0, 0},
    {"Ctrl+Shift+K", BLK_DO_DELETE_LINES, 0, 0},
    {"Alt+Up", BLK_DO_MOVE_LINES, 0, 0},
    {"Alt+Down", BLK_DO_MOVE_LINES, BLK_HOW_DOWN, 0},
    {"Alt+Shift+Up", BLK_DO_COPY_LINES, 0, 0},
    {"Alt+Shift+Down", BLK_DO_COPY_LINES, BLK_HOW_DOWN, 0},
    {"Ctrl+]", BLK_DO_INDENT, 0, 0},
    {"Ctrl+[", BLK_DO_OUTDENT, 0, 0},
    {"Ctrl+/", BLK_DO_LINE_COMMENT, 0, BLK_COMMENT_TOGGLE},
    {"Alt+Shift+A", BLK_DO_BLOCK_COMMENT, 0, 0},
    // Several cursors.
    {"Ctrl+Alt+Up", BLK_DO_ADD_UP, 0, 0},
    {"Ctrl+Alt+Down", BLK_DO_ADD_DOWN, 0, 0},
    {"Ctrl+D", BLK_DO_ADD_NEXT_MATCH, 0, 0},
    {"Ctrl+Shift+L", BLK_DO_SELECT_MATCHES, 0, 0},
    {"Alt+Shift+I", BLK_DO_ADD_LINE_ENDS, 0, 0},
    {"Ctrl+U", BLK_DO_CURSOR_UNDO, 0, 0},
    // These need the brackets of `code.md`, and the last two `blk_editor_growing_set`.
    {"Ctrl+Shift+\\", BLK_DO_BRACKET_JUMP, 0, 0},
    {"Alt+Shift+Right", BLK_DO_GROW, 0, 0},
    {"Alt+Shift+Left", BLK_DO_SHRINK, 0, 0},
};
```

Many commands have no key of their own, and people look for them by name: sorting lines (`BLK_DO_SORT_LINES`), another case
(`BLK_DO_CASE`), joining lines (`BLK_DO_JOIN_LINES`), or taking the blanks at the end of the lines away
(`BLK_DO_TRIM_WHITESPACE`), which an app also does before it saves. All of them are in `include/blinky.h`, from
`BLK_DO_MOVE_TO` on, each one with its name in Monaco.

## On a Mac

Cmd is in the place of Ctrl, but for these:

| Key | What it does |
| --- | --- |
| Alt+Left, Alt+Right, Alt+Backspace, Alt+Delete | What Ctrl does with words above |
| Cmd+Left, Cmd+Right | Home and End |
| Cmd+Up, Cmd+Down | The start and the end of the text |
| Cmd+Backspace, Ctrl+K | `BLK_DO_DELETE_ALL_LEFT` and `BLK_DO_DELETE_ALL_RIGHT` |
| Cmd+Shift+Z | `BLK_DO_REDO`. There is no Cmd+Y |
| Ctrl+T, Ctrl+J, Ctrl+O | `BLK_DO_TRANSPOSE_LETTERS`, `BLK_DO_JOIN_LINES` and `BLK_DO_LINE_BREAK` |
| Ctrl+Shift+Cmd+Right and Left | `BLK_DO_GROW` and `BLK_DO_SHRINK` |

## Keys that are of several

- **Escape** ends one thing each time. After what the app has open, it is `BLK_DO_ONE_CURSOR` if there are several cursors, and
  `BLK_DO_CANCEL` if something is selected.
- **Tab, Enter, Escape, Up and Down** are first of the list of proposals ([servers.md](servers.md)) and of a suggestion
  ([typing.md](typing.md)), if one is on the screen. Then Tab goes to the next place of a snippet
  ([snippets.md](snippets.md)), and only then is it a command of this page.
- **Copy, cut and paste** are in [person.md](person.md): the clipboard is of the system.
- **Enter and the letters** are `BLK_DO_TYPE` with `BLK_HOW_KEYBOARD`, and not a row of the table. Use the text that the
  system gives, and not the key: on many keyboards a letter is several keys.
- With the module of Vim, it takes the keys before anything here ([vim.md](vim.md)).

## Running one

```c
static const key *key_find(const key *keys, size_t count, const char *name) {
    for (size_t at = 0; at < count; at += 1) {
        if (strcmp(keys[at].name, name) == 0) return &keys[at];
    }
    return NULL;
}

// False if the key is of nobody here.
static bool key_do(blk_editor *editor, const char *name) {
    uint32_t selecting = 0;
    const key *found = key_find(others, sizeof(others) / sizeof(others[0]), name);
    if (found == NULL && strncmp(name, "Shift+", 6) == 0) {
        selecting = BLK_HOW_SELECTING;
        name += 6;
    }
    if (found == NULL) found = key_find(moves, sizeof(moves) / sizeof(moves[0]), name);
    if (found == NULL) return false;
    const blk_editor_command command = {.size = sizeof(command),
        .kind = found->kind,
        .flags = found->flags | selecting,
        .way = found->way};
    // With colours, or with widths of a font, this is the loop of `command_run` in `code.md`.
    const blk_result result = blk_editor_do(editor, &command, NULL);
    if (result != BLK_NOTHING_TO_DO) check(result, name);
    return true;
}

static void type(blk_editor *editor, const char *text) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text)};
    check(blk_editor_do(editor, &command, NULL), "type");
}

int main(void) {
    blk_document *document = document_open("red = 1;\ngreen = red;\nblue = red;\n");
    const blk_editor_options options = {
        .size = sizeof(options), .allocator = app_allocator, .document = document};
    blk_editor *editor = NULL;
    check(blk_editor_create(&options, &editor), "make an editor");

    // Another name in the three places: Ctrl+D selects the word, and then the next one.
    const char *const names[] = {"Ctrl+D", "Ctrl+D", "Ctrl+D"};
    for (size_t at = 0; at < 3; at += 1) (void)key_do(editor, names[at]);
    type(editor, "pink");
    text_print(blk_document_text(document));

    // The last line goes up, and its last word away.
    const char *const more[] = {"Ctrl+End", "Up", "Alt+Up", "End", "Shift+Ctrl+Left", "Delete"};
    for (size_t at = 0; at < 6; at += 1) (void)key_do(editor, more[at]);
    text_print(blk_document_text(document));
    (void)printf("F5 is of nobody: %s\n", key_do(editor, "F5") ? "no" : "yes");

    blk_editor_destroy(editor);
    check(blk_document_destroy(document), "close");
    return 0;
}
```

```output
pink = 1;
green = pink;
blue = pink;
pink = 1;
blue = 
green = pink;
F5 is of nobody: yes
```

# The keys of Vim

`blinky_vim` is a library of its own, with its header `blinky_vim.h`. It works over the same document and the same editor as
the rest of the app: the proposals, the folds, undo and the servers go on as they were. An app may start it, stop it and
start it again while a file is open.

```cmake
target_link_libraries(app PRIVATE blinky::blinky blinky::blinky_vim)
```

It never calls the app. The app does three things after each key:

1. It takes the **events**. Some are requests, and one that has `BLK_VIM_EVENT_WAITS` stops the keys until it is answered.
2. It looks at the **state**: the mode, the shape of the cursor, and the line of `:`.
3. It draws, as after any other command.

## One engine, and a window for each cursor

The registers, the mappings and the last search are of the engine, so an app makes one for all of its files. A window is a
cursor over a document, and it is closed before its document.

```c
#define BLK_UNSTABLE
#include "app.h"

#include <blinky_vim.h>

typedef struct file {
    const char *name;
    blk_document *document;
    blk_editor *editor;
    uint32_t window;
} file;

typedef struct app {
    blk_vim *vim;
    file files[4];
    uint32_t files_count;
    file *file; // The one that is shown, which gets the keys.
    uint64_t time_ms; // Of any clock that does not go back.
} app;

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static void app_start(app *self) {
    const blk_vim_options vim = {.size = sizeof(vim), .allocator = app_allocator};
    check(blk_vim_create(&vim, &self->vim), "make the engine");
    // What comes after a `:w` waits until the file is saved, and is not in it.
    const uint32_t flags = BLK_VIM_COMMAND_BANG | BLK_VIM_COMMAND_WAITS;
    check(blk_vim_command_define(self->vim, piece("write"), 1, flags), "add :w");
}

static void app_open(app *self, const char *name, const char *text) {
    file *one = &self->files[self->files_count];
    self->files_count += 1;
    self->file = one;
    one->name = name;
    one->document = document_open(text);
    const blk_editor_options editor = {.size = sizeof(editor),
        .allocator = app_allocator,
        .document = one->document};
    check(blk_editor_create(&editor, &one->editor), "make an editor");
    // Without a view nothing knows about the screen. An app that draws gives its own.
    check(blk_vim_window_open(self->vim, one->document, one->editor, NULL, &one->window), "open");
    // For the marks from `A` to `Z`, which go from one file to another.
    check(blk_vim_window_name(self->vim, one->window, piece(name)), "say its name");
}
```

## Files

The module knows no files. `:edit` with a name is a request, and so are the keys that open the name under the cursor or the
one of the area. An app that knows `:edit` has `gf` with nothing else.

| Keys | The command of the request |
| --- | --- |
| `gf` | `edit` |
| CTRL-W f, CTRL-W CTRL-F | `split` |
| CTRL-W gf | `tabedit` |

`event.text` is the name as it is in the text, and the app looks for it: beside the file that is open, or in the folder of
the project. If it is not there, the message of the answer says so: `BLK_VIM_EVENT_OF_KEYS` in `event.flags` says that the name
is of the text, and `:edit`, which may make a new file, does not have it. With an `F` in the place of the `f`, the line that is
written after the name comes too: `a.c:12` opens in the line 12. Then `event.flags` has `BLK_VIM_EVENT_HAS_COUNT` and
`event.count` the line, from 1 on.

### The window that is shown

In Vim the keys are of who types, and not of a window: after `:edit notes.txt` in a mapping or in a macro, the rest of its keys
go to the notes. So the app says in **`window_number` of its answer** which window it shows by then. The keys that wait, the
rest of a line as `:edit b.c|d`, and the insert that a CTRL-O was typed in go on there. Without it they go on in the window
that asked, and **they write in a file that nobody sees**.

It is for any request that may show another window: `:edit`, `gf`, `:split`, `:bnext`, `:bdelete`, or an action for CTRL-W w. An
app may say it in all of its answers, as this page does. For that the request has to wait:

- A command that the app did not define waits by itself when something comes after it.
- One that the app defined waits with `BLK_VIM_COMMAND_WAITS`, and an action with `BLK_VIM_ACTION_WAITS`.

The other window starts in Normal mode. If the text is another one, a `:g` does no more lines. An app that closes the window
that asked, as for `:bdelete`, answers first: what waits is forgotten with its window.

### Marks between files

`mA` puts a mark in a file, and `` `A `` or `'A` goes to it from any other one. An app does two things for it:

1. It says the name of the file after each `blk_vim_window_open`, with `blk_vim_window_name`. It is the name that comes back,
   so the whole path is the best one. It says it again when the file is saved with another name.
2. It opens a file where it is told, as for `gF`. A mark gives a column too: `event.flags` has `BLK_VIM_EVENT_HAS_COLUMN` and
   `event.column` the bytes before it in its line.

The file of a mark may be the one of another window, or one that was closed. The app does the same for both: it shows the
file if it is open, and opens it if not. The marks of a file that closes stay in the engine, and are in its text again when
the app says the same name. An app that does not say names has these marks too, but only inside of each document.

A file that was not open gets its window here, in the middle of the command that asked for it, and **its options before the
answer**. So in `:edit two.py | >` the `>` shifts the line as that file does, and not with the tab of a window that is new.

```c
static int is_named(const blk_vim_event *event, const char *name) {
    const size_t size = strlen(name);
    return size == event->text.text_bytes && memcmp(event->text.text, name, size) == 0;
}

// What is in the disk. A real app reads the file, and `blk_text_guess_indentation` says its tabs.
static file *app_read(app *self, const blk_vim_event *event) {
    if (!is_named(event, "two.py")) return NULL;
    app_open(self, "two.py", "def two():\n  pass\n");
    check(blk_vim_command(self->vim, self->file->window, piece("setlocal ts=2 sw=0 sts=-1 et"),
              self->time_ms), "say its options");
    return self->file;
}

static int app_edit(app *self, const blk_vim_event *event) {
    file *found = NULL;
    for (uint32_t index = 0; index < self->files_count; index += 1) {
        if (is_named(event, self->files[index].name)) found = &self->files[index];
    }
    if (found == NULL) found = app_read(self, event);
    if (found == NULL) return 0;
    self->file = found;
    (void)printf("the app shows %s", found->name);
    if ((event->flags & BLK_VIM_EVENT_HAS_COUNT) == 0) return printf("\n") > 0;
    (void)printf(", line %u, column %u\n", event->count, (uint32_t)event->column);
    // Without a column `event->column` is zero.
    const blk_position at = {.line = event->count - 1U, .column = event->column};
    const blk_text *text = blk_document_text(found->document);
    blk_selection place = {.anchor = 0};
    check(blk_text_position_find(text, at, BLK_ENCODING_UTF8, &place.cursor), "find the place");
    place.anchor = place.cursor;
    check(blk_editor_select(found->editor, &place, 1, NULL), "put the cursor there");
    return blk_vim_window_follow(self->vim, found->window, 1) == BLK_OK; // It is a jump.
}
```

### Another program

`gx` is for another program: a browser, or the one that the computer has for an image. It is a request with the command
`Open` and an address or a name in `event.text`, as `:Open` with one. **The text may be of anybody**, so an app opens only
the kinds of address that it knows, such as `https://`, and gives the address to the other program as an argument, never
as a line of a shell. An app that opens nothing outside answers with `is_failed` and a message, and the person sees it.

```c
static int app_open_outside(const blk_vim_event *event) {
    const char *known = "https://";
    if (event->text.text_bytes < 8 || memcmp(event->text.text, known, 8) != 0) return 0;
    (void)printf(
        "a browser opens %.*s\n", (int)event->text.text_bytes, (const char *)event->text.text);
    return 1;
}
```

## What it asks for

The clipboard, the room of the document and the commands of the app are requests. **The one of the room is not to be
forgotten**: a command that does not fit waits until the app reserves, and then it goes on where it was, also in the middle
of a macro.

```c
static void app_answer(app *self, const blk_vim_event *event) {
    blk_vim_reply reply = {.size = sizeof(reply)};
    if (event->request == BLK_VIM_REQUEST_ROOM) {
        // An app reserves more than what is missing, to do it only a few times.
        reply.is_failed = blk_document_reserve(self->file->document, event->missing_bytes) != BLK_OK;
    } else if (event->request == BLK_VIM_REQUEST_CLIPBOARD_READ) {
        reply.text = piece("from another app");
    } else if (event->request == BLK_VIM_REQUEST_COMMAND) {
        if (event->name.text_bytes == 4 && memcmp(event->name.text, "edit", 4) == 0) {
            reply.is_failed = !app_edit(self, event);
            if (reply.is_failed) reply.message = piece("There is no such file");
        } else if (event->name.text_bytes == 4 && memcmp(event->name.text, "Open", 4) == 0) {
            reply.is_failed = !app_open_outside(event);
            if (reply.is_failed) reply.message = piece("Only https:// opens here");
        } else {
            (void)printf("the app runs :%.*s\n", (int)event->name.text_bytes,
                (const char *)event->name.text);
        }
    } else {
        reply.is_failed = 1;
    }
    reply.window_number = self->file->window; // The keys that wait go to the file that is shown.
    check(blk_vim_answer(self->vim, event->request_number, &reply, self->time_ms), "answer");
}

static void app_after(app *self) {
    blk_vim_event event = {.size = sizeof(event)};
    while (blk_vim_event_next(self->vim, &event) == BLK_OK) {
        if (event.kind == BLK_VIM_EVENT_REQUEST) app_answer(self, &event);
    }
}
```

An answer may come later, as the one of a clipboard that has to be asked for. Until then the keys wait, and
`blk_vim_escape` forgets the request. While `:put +` waits, its line is still open, and a `:g` that has it asks for each
line.

## The places that changed

`g;` and `g,` need nothing of the app. The list is of the document, so all its windows share it, and each one has its place
there. The places go with the text, also when the app changes it, but only what a person did with the keys is a change.

## Indentation

A new line of Insert mode, `o` and `O` have the indentation that the language of the editor says, the one of
`blk_editor_new_line_indent`, with the sizes of `'tabstop'` and `'shiftwidth'` and not the ones of the editor. `:set nosmartindent` leaves only the one of the line before. A
bracket that closes goes back to where its line was opened, if that is not more than 5,000 lines before. The module does not know the tabs of
a file: an app says them when it opens the window, with `blk_vim_command` and a line as `setlocal ts=4 sw=0 sts=-1 et`. It says
them there also when a command opened the file and still waits for its answer, as `app_read` does [above](#marks-between-files):
**a `:setlocal` goes then**, and any other line is `BLK_BUSY`.

A person may change them later, and `:retab 4` does so for `'tabstop'`. `BLK_VIM_EVENT_OPTION` says it for that one, `'wrap'`
and the others that an app draws. The
keys follow `'tabstop'` at once, so it has to go to `blk_editor_settings_set` of the editors of that document: if not, `j` goes
to another column than the one that is seen.

## The width of a line

`:set tw=80` breaks a line while it is typed, at the last blanks that fit. The next line has the indentation, and the mark of
the comment that `'commentstring'` says, so an app sets that option for the language of each file, as `setlocal cms=//\ %s`.
`'formatoptions'` says what is broken, and it is `tcqj` from the start, as in Neovim. For code, `:set fo-=t fo+=ro` breaks only
the comments, and Enter, `o` and `O` go on with them. Text that `blk_vim_text` gives in one piece, as a paste, is not broken.

With a width, `gw` breaks and joins the lines that are written already, as `gwip` for a paragraph: no request comes to the app.
`gq` always asks it for `format`, which is for code. Without a width `gw` asks for it too.

## Pairs

Vim closes no bracket by itself, and a person who comes from another editor expects it. With `BLK_VIM_CLOSES_PAIRS` in `flags`
of `blk_vim_options`, Insert mode does it: `(` writes `()` with the cursor inside, `)` goes over the one that is there,
Backspace deletes both and Enter opens a line between them. The language of the editor says the pairs, and `close_brackets`,
`close_quotes` and the others of `blk_editor_settings` say when. `.` and macros do it again.

## Jumps to a letter

With `BLK_VIM_FINDS_LINES` in `flags`, `f`, `t`, `F` and `T`, and `;` and `,` after them, go on in the other lines that the
window shows, as the plugin flash.nvim does. An operator goes there too: `dfx` may take several lines. The letter is
`find_letter` of `blk_vim_state` while the flags of the state have `BLK_VIM_STATE_FINDING`, so an app may mark where `;` and `,`
would go: with this flag in all the lines that are seen, and without it in the one of the cursor.

## Snippets

A proposal of a server may be a snippet, with places that are selected and some that are written at once. The app writes it with
the editor and says so, as after anything else that is not a key, and the insert goes on. From then on it gives the keys to Vim
as always: while the snippet is open, a letter, Enter, Backspace, Delete, CTRL-W and a text that is pasted go to all the places,
and Tab and Shift+Tab to the next one and the one before.

```c
static void app_snippet(app *self, const char *text) {
    const blk_snippet snippet = {.size = sizeof(snippet), .text = piece(text)};
    check(blk_editor_snippet(self->file->editor, &snippet, NULL), "write a snippet");
    check(blk_vim_window_follow(self->vim, self->file->window, 0), "say it");
}
```

Any other key ends the snippet, or does what it always does: Esc leaves the insert and the snippet, and a cursor key goes away from the places.
After the last place no snippet is open. An app that gives those keys to the editor by itself, and then says it, works too.

## Keys

`blk_vim_key` takes one key as the keyboard gives it: the letter that it writes, or a `BLK_VIM_KEY_...`, with its modifiers.
If it says that the key is unused, it is of the app. `blk_vim_keys` takes several of them as Vim writes them, which is
handy for a test.

An app with folds calls `blk_folds_reveal` after **each** key, also when several came together. What is folded is one line for Vim, so
after `/x` and Enter, `dd` deletes one line if the fold where the search went is open, and the whole fold if it is not. And if a key edited the
text and something is folded, `blk_folds_step` goes on to its end before the next key, or that one finds the folds of before the edit. Until
it ends, `blk_folds_reveal` is `BLK_BUSY` and opens nothing, so the app calls it again then. The keys of a mapping or of a register open nothing
between them, as in Vim.

A letter may have several code points, as an emoji with its tone of skin or `e` with a loose accent. `r`, `f` and `t` take it
whole if it comes in one text. So outside of Insert mode, give what the keyboard or the input method writes together with
`blk_vim_text`, where each letter is a key.

The settings of a person are lines of `:` for `blk_vim_command`, one after another. `let mapleader = " "` sets what `<leader>`
is in the mappings that come after it, and `let maplocalleader = ","` the one of `<localleader>`. Without them, both are a
backslash. Of the language of Vim there is nothing else: another variable, an `if` or a function is an error in the message
of the window, and the lines after it go on.

`u` and CTRL-R leave the cursor where the command was typed, as Neovim 0.13 does, and not where the text changed.
`:earlier 10s` and `:later 5m` go by the `time_ms` that you give with each key, so give a clock that goes on. The undo of a
document is one line, and not the tree of Vim: `g-` and `g+` go where `u` and CTRL-R go, and a change after an undo forgets
what was undone. `U` puts back the last line that was changed, of 4,096 bytes at most. `:earlier 1f` is refused, for the
module does not know when you write the file.

Two answers of the keys are no mistake of the app, and it goes on after them:

- `BLK_LIMIT_REACHED`: a command had no room, or something else was writing in the text, as a replacement of all in steps. The
  message of the window says which. The keys before it are done and the ones after it are forgotten, so **the app gives none of
  them again**.
- `BLK_BUSY`: another window waits for an answer, such as the question of `:s/a/b/c`, and these keys are not done. The app shows
  that window, or forgets what waits with `blk_vim_escape`.

```c
static void app_keys(app *self, const char *keys) {
    self->time_ms += 10;
    const blk_result done = blk_vim_keys(
        self->vim, self->file->window, piece(keys), BLK_VIM_KEYS_MAP, self->time_ms);
    if (done != BLK_LIMIT_REACHED && done != BLK_BUSY) check(done, keys);
    app_after(self);
}

static void app_message(app *self) {
    blk_vim_state state = {.size = sizeof(state)};
    check(blk_vim_state_get(self->vim, self->file->window, &state), "look");
    (void)printf("%.*s\n", (int)state.message.text_bytes, (const char *)state.message.text);
}

int main(void) {
    app self = {.time_ms = 0};
    app_start(&self);
    app_open(&self, "a.c", "int a;\nint b;\n");
    app_open(&self, "notes.txt", "one two\nthree\n");
    // Some lines of the settings of a person.
    check(blk_vim_command(self.vim, self.file->window, piece("nnoremap Y y$"), 0), "map a key");
    check(blk_vim_command(self.vim, self.file->window, piece("let mapleader = \" \""), 0), "the leader");
    check(blk_vim_command(self.vim, self.file->window, piece("nnoremap <leader>w :w<CR>"), 0), "map");

    app_keys(&self, "wciwfour");
    blk_vim_state state = {.size = sizeof(state)};
    check(blk_vim_state_get(self.vim, self.file->window, &state), "look");
    (void)printf("inserting: %d\n", state.mode == BLK_VIM_INSERT);
    app_keys(&self, "<Esc>j\"+p<Space>w");
    text_print(blk_document_text(self.file->document));

    app_keys(&self, "osee a.c:2<Esc>0wgF");
    app_keys(&self, "wmA:edit notes.txt<CR>");
    app_keys(&self, "`A");
    app_keys(&self, ":edit b.c<CR>");
    app_message(&self);

    // The rest of a mapping, and of a macro, goes to the file that is shown.
    app_keys(&self, ":nnoremap gn :edit notes.txt<C-v><CR>Go<CR>");
    app_keys(&self, "gnfour<Esc>:edit a.c<CR>");
    app_keys(&self, "gg0qax:edit notes.txt<CR>x:edit a.c<CR>q");
    app_keys(&self, "@a");
    text_print(blk_document_text(self.files[0].document));
    text_print(blk_document_text(self.files[1].document));
    (void)printf("\n");
    app_keys(&self, ":edit notes.txt<CR>");

    app_keys(&self, "o(https://a.org/b?c=1).<Esc>0gx");
    app_keys(&self, "ofile:///a<Esc>0gx");
    app_message(&self);

    app_open(&self, "new.c", "\n");
    app_keys(&self, "i");
    app_snippet(&self, "for (${1:i}; $1 < ${2:n}; $1++) $0;");
    // A wrong letter goes away from all the places too.
    app_keys(&self, "x<BS>k<Tab>4<Tab>f()");
    app_keys(&self, "<Esc>");
    text_print(blk_document_text(self.file->document));

    // The rest of the line goes to a file that was not open, with the options of that file.
    app_keys(&self, ":edit two.py | ><CR>");
    text_print(blk_document_text(self.file->document));

    for (uint32_t index = 0; index < self.files_count; index += 1) {
        check(blk_vim_window_close(self.vim, self.files[index].window), "close the window");
        blk_editor_destroy(self.files[index].editor);
        check(blk_document_destroy(self.files[index].document), "close");
    }
    blk_vim_destroy(self.vim);
    return 0;
}
```

```output
inserting: 1
the app runs :write
one four
threefrom another app
the app shows a.c, line 2, column 0
the app shows notes.txt
the app shows a.c, line 2, column 4
There is no such file
the app shows notes.txt
the app shows a.c
the app shows notes.txt
the app shows a.c
the app shows notes.txt
the app shows a.c
t a;
int b;
one four
threefrom another app
see a.c:2

fo
the app shows notes.txt
a browser opens https://a.org/b?c=1
Only https:// opens here
for (k; k < 4; k++) f();
the app shows two.py
  def two():
  pass
```

## What an app does besides

| When | What |
| --- | --- |
| The mouse, a server or another part of the app moves the cursor or changes the text | `blk_vim_window_follow`. The next key does it too, but the app may want to draw before. The screen goes to the cursor if the app moved it, and stays if only the text changed: who scrolled away is reading there |
| The app pastes with `BLK_DO_PASTE` in Normal mode | `blk_vim_window_follow`, and then `BLK_DO_LEFT` if the text does not end in a line break and the cursor is still after it, and it again. In Vim the cursor is on the last letter that was pasted, and the module does not know that it was a paste |
| `blk_vim_wait_until` gives a time | Calls `blk_vim_wait_end` then, if no key came: the start of a mapping may be a key by itself |
| The state has `BLK_VIM_STATE_ALMOST_FULL` | Reserves, so that no key has to wait |
| It has an action of its own, as going to a definition | `blk_vim_action_define` with a name, and `blk_vim_map` with some keys to `<Plug>(name)`. It comes back as a request |
| It has a command that takes lines or a name, as `:w other.c` | Defines it with `BLK_VIM_COMMAND_RANGE` or `BLK_VIM_COMMAND_ARGUMENTS` too. Vim refuses what the flags do not say, so here `:w other.c` is an error, and does not write this file |
| Nobody may write in a text, as in [a log](places.md) | Sets `BLK_SETTING_READ_ONLY` in its editor. A key that would change the text says E21 and fails, and an insert that was open stays without writing. An action or a command of the app comes as always, and it looks at the setting by itself |
| It wrote a snippet while Vim inserts | Calls `blk_vim_window_follow`. The keys go to Vim as always, and Vim writes in all the places |
| The search is to be seen | `blk_vim_matches` gives the ones of a part of the text |
| It has nothing to do | `blk_view_step`, as without Vim. The keys that go by rows of the screen measure what they need, so they are right before it too |
| It measures its letters | Gives the widths that lack before each key: the engine asks the view where the rows are |

What differs from Vim is in [DIVERGENCES.md](../DIVERGENCES.md), and what is not here has a list of its own there. The two examples
have these keys with `--vim`: `examples/terminal.c`, in C, and `examples/window/src/vim.zig`.

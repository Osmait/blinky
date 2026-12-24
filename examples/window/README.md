# An editor in a window

Blinky with [gpuzi](https://github.com/Osmait/gpuzi), a UI framework in Zig: Blinky says what is in each row, and gpuzi
draws it with a real font. It is an editor to work with, and it shows how the public API is used from another project, with
nothing but `blinky.h` and `blinky_lsp.h`.

It is a project of its own, and nothing else in this repository needs gpuzi or builds this. It was made with gpuzi 0.4.0,
`0da6b6e`, which has to be in `build/gpuzi`:

```sh
mkdir -p build/gpuzi && git -C ../gpuzi archive 0da6b6e | tar -x -C build/gpuzi
cd examples/window
zig build test
zig build -Doptimize=safe --prefix ../../build/window
../../build/window/bin/blinky_window FILE...
```

The tests use it without a screen: they write, click and select, and look at what the graphics card would draw.

## What it does

The keys are the ones of Visual Studio Code. `ctrl+shift+p` has a list of commands with their keys, and these are the ones to
start with:

| Keys | What they do |
| --- | --- |
| `ctrl+p` | A file of the project. Then `>` is for commands, `:` for a line, `@` for a symbol of the file, `#` for one of the project |
| `ctrl+tab`, `ctrl+w`, `alt+left` | The next file, close this one, and back to where the cursor was |
| `ctrl+s`, `ctrl+alt+s` | Save this file, or all of them. It says if somebody else wrote the file |
| `ctrl+f`, `ctrl+h`, `f3` | Find, replace, and the next match, with `alt+c`, `alt+w` and `alt+r` for case, words and patterns |
| `ctrl+d`, `ctrl+shift+l`, `alt+click` | More cursors |
| `ctrl+shift+[`, `ctrl+shift+]` | Fold and unfold. The arrow beside the number does both |
| `ctrl+space`, `ctrl+shift+space`, `ctrl+k` | Proposals, the arguments of a call, and what a name is, as with the mouse over it |
| `f12` or `ctrl+click`, `shift+f12` | Where a name is defined, and where it is used |
| `f2`, `ctrl+.`, `alt+shift+f` | Rename, fix or refactor, and format |
| `f8`, `ctrl+shift+m` | The next problem, and the list of them |

Closing the window does not ask. What was not saved is kept in `~/.local/state/blinky`, or in `$XDG_STATE_HOME/blinky`, and is
there again when the file is opened, as a change that can be undone. If the program is killed, it is not.

The last rows need a language server, which has to be in the `PATH`: `clangd`, `zls`, `rust-analyzer` or `gopls`. One of each
kind works for all the files of the project. What a server edits in other files is opened and not saved, so it can be seen
and undone.

## How it is made

| File | What |
| --- | --- |
| `src/model.zig` | A file with its editor, its colours and its view: most of the calls to Blinky |
| `src/code.zig` | The text on the screen, the keyboard and the mouse |
| `src/page.zig` | The window around it. `quick.zig` is the box with a list, and `find.zig` the one of find |
| `src/files.zig` | The open files, the disk, and the places to go back to |
| `src/server.zig` | A language server, which `wake.zig` waits for in a thread that only wakes the window |
| `src/help.zig` | What a server says of a file: proposals, problems, `arguments.zig` |
| `src/work.zig` | What a server is asked to do: lists, renames, fixes and formats |

- The width of a letter comes from the font: gpuzi lays out 100 of them that nobody sees, once, and the view gets it.
- Letters of ASCII go together in one text for each row, with a part for each colour. A tab ends it, and each letter that
  is not ASCII has a place of its own, so what comes after it is where the view says, whatever its font is.
- The app has no tables to split the letters of a text: `blk_view_letters` says where each one of a row starts and ends,
  also with hints and shown blanks.
- `blk_editor_copied` says what is copied. The parts stay in the app, because the clipboard has only the text, and a text of
  more than 1 MiB is neither copied nor cut.
- gpuzi scrolls, and the view is told which rows are on the screen.
- gpuzi says when the pointer comes to an element or leaves it, and not where it is until a button is pressed. So the row
  under the mouse has a box that nobody sees over each name, and that is how the help of a name knows which one it is.

## What it does not do

- gpuzi 0.4.0 says nothing when a list is scrolled. The window knows it because another row comes under the mouse, so the
  lines that stay at the top may be late while somebody drags the bar.
- Lines always wrap at the width of the window.

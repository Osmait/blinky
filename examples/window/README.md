# An editor in a window

Blinky with [gpuzi](https://github.com/Osmait/gpuzi), a UI framework in Zig: Blinky says what is in each row, and gpuzi
draws it with a real font. It is an editor to work with, and it shows how the public API is used from another project, with
nothing but `blinky.h`, `blinky_lsp.h` and `blinky_vim.h`.

It is a project of its own, and nothing else in this repository needs gpuzi. `cmake -P cmake/window.cmake` runs its tests, and
the check of each night does too. It was made with gpuzi 0.4.0,
`0da6b6e`, which has to be in `build/gpuzi`:

```sh
git clone https://github.com/Osmait/gpuzi build/gpuzi && git -C build/gpuzi checkout 0da6b6e
cd examples/window
zig build test
zig build -Doptimize=safe --prefix ../../build/window
../../build/window/bin/blinky_window [--vim] [--guess] FILE...
```

The text has the font that the computer gives for `monospace` (`fc-match monospace` says which one). All its letters need
the same width.

The tests use it without a screen: they write, click and select, and look at what the graphics card would draw. They pass
with JetBrains Mono and with Noto Sans Mono. With DejaVu Sans Mono two of them fail by the rounding of a pixel: "each letter
is where the font puts it", and the one of the letters from right to left with marks.

## What it does

The keys are the ones of Visual Studio Code. `ctrl+shift+p` has a list of commands with their keys, and these are the ones to
start with:

| Keys | What they do |
| --- | --- |
| `ctrl+p` | A file of the project. Then `>` is for commands, `:` for a line, `@` for a symbol of the file, `#` for one of the project |
| `ctrl+tab`, `ctrl+w`, `alt+left` | The next file, close this one, and back to where the cursor was |
| `ctrl+s`, `ctrl+alt+s` | Save this file, or all of them. It says if somebody else wrote the file, or deleted it |
| `ctrl+f`, `ctrl+h`, `f3` | Find, replace, and the next match, with `alt+c`, `alt+w` and `alt+r` for case, words and patterns |
| `ctrl+d`, `ctrl+shift+l`, `alt+click` | More cursors |
| `ctrl+shift+[`, `ctrl+shift+]` | Fold and unfold. The arrow beside the number does both |
| `ctrl+space`, `ctrl+shift+space`, `ctrl+k` | Proposals, the arguments of a call, and what a name is, as with the mouse over it |
| `f12` or `ctrl+click`, `shift+f12` | Where a name is defined, and where it is used |
| `f2`, `ctrl+.`, `alt+shift+f` | Rename, fix or refactor, and format |
| `f8`, `ctrl+shift+m` | The next problem, and the list of them |

Closing the window does not ask. What was not saved is kept in `~/.local/state/blinky`, or in `$XDG_STATE_HOME/blinky`, and is
there again when the file is opened, as a change that can be undone. While the window is open it is kept too, some
seconds after the last key, for when the program or the computer does not end well. A text of more than 4 MB is only kept
when the window closes, so there what was not saved is lost if the program is killed.

The last rows need a language server, which has to be in the `PATH`: `clangd`, `zls`, `rust-analyzer` or `gopls`. One of each
kind works for all the files of the project, up to 64 MB each. What a server edits in other files is opened and not saved,
so it can be seen and undone.

## With the keys of Vim

`--vim` starts with them, and "Keys of Vim, or the usual ones" of the list of commands changes from one to the other. The
line below says the mode, the keys that wait and the macro that is being recorded, and it is where `:` and `/` are written.

- What the window does has the keys of Neovim: `gd`, `K`, `grr`, `grn`, `gra`, `gO`, `]d` and `[d`. `gt` and `gT` are the
  other files, and `za`, `zo`, `zc`, `zR`, `zM`, `zj` and `zk` are the folds. `gc` comments, and `ys`, `cs` and `ds` are the
  ones of vim-surround.
- `:w`, `:wa`, `:q`, `:qa`, `:wq`, `:x`, `:e FILE`, `:bn`, `:bp` and `:bd`. `:q!` closes without the
  changes, `:e!` takes them away and reads the file again, and `:w!`, `:wq!` and `:x!` write over what another program wrote.
  Without the `!` it is asked each time.
- `ctrl` and a letter is of Vim while the text has the focus, but for `ctrl+s`, `ctrl+p` and `ctrl+k`, which are
  still of the window. `ctrl+w` never closes a file, and there are no splits.
- In Insert mode the proposals have their keys first: `tab`, `enter`, the arrows and `ctrl+n`.
- `"+` is the clipboard. `~/.config/blinky/vimrc` may have a line for each `:` to run at the start, as `set ignorecase` or
  `nnoremap <Space>f <Plug>(symbols)`. A line that starts with `"` is a comment.

## Suggesting a change in another place

With `--guess`, or "Suggest the last change in other places, or stop" of the list of commands, the last word that somebody
changed is suggested in the next place that has the old one. There is no model behind it: it is a source that is easy to see,
and any other one would go in the same place, `ask` of `src/guess.zig`.

- What it writes is seen before it is there: letters inside of the row, a word under the old one, or a small window beside the
  cursor if it is out of the screen. The arrow beside the numbers says in which line it is, or in which direction.
- `tab` goes there, and `tab` again writes it. The one after it needs only one if it is on the screen. `escape` refuses it, and
  then that word is not suggested again.
- With the keys of Vim, `tab` does the same in every mode while there is one.

## How it is made

| File | What |
| --- | --- |
| `src/model.zig` | A file with its editor, its colours and its view: most of the calls to Blinky |
| `src/code.zig` | The text on the screen, the keyboard and the mouse |
| `src/page.zig` | The window around it. `quick.zig` is the box with a list, and `find.zig` the one of find |
| `src/files.zig` | The open files, the disk, and the places to go back to |
| `src/server.zig` | A language server, which `wake.zig` waits for in a thread that only wakes the window |
| `src/help.zig` | What a server says of a file: proposals, problems, `arguments.zig` |
| `src/guess.zig` | A source of changes away from the cursor, and what the window does with them |
| `src/work.zig` | What a server is asked to do: lists, renames, fixes and formats |
| `src/vim.zig` | The keys that go to `blinky_vim`, and what it asks for |

- The width of a letter comes from the font: gpuzi lays out 100 of them that nobody sees, once, and the view gets it.
- Letters of ASCII go together in one text for each row, with a part for each colour. A tab ends it, and each letter that
  is not ASCII has a place of its own, so what comes after it is where the view says, whatever its font is.
- The app has no tables to split the letters of a text: `blk_view_letters` says where each one of a row starts and ends,
  also with hints and shown blanks.
- Arabic and Hebrew go from right to left, and a line that starts with them is at the right side of the window. The view says
  the order (`blk_view_runs`). A letter that changes beside others goes to the font with its whole word, against the side
  where it starts, and any other one has a place of its own.
- A text of gpuzi 0.4.0 has no direction: it looks for the one of its first strong letter. So each one of a run from right to
  left starts with two marks that nobody sees, U+200F and U+202E, or a bracket alone would be painted to the wrong side.
- `blk_editor_copied` says what is copied. The parts stay in the app, because the clipboard has only the text, and a text of
  more than 1 MiB is neither copied nor cut.
- gpuzi scrolls, and the view is told which rows are on the screen.
- gpuzi says when the pointer comes to an element or leaves it, and not where it is until a button is pressed. So the row
  under the mouse has a box that nobody sees over each name, and that is how the help of a name knows which one it is.

## What it does not do

- gpuzi 0.4.0 says nothing when a list is scrolled. The window knows it because another row comes under the mouse, so the
  lines that stay at the top may be late while somebody drags the bar.
- Lines always wrap at the width of the window.
- A letter takes one column or two, whatever its font says. So a word in Arabic may end before its place or after it, and the
  cursor inside of it is where its columns are. What an input method writes in Arabic or Hebrew starts at the cursor and goes to
  the right until it is in the text.
- Every row of gpuzi has the same height, so no zone makes room for the new lines of a suggestion: they go over the rows below.

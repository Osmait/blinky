# An editor in a window

Blinky with [gpuzi](https://github.com/Osmait/gpuzi), a UI framework in Zig: Blinky says what is in each row, and gpuzi
draws it with a real font. It shows how the public view is used from another project, with nothing but `blinky.h`.

`src/model.zig` has all the calls to Blinky, and `src/main.zig` the window. It does not save: `examples/terminal.c` does.

It is a project of its own, and nothing else in this repository needs gpuzi or builds this. It was made with gpuzi
`2131eb6`, which has to be in `build/gpuzi`:

```sh
mkdir -p build/gpuzi && git -C ../gpuzi archive 2131eb6 | tar -x -C build/gpuzi
cd examples/window
zig build test
zig build -Doptimize=safe --prefix ../../build/window
../../build/window/bin/blinky_window FILE
```

The tests use it without a screen: they write, click and select, and look at what the graphics card would draw.

- The width of a letter comes from the font: gpuzi lays out 100 of them that nobody sees, once, and the view gets it.
- Letters of ASCII go together in one text for each row, with a part for each colour. A tab ends it, and each letter that
  is not ASCII has a place of its own, so what comes after it is where the view says, whatever its font is.
- The app has no tables to split the letters of a text: `blk_text_grapheme_after` says where each one ends, and
  `blk_view_box_get` where it goes. That works because the rows have only text of the document. With hints or shown blanks,
  a byte of a row is not a byte of the text.
- `blk_editor_copied` says what is copied. The parts stay in the app, because the clipboard has only the text, and a text of
  more than 1 MiB is neither copied nor cut.
- gpuzi scrolls, and the view is told which rows are on the screen.

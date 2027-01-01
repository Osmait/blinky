# In a web page

This is the core alone, for who paints by itself. **An editor that is ready is in [An editor in a page](page.md)**, in the same
package.

The package for the web is a module of WebAssembly with the core and its grammars, and some files of JavaScript that a page
loads as they are, with their types. It has no dependencies, and needs no bundler.

```sh
cmake --workflow --preset wasm      # The smallest one, in build/wasm/web.
cmake --workflow --preset wasm-fast # The fastest one, in build/wasm-fast/web.
```

They need CMake, Ninja, and a `clang` with its `wasm-ld`, which many systems have in another package, `lld`; the one of Apple
does not write WebAssembly. `node` is for the tests, and without it they are skipped.

Copy that folder beside your page, or install it as `@osmait/blinky` ([how](page.md)). `examples/web/` opens and saves files with the editor of the package, and
`build/wasm/page` has it ready to be served:

```sh
python3 -m http.server --directory build/wasm/page
```

## Which build

**Take `wasm`, the smallest one.** A key and a frame take the same in both. `wasm-fast` is 14 to 23% faster in what goes over
thousands of lines, and has some 60 KB more to load. It is for a page where files are long and commands go over all of them.

| Languages | `wasm` | With gzip | `wasm-fast` | With gzip |
| --- | --- | --- | --- | --- |
| All 95 | 2,870 KB | 719 KB | 3,104 KB | 777 KB |
| HTML, CSS and JSON | 1,349 KB | 462 KB | 1,583 KB | 519 KB |

The languages weigh more than the build, so say which ones you need. The names are the ones of the files of `grammars/`:

```sh
cmake --preset wasm "-DBLK_WEB_LANGUAGES=html;css;javascript;json"
cmake --build --preset wasm
```

A language that is not there has no colours, also inside of another one, as a script in HTML.

These are milliseconds in node 24, in December 2026, with 10,000 lines of JavaScript and the languages all in. Each one is
the median of three runs, in a computer that was doing other things too:

| | `wasm` | `wasm-fast` |
| --- | --- | --- |
| Loading the module | 113 | 96 |
| Opening the text | 1.3 | 1.2 |
| Colours, brackets and folds of all of it | 83 | 64 |
| Indenting all the lines | 98 | 82 |
| Commenting all the lines | 101 | 86 |
| A letter with 9,988 cursors | 114 | 98 |
| A letter with one cursor, and its frame | 0.6 | 0.6 |
| Scrolling one screen, and its frame | 0.9 | 0.9 |

A key makes all of the row where it is again, so in a long line it takes more: some 5 ms with its frame in 5,000 bytes of
code, 9 ms in 10,000, and 1 ms in 10,000 bytes without colours. They are the least of 20 keys, in three runs of `wasm`.

## A text, an editor and its view

`load` takes the module that is beside `blinky.js`, or the address, the bytes or the answer of `fetch` that you give. What
comes back opens documents:

```js
import { load, themed } from "./blinky/blinky.js";

const blinky = await load();
const text = "function hello(name) {\n    return name;\n}";
const language = blinky.languageOf("hello.js"); // By its name, or null.
const file = blinky.open(text, { language });
const editor = file.editor({ width: 600, height: 400, rowHeight: 20, letterWidth: 8 });
```

An editor has its view here: all that `viewSettings` takes is of the screen. For a font whose letters are not all the same,
give `measure`, a function that says the width of one letter.

A document asks for more memory when its text needs it, and makes again what depends on its size, so nothing of
[Memory and limits](memory.md) is for the page. Only `lines` has to be known before: if a text will have many more lines
than when it was opened, say how many.

## Commands

Each command of the editor has the name that it has in `blinky.h`: `BLK_DO_WORD_LEFT` is `wordLeft`. What it answers is a
word, and `ok` is the good one:

```js
editor.select([{ cursor: file.placeOf({ line: 0, column: 22 }) }]);
editor.type("\nconst a = [1"); // As the keyboard: Enter indents, and a bracket closes.
editor.run("lineEnd");
editor.run("type", { text: ";", keyboard: true });
editor.run("wordLeft", { selecting: true });
console.log(file.lineText(1), editor.run("redo"));
```

A place is a number of bytes of the text in UTF-8, and not of a string of JavaScript. `placeOf` and `positionOf` go from one
to the other, with lines and columns.

## Painting

`frame` has the rows that are on the screen, in pixels. `themed` looks for the colour of a type by its longest start, as
Monaco does:

```js
const theme = { keyword: "purple", number: "green", "keyword.other": "blue" };

function paint() {
    const frame = editor.frame();
    for (const row of frame.rows) {
        const letters = row.content.pieces.map(({ text, type }) => {
            const colour = themed(theme, type);
            return colour === undefined ? text : `<${colour}>${text}</>`;
        });
        console.log(row.top - frame.scrollTop, letters.join(""));
    }
}
paint();
```

- `content` of a row is **the same object** while nothing that is painted in it changes. Keep what you made for each one in
  a `Map`, and most of the times there is one row to make.
- Tabs are a piece by themselves, and its `width` says how many pixels they take. Paint it so, as with
  `display: inline-block` and that `width`, and not with the `tab-size` of the browser: its tab stops are not in the same places
  after a letter that is not as wide as a column, nor in a row that goes on from the one before. Any other piece has `width: null`.
- `selections`, `cursors` and `guides` of the frame have their pixels too. `looks` of a piece are the names of your marks,
  and `bracket1` to `bracket6` for the brackets by how deep they are.
- The keyboard is a `textarea` that nobody sees, and what comes from an input method are `composeStart`, `compose` and
  `composeEnd`. Browsers do not agree: in Safari the text that was chosen is only in the `data` of `compositionend`, and the key
  that chose it comes after, with `keyCode` 229, which is not a key of the editor. If that `data` is empty, look at the textarea: Escape took the
  word out of it, and if the focus went away the word is still there, and stays. On a Mac, an accent of a letter that is held
  goes in place of that letter. `web/editor.js` has all of it.
- `unitsBefore` of a `compose` takes away what is before each cursor, whatever it is. While a word is written, the page may show
  another text, or change this one or its cursors, as when a server answers. So keep where the word is, and look before each
  `compose`: the editor is the one where it started, and the word is still there, just before the cursor. `document.changes()` says where
  the edits of others were. If it is not, that word ended: `composeEnd`, and what comes goes in with an `unitsBefore` of zero. Give the textarea
  another `value` then, out of `compositionupdate`, and the browser tells the input method that its word ended.

## Text from right to left

Arabic and Hebrew need `bidi: true` when the editor is opened, which takes some 350 KB. `direction` says to which side the
lines go: `fromLeft`, `fromRight`, or `byText`, which looks at the first letter of each one. Then a row with such letters has
`runs`, from the left of the screen, and a page paints them in place of `pieces`:

```js
const both = blinky.open("say שלום (3)");
const view = both.editor({ bidi: true, direction: "byText", letterWidth: 10 });
for (const { left, width, isFromRight, pieces } of view.frame().rows[0].content.runs) {
    const letters = pieces.map(({ text }) => text).join("");
    console.log(left, width, isFromRight ? "rtl" : "ltr", `'${letters}'`);
}
view.close();
both.close();
```

- Put each run in an element with its `left` and its `width`, with `direction: rtl` if it `isFromRight` and always with
  `unicode-bidi: bidi-override`. The browser shapes its letters and turns its brackets around, and does not order them again.
- A selection and a mark may be in several places of such a row, so `selections` and `decorations` have more boxes for one.
  If `goesOn` is true the line break is selected too: it goes to the right, or to the left in a row that `isFromRight`.
- `left` of a row is not for its runs: each one has its own.
- A line from right to left starts at the right side of the view, and so does a cursor there. Paint that one before the side.
- `measure` gives the width of a letter alone, and in Arabic a letter beside others may be narrower or wider. In a font whose
  letters are all the same there is no difference. In another one a word may end before its place or after it.

[Text from right to left](direction.md) says the rest.

## What is left for later

A long text gets its colours, its folds and its matches little by little. Call `rest` when the page has nothing to do. It
works for some milliseconds, and answers true when there is nothing left:

```js
let resting = 0;
function restNow() {
    if (!editor.rest(4)) resting = setTimeout(restNow); // And paint again.
}
restNow();
```

Find goes on there too. `findState` says how many matches there are. While all is replaced nobody else edits: a command is
`busy`, and nothing of it is done, so do it again later, as `web/editor.js` does with what is typed:

```js
editor.find({ text: "NAME", replacement: "who", looping: true });
while (!editor.rest()) continue; // A page would use `restNow`.
console.log(editor.findState().count, "matches");
editor.findDo("replaceAll");
while (!editor.rest()) continue;
console.log(file.lineText(0));
```

## Marks, snapshots and saving

A mark follows its text ([Marks and decorations](marks.md)), and `look` is any name, which comes back in the frames. A
name stays in the module for good, some tens of bytes, so give a name to each kind of mark, or to each problem of a file,
and not a new one each time that the same marks are made again. A
snapshot is the text as it was. `file` gives the bytes to save, with the line breaks and the mark that the text had. A
snapshot gives them too, as they were then, so save one if saving takes some time. If `wasReplaced` is true the text was not
UTF-8, and what could not be read is a `U+FFFD` now: tell it before somebody saves it. The same if `isMixed` of `info()` is
true: its lines ended in more than one way, and all of them are saved with `newline`.

```js
const mark = file.mark({ look: "error", start: 0, end: 8 });
const before = file.snapshot();
file.edit([{ start: 0, text: "async " }]);
console.log(JSON.stringify(file.markPlace(mark)), before.lineText(0) === file.lineText(0));
before.release();
console.log(file.file().length, "bytes");
```

## Closing

JavaScript does not know when a text of the module is of no use any more. Close what you open, the editors first, and stop
what would call them later. Closing twice, or using what is closed, is an error with the `code` `closed`:

```js
clearTimeout(resting);
editor.close();
file.close();
console.log(blinky.memory().used > 0);
```

## What to know

- With the usual 10,000 cursors a document reserves 30 MiB, and each editor 39 MiB more. Some 23 MiB of all of it are really
  used. A module has 4 GiB, so some 55 documents with an editor fit, and the next one is an error with the `code`
  `outOfMemory`. With `cursors: 1000` they are 11 and 34 MiB, and some 90 fit.
- The memory of a module only grows. What is closed serves for the next one.
- About four editors with find fit over one document: each one is up to six of the 32 objects that may follow it.
- All of it works in the thread of the page. To have it in another one, load the package in a worker.
- A mistake inside of the module stops it for good: each call after it throws the same error, whose `code` is `failure` and
  whose message has the condition. Only what reads a text still answers: `text`, `lineText`, `file` and `info` of a document
  and of its snapshots. So give the bytes of `file` to who wrote them, in another file and not over the one that they have,
  as something may be wrong in them, and load the module again.
- What `measure` throws goes out when the call that asked is over, and that letter has the usual width until `measure` is
  given again.
- Proposals and language servers are not in the package. An app that needs them adds its own functions in C beside `web/`,
  over the same `blinky.h` ([Proposals and language servers](servers.md)).
- The names may still change ([What is stable](stable.md)).

```output
    const a = [1]; nothingToDo
0 <purple>function</> hello(name) {
20     <purple>const</> a = [<green>1</>];
40     <purple>return</> name;
60 }
0 40 ltr 'say '
40 10 rtl ')'
50 10 ltr '3'
60 60 rtl 'שלום ('
2 matches
function hello(who) {
{"start":0,"end":14} false
64 bytes
true
```

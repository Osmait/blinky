# An editor in a page

`@osmait/blinky/editor` puts an editor in an element: it paints, and has the keyboard, the mouse, telephones, input methods, the
clipboard, a box to find, and what a screen reader needs. For an app that paints by itself there is
[the core alone](web.md).

## The first one

The package is not in the registry of npm yet. `cmake --workflow --preset wasm` makes it in `build/wasm/web`
([what it needs](web.md)), and `npm pack` there makes the file that a project installs:

```sh
npm install ./osmait-blinky-0.8.0.tgz
```

The page has an element with a height, and a script:

```html
<!doctype html>
<html lang="en">
<title>My page</title>
<div id="code" style="height: 300px"></div>
<script type="module" src="./main.js"></script>
</html>
```

And this is `main.js`:

```js
import { create } from "@osmait/blinky/editor";

const editor = await create(document.getElementById("code"), {
    text: "function hello(name) {\n    return name;\n}\n",
    language: "javascript",
});
```

That is all. `npx vite` shows it, and `npx vite build` makes the files for a server.

**Without a bundler**, copy the folder `node_modules/@osmait/blinky` beside the page and write `"./blinky/editor.js"` in place of
`"@osmait/blinky/editor"`. A page that is opened as a file, without a server, cannot load modules: any server will do.

## The text

`text` is all of it, to read and to change. What changes it is one step for undo. `change` comes after each change, also
the ones of the keyboard:

```js
const stop = editor.on("change", () => console.log("now it has", editor.text.length, "letters"));
editor.text = "let a = 1;\n";
editor.run("undo"); // Any command of the core, by its name.
stop();
console.log(editor.text.split("\n")[0]);
```

Reading `text` copies all of it, so an app that saves does it some time after the last change, and not in each one.

An app may change the text, move the cursors or show another file at any moment, also while an input method writes a word. An edit in
another place leaves the word as it is. If the word is not before the cursor any more, it ends where it was, and the next letters go where the
cursor is now. Nothing else goes away.

| Event | When |
| --- | --- |
| `change` | The text changed |
| `frame` | It was painted. The cursors, or what is on the screen, may be others |
| `focus`, `blur` | The keyboard came, or went away |
| `refused` | A command could not be done, and `result` says why |
| `failure` | A mistake inside of the module. Only `text` answers from then on: save it apart, and call `create` again |

## Options

They go in `create`, and `options` changes them later. The package has all of them, with their types, in `editor.d.ts`.

```js
editor.options({
    readOnly: false,
    wrap: true, // Or "narrow": only where the element is narrow, as in a telephone.
    lineNumbers: false,
    tabSize: 2,
    label: "The query", // What a screen reader calls it.
    keys: {
        "Ctrl+Enter": (one) => console.log("send", one.text.length),
        "Ctrl+l": null, // Of the browser.
        "Ctrl+Shift+D": "duplicate",
    },
});
```

- The keys are the ones of [Which key does what](keys.md). `Ctrl` is Cmd on a Mac.
- `path: "main.py"` in `create` chooses the language by the name of the file, and `editor.language = "python"` changes it.
- `words` in `create` says in another language what the editor says. `WORDS` has the ones that it needs.
- With fewer `cursors` than 10,000 each editor takes less memory: a page with many of them gives `cursors: 500`.

## Colours and letters

Without anything else they are the ones of the package, light or dark by the `color-scheme` of the page. Each one is a variable
of CSS, in the element or in anything that it is in:

```html
<style>
    :root { color-scheme: light dark; }
    #code { --blinky-size: 15px; --blinky-row: 22px; --blinky-font: "Fira Code", monospace; --blinky-keyword: #b3339b; }
</style>
```

The names are `back`, `text`, `dim`, `selection`, `match`, `match-current`, `guide`, `cursor`, `comment`, `keyword`, `type`,
`string`, `number`, `operator`, `name`, `function`, `invalid`, and `bracket1` to `bracket3`. A theme can go from the script too:

```js
editor.options({ theme: { scheme: "dark", colours: { keyword: "#ff79c6", back: "#282a36" } } });
```

If a class of the page changes the font of an editor that is there already, call `editor.resize()`. The size of the element
needs nothing.

## In a component

`create` answers later, when the module is there, and a component may leave before that. So what is destroyed is what it
answers:

```js
function mount(element, options) {
    const made = create(element, options);
    return () => made.then((one) => one.destroy());
}

const unmount = mount(document.body.appendChild(document.createElement("div")), { text: "another" });
await unmount();
```

For React there is [a component](#in-react). In Svelte this is an action, and in Vue `onMounted` and `onUnmounted`. The element is of the editor: the framework
puts nothing in it. All the editors of a page share one module, which is loaded once.

## In React

`@osmait/blinky/react` is a component, for React 18 or later, which is the one of the app:

```jsx
import { useState } from "react";
import { createRoot } from "react-dom/client";
import { Blinky } from "@osmait/blinky/react";

function App() {
    const [text, setText] = useState("let a = 1;\n");
    return <Blinky text={text} onChange={setText} language="javascript" options={{ tabSize: 2 }} style={{ height: 300 }} />;
}

createRoot(document.getElementById("root")).render(<App />);
```

- When `text` is another one, as after a formatter or a button, only what is not the same changes, in one step of undo, and the cursors stay in their
  text. A text that `onChange` gave does nothing when it comes back, so it may come late.
- `text` does not stop who writes: that is `options={{ readOnly: true }}`. Without `text`, or without `onChange`, the editor has its own.
- `ref`, and `onReady`, give the editor of this page, with all that it has. `ref` is null until the module is there.
- For another file give another `key`, as `<Blinky key={path} ... />`: it is another editor, with its own undo.
- `options` are the ones of `create`. The ones that `editor.options` takes may change. If one is taken out, `theme`, `readOnly`, `wrap`, `lineNumbers`,
  `find` and `keys` are as usual again, and the others stay: say their value.
- If the module does not come, `onError` has the error, or the nearest boundary of errors.
- `onChange` copies all the text each time. With a text of many MB, leave it out and read `text` of the editor when you save.
- In a server it is an empty `div`. The rest of its properties, as `className` and `style`, go to that `div`, which needs a height.

## Several files

An editor may have many texts, as tabs do, each one with its cursors and its undo. `open` makes one that nobody sees yet, and `show`
puts it in the place of the one that is there, which it answers:

```js
const other = editor.open({ text: "print(1)\n", path: "main.py" });
const first = editor.show(other);
console.log(editor.language);
editor.show(first);
editor.close(other);
```

## The rest of the core

`editor.core` is the editor of [In a web page](web.md), and `editor.core.document` its text, with marks, snapshots and all that is
there. `act` does something with it and paints:

```js
editor.act((core) => {
    core.document.mark({ look: "error", start: 0, end: 8 });
    core.select([{ cursor: core.document.placeOf({ line: 1, column: 4 }) }]);
});
console.log(editor.core.selections.length, "cursor");
```

`error`, `warning` and `information` have a look in the package. Any other name is the class `bk-look-` and it, for a style of the page.

## The module

The editor is a file of WebAssembly, `blinky.wasm`, of 2.9 MB, or some 720 KB if the server compresses it. It is looked for beside the
script of the package. If a tool moves one and not the other, the error says so.

| With | What to do |
| --- | --- |
| A page without a bundler, Vite 8, and what Vite 7 builds | Nothing |
| The server of Vite 7 while you work | `optimizeDeps: { exclude: ["@osmait/blinky"] }` in `vite.config.js` |
| esbuild, `bun build` | Copy `node_modules/@osmait/blinky/blinky.wasm` beside the script that they write |
| Anything else | Put the file where you want, and say its address: `create(element, { source: "/files/blinky.wasm" })` |

`source` takes an address, the bytes, the answer of `fetch` or a module that is compiled already. The other build, larger and faster over
long files, is `import { fast } from "@osmait/blinky/fast"` and `source: fast`. [Which build](web.md) has the numbers, and how to make a smaller
one with only your languages.

A page with a `Content-Security-Policy` needs `'wasm-unsafe-eval'` in `script-src`. Its styles need nothing.

## Leaving

`destroy` gives back its memory and leaves the element empty. Nobody else does it: JavaScript does not know that a text of the
module is of no use any more.

```js
editor.destroy();
console.log(document.getElementById("code").childNodes.length);
```

## What it does not do

The keys of Vim, proposals and language servers are not in the package. In a telephone a finger puts the cursor and moves the text,
and does not select. The element decides the height: the editor does not grow with its text.

```output
now it has 11 letters
now it has 42 letters
function hello(name) {
python
1 cursor
0
```

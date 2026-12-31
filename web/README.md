# Blinky

A code editor for a page. Its core is written in C, behaves like Monaco, the editor of VS Code, and comes as a module of
WebAssembly, with the colours of 95 languages. It has no dependencies.

```html
<div id="code" style="height: 400px"></div>
<script type="module">
    import { create } from "blinky/editor";

    const editor = await create(document.getElementById("code"), {
        text: "function hello(name) {\n    return name;\n}\n",
        language: "javascript",
    });
    editor.on("change", () => console.log(editor.text));
</script>
```

The element needs a height. The colours follow the `color-scheme` of the page, and each one is a variable of CSS, as
`--blinky-keyword`.

| What to import | What it is |
| --- | --- |
| `blinky/editor` | An editor in an element: the keyboard, the mouse, telephones, input methods, the clipboard, screen readers, and a box to find |
| `blinky` | Only the core, for who paints in another way. It also works in node and in a worker |
| `blinky/fast` | The address of a larger module, 14 to 23% faster over long files: `create(element, { source: fast })` |

- [An editor in a page](https://osmait.github.io/blinky/docs/guide/page.html): from nothing to an editor, with bundlers and
  frameworks, the colours, the keys, and saving.
- [The core in a page](https://osmait.github.io/blinky/docs/guide/web.html): commands, frames, marks and snapshots.

## The module

A page loads one file of WebAssembly, of some 720 KB if the server compresses it. Browsers, node, Vite and webpack find it by
themselves. With a tool that does not, say where it is:

```js
import address from "blinky/blinky.wasm?url"; // As the tool gives the address of a file.
const editor = await create(element, { source: address });
```

The API may still change before 1.0. MIT license; what others made is in `THIRD_PARTY_NOTICES.md`, which an app that carries this has
to keep.

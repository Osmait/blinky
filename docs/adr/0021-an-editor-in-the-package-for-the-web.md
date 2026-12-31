# 0021: The package for the web has an editor, and goes to npm as it is

- Status: accepted on December 31, 2026
- Changes: the first point of "What was left out" of ADR 0015
- Code: `web/editor.js` and the files beside it, `web/package.json.in`, `tests/web/editor.mjs`, `tests/web/package.mjs`

## Context

ADR 0015 left **the words of the DOM** out of the package: it painted nothing and read no keys, and `examples/web/` showed how an
app does it. Then the web site needed an editor too, and wrote its own. So there were two of them, of some 500 lines each, with
the same parts: the rows, the keyboard, the input methods, the clipboard, the mouse. Each one had something that the other one
lacked. The one of the example had text from right to left and very long files, and the one of the site had telephones, screen
readers and fonts that come late.

Whoever adds the package to a page has the same 500 lines to write before the first key, and these are the lines where it is easy
to be wrong: a telephone that deletes nothing, an accent that is written twice, a Tab that nobody can leave.

ADR 0015 said when to look at it again: "if a second app needs a different layer, what both have goes here".

And nobody had used the folder of the build as a dependency of a project with a bundler.

## Decision

1. **`@osmait/blinky/editor` is an entry of the package.** `create(element, options)` puts an editor in an element of a page. `@osmait/blinky`
   alone is as before: it knows nothing of a page, and works in node and in a worker.
2. **The site and the example use it**, and have no painting of their own. What one of them needs and the other one does not is
   an option, or a style.
3. **It decides nothing about code.** What a key does is a command of the core, and what is on the screen is its frame. What is in
   JavaScript is only what a browser has: elements, events and fonts. The rule of ADR 0015 stays: what starts to decide goes to C.
4. **The colours are CSS variables**, `--blinky-...`, with a light and a dark one by the `color-scheme` of the page. The styles go in
   by themselves, as a sheet that the script makes (`adoptedStyleSheets`), so there is no file of CSS to import, and a page that
   refuses styles in its HTML (`style-src`) takes it.
5. **It is in the page and not in a shadow tree.** An app paints its own marks with its own styles, and a class is enough for that.
   Its names start with `bk-`. An editor may be put inside of the shadow tree of an app.
6. **One module for all the editors of a page**, which is asked for with the first one. After a failure the next one asks for
   another.
7. **What it lacks is reached from it.** `core` is the editor of `@osmait/blinky`, with all its commands, and `act` does something with it
   and paints.

8. **Its name in npm is `@osmait/blinky`.** The owner chose it on December 31, 2026. Nobody can take a name inside of the scope of
   somebody else, and nobody asked the registry about any. A package with a scope is private unless it says another thing, so
   `publishConfig` does.

### How the module is found

`new URL("./blinky.wasm", import.meta.url)`, which browsers, node, Vite and webpack understand, and nothing else by default. An app
may give another address, the bytes, the answer of `fetch` or a module that was compiled. In node the file is read from the disk.
What comes and is not a module, as the page of a server that answers always the same, says what came and what to do.

`@osmait/blinky/fast` is only the address of the other build. A bundler carries that module if an app imports it, and not in any other
case. So both builds are in the package, which takes twice as much in the disk of who develops, and nothing more in a page.

## What was left out

- **The keys of Vim, proposals and the client of language servers.** The module does not have them. The report of the work of
  December 31, 2026 has what Vim would take.
- **Selecting with a finger**, and the menu of the right button. The system does both for the letters of a page, and here the ones
  that it sees are not the text.
- **A height of its own.** The element has one, as with a picture. An editor that grows with its text is an option for later.
- **Components of React, Vue and the others.** `create` and `destroy` are what one of them needs, and the guide has one in ten lines.
  ADR 0027 has the one of React.
- **The module inside of the JavaScript**, in base 64: it is a third larger, and it is read twice.
- **Publishing it.** `private` of `package.json` stops `npm publish` until the owner takes it out.

## How it is checked

- `web_editor` puts it in a page with nothing else, in Chromium: the keyboard, input methods, the clipboard, a finger, a screen
  reader, two editors at once, one that is destroyed before it is ready, and a page that refuses styles.
- `web_package` packs the folder with `npm pack`, unpacks it in a project, and uses it from there by its name, also in a worker.
  Nothing else may be in it, and each address of `exports` has to be there.
- The example and the site have the tests that they had.
- Bundlers and TypeScript are not in this repository (ADR 0015, point 3). `docs/by-hand.md` has what was tried with them, and how.

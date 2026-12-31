# 0027: A component for React in the package for the web

- Status: accepted on December 31, 2026
- Changes: the point about components of "What was left out" of ADR 0021
- Code: `web/react.js`, `web/react.d.ts`, `tests/web/react.mjs`

## Context

ADR 0021 left the components out, as `create` and `destroy` are what one of them needs. That is so for an editor that is put once. An app of React
has its text in its state, and there the ten lines of the guide are not enough: the strict mode mounts twice, a text comes back
after the next letter was typed, and options are another object each time.

The owner asked for it, and approved `react`, `react-dom` and their types for the tests of this computer.

## Decision

1. **`@osmait/blinky/react` has one component, `Blinky`.** `text`, `language`, `options`, `onChange`, `onReady` and `onError`, and the rest goes to
   its `div`. `ref` is the editor of `@osmait/blinky/editor`, so what the component does not have is there.
2. **React is an optional peer dependency.** npm installs nothing for who does not use it, and no other file imports this one. Its types take the ones
   of React from the app.
3. **`text` is not a lock.** When it changes, the editor changes. When a person writes, the editor changes first and `onChange` says it. A text
   that `onChange` gave and comes back, late or not, does nothing: putting it would take away the letters that were typed meanwhile. An app that
   wants nobody to write uses `readOnly`.
4. **Only what is not the same is changed**, between the first letter and the last one that are others, in one step of undo. The cursors go with their
   text, and one that was inside goes to its line and column. This is of `editor.text`, so any app has it.
5. **Options are compared by what they have**, and not by being the same object, and the functions of `keys` are the last ones. So options that are written
   in the JSX cost nothing each time.
6. **In a server it is an empty `div`.** Nothing touches the page before an effect, and the file starts with `"use client"`.
7. **No JSX in the package**, as nothing compiles it.

## What was left out

- The text in the HTML of a server: it would be painted twice, with other letters.
- React 17 and older. It says 18 or later, and only 19.3.1 was tried.
- Vue, Svelte and the others. The guide has what they need.

## How it is checked

`web_react` puts it in a page with the strict mode of the build for development, and in a server with `react-dom/server`. It needs React, which is not in
this repository: `BLK_REACT` says the folder of `node_modules` that has it, or it is looked for in `build/try/react`. Without it the test says that it
is skipped, in CI too, as nothing of others is installed there.

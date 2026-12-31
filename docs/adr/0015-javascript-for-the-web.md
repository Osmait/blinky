# 0015: A package for the web, with JavaScript in three folders more

- Status: accepted on December 24, 2026
- Plan: phase 8, T21, and E5 in ADR 0007
- Code: `web/`, `examples/web/`, `tests/web/`, `cmake/web.cmake`
- Later: on December 31, 2026 `site/` joined the folders of point 2. It is the web site, with the tool that makes it

## Context

ADR 0007 decided that a page can use the core: a module brings its own allocator, and JavaScript learns the structs
from `blk_layout_json`. But what there was for the web was `libblinky.a`. Each app had to write the same three things
before its first key: the memory, a layer in C, and the JavaScript that reads the structs.

The rule of this repository is that no tool is a script, and that only `oracle/` has JavaScript, to read Monaco. A page
speaks JavaScript, so a package for it has to have some.

## Decision

1. **The package has as little JavaScript as it can.** The loops that every app needs are in C, where the sanitizers see
   them. What is in JavaScript only passes numbers and texts, and gives names: two files, that a page loads as they are.
2. **JavaScript may also be in `web/`, `examples/web/` and `tests/web/`, and nowhere else.** There it is `.js`, `.mjs`, or
   `.d.ts` for the types. No TypeScript that has to be compiled, no shell and no Python. `tidy` checks it by those names:
   `script_language`, with samples that break it.
3. **No dependencies**, as in the core: no bundler, no `npm install`, no framework of tests. Node runs the tests with what
   it has inside, and a browser is told what to do through its own pipe.
4. **Node and Chromium are not needed to work here.** Without them their tests are skipped, and say so.
5. **The layer in C is an app.** It includes `blinky.h` and nothing of `src/`, so it cannot do what others cannot.
6. **The names are the ones of `blinky.h`**, and come from the module: `BLK_DO_WORD_LEFT` is the command `wordLeft`. A
   test compares them with `blinky.d.ts`.
7. **Two builds**, with the same files around: `wasm`, the smallest, and `wasm-fast`, the fastest. Both have SIMD.
   `docs/guide/web.md` says which one to choose, with what was measured.
8. **The app says which languages go in**, when it builds: `BLK_WEB_LANGUAGES`. All of them are more than half of the
   module, and a page that opens three kinds of file does not have to load 95.

The module has two imports, and ADR 0007 had none. `measure` is there because only the page knows its font, and going
out to ask is simpler than ending each command in the middle. `fail` is there because a module that only stops says
nothing of why.

## What was left out

- **The words of the DOM.** The package paints nothing and reads no keys: an app does, and `examples/web/` shows how.
  [ADR 0021](0021-an-editor-in-the-package-for-the-web.md) changed this: there is an entry that does.
- **Proposals and the client of language servers.** A page that needs them writes its own functions in C beside these
  ones, as the layer is made of the same calls as any app. They come here when somebody needs them.
- **Threads.** A page that wants the core in another thread loads the package in a worker, whole.
- **Publishing it.** The folder of the build is a package that npm would take, but nobody sends it anywhere.

## When this is looked at again

If the JavaScript of `web/` starts to decide something, it goes to C. And if a second app needs a different layer, what
both have goes here.

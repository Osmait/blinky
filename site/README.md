# The web site

A home page with a real Blinky inside, all the documentation, and the same as plain text for agents. It is made of static files,
which any server can give, also from a folder such as `/blinky/`. Nothing here goes in an app.

`build.mjs` makes it from the Markdown of `docs/`, which stays the only source of what the pages say. It needs node and the package for the
web, and nothing else: no packages of npm, and nothing from another server.

## To build it and see it

```sh
cmake --preset wasm && cmake --build --preset wasm
node site/serve.mjs build/wasm/site
```

The page is then at `http://127.0.0.1:8000/`. While working on it, this is faster, and leaves the site in `build/site`:

```sh
node site/build.mjs
node site/serve.mjs build/site 8000 /blinky/
```

The last word is the only folder where the server has it, as in GitHub Pages. Without it the site is at the root.

| Option of `build.mjs` | What it says | The usual |
| --- | --- | --- |
| `--package` | The folder of the package for the web | `build/wasm/site-package` |
| `--out` | Where it goes. The folder is emptied first, but only if this made it | `build/site` |
| `--address` | Where the site will be. `llms.txt`, the site map and the picture for links need it whole. The pages do not | `https://osmait.github.io/blinky/` |

## What is where

| Path | What |
| --- | --- |
| `words.mjs` | All that the home page says, and the files that its editor opens. Each number has its page beside |
| `site.css` | The colours, the fonts and the code, for every page |
| `home/` | The home page, and its picture for links |
| `editor/` | The files and the buttons of the editor, which is the one of the package for the web, `@osmait/blinky/editor` |
| `docs/` | The styles and the script of the documentation |
| `lib/pages.mjs` | Which pages of the repository are in the site. A new page of the guide enters by itself, from the list of the guide |
| `lib/` | Markdown to HTML, and the colours of the code, which Blinky gives |
| `fonts/` | The fonts, cut to the letters that are used, with their license |
| `tests/` | `files.mjs` needs no browser, and `page.mjs` does |
| `picture.mjs` | Takes the picture for links again, after a change of the first screen |

## How it is tested

```sh
ctest --test-dir build/wasm -R "^site_" --output-on-failure
```

`site_files` looks at the files, and `site_editor`, `site_light`, `site_dark` and `site_reading` need `CHROMIUM` to say where a browser is, or they are skipped and say so.
Nobody has tried it with a screen reader yet: the tests only look at what one is given.

## What it weighs

The home page asks for some 640 KB: 555 are Blinky with the grammars of 14 languages, which comes compressed, and 87 are the rest, with its
fonts. The page is read at once, with a picture of the editor in its place, and the module comes only when the editor is near the screen. From
a server in the same computer, a Ryzen 5 5600X, somebody can type after 0.1 to 0.8 seconds, on December 31, 2026. `tests/page.mjs` says both
numbers again each time, and fails over 700 KB.

A page of the documentation does not ask for the module. The index of the search, 620 KB, or 195 if the server compresses, comes when
somebody goes to the box.

## What it does without

- Without JavaScript all can be read. The editor is a picture that says so, and there is no search.
- The editor has no keys of Vim, because the package for the web does not have that module.
- The wheel and the finger move the page, and not the editor, until somebody goes in it. Esc and then Tab leave it.
- A font that comes after the first tenth of a second waits for the next page. If it changed the letters then, the page would move.

## Publishing it

`.github/workflows/pages.yml` makes the site of `main`, tries it and publishes it in https://osmait.github.io/blinky/. It never starts by
itself: `gh workflow run pages.yml`, after a change that somebody should see there.

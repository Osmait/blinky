# The web site

A home page with a real Blinky inside, all the documentation, and the same as plain text for agents. It is made of static files,
which any server can give, also from a folder such as `/blinky/`. Nothing here goes in an app.

`build.mjs` makes it from the Markdown of `docs/`, which stays the only source of what the pages say. It needs node and the package for the
web, and nothing else: no packages of npm, and nothing from another server.

## To see it

```sh
cmake --preset wasm && cmake --build --preset wasm
node site/serve.mjs build/wasm/site 8000
```

The build makes the site too. While working on it, this is faster, and leaves it in `build/site`:

```sh
node site/build.mjs
node site/serve.mjs build/site 8000
```

| Option of `build.mjs` | What it says | The usual |
| --- | --- | --- |
| `--option` | Which design, `a`, `b` or `c`. Without it, the three are made, each one a whole site in `options/`, with a page to choose from | The three |
| `--package` | The folder of the package for the web | `build/wasm/site-package` |
| `--out` | Where it goes. The folder is emptied first, but only if this made it | `build/site` |
| `--address` | Where the site will be. The links of `llms.txt`, the site map and the picture for links need it whole | `https://osmait.github.io/blinky/` |

## What is where

| Path | What |
| --- | --- |
| `words.mjs` | All that the home page says, and the files that its editor opens. Each number has its page beside |
| `options/` | The designs: the home page, `theme.css` with the colours and fonts that the documentation takes too, and the picture for links |
| `editor/` | The editor: the painting, the keyboard, the mouse and the finger over the package for the web |
| `docs/` | The styles and the script of the documentation |
| `lib/pages.mjs` | Which pages of the repository are in the site. A new page of the guide enters by itself, from the list of the guide |
| `lib/` | Markdown to HTML, the colours of the code, which Blinky gives, and what the home pages share |
| `fonts/` | The fonts, cut to the letters that are used, with their license |
| `tests/` | `files.mjs` needs no browser, and `page.mjs` does. The preset `wasm` runs them |
| `picture.mjs` | Takes the pictures for links again, after a change of a design |

Once a design is chosen, the other two folders of `options/` and their fonts can go.

## What it weighs

The home page asks for some 640 KB: 555 are Blinky with the grammars of 14 languages, which comes compressed, and 85 are the rest, with its
fonts. The page is read at once, with a picture of the editor in its place, and the module comes only when the editor is near the screen. From
a server in the same computer, a Ryzen 5 5600X, somebody can type after 0.1 to 0.8 seconds, on December 31, 2026. `tests/page.mjs` says both
numbers again each time, and fails over 700 KB.

A page of the documentation does not ask for the module. The index of the search, 620 KB, or 195 if the server compresses, comes when
somebody goes to the box.

## What it does without

- Without JavaScript all can be read. The editor is a picture that says so, and there is no search.
- The editor has no keys of Vim, because the package for the web does not have that module.
- The wheel and the finger move the page, and not the editor, until somebody goes in it. Esc and then Tab leave it.

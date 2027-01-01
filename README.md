# Blinky

The core of a code editor, as a library in C11. An app gives it commands and memory, and gets back the rows to paint. It
behaves as Monaco, the editor of VS Code, and it draws nothing.

**It is for** who writes an app with a code editor inside, in C or in a language that calls C, and paints with something of
its own: a window, a terminal, a game, a web page.

**It is not for** who wants an editor that is ready to use, or a widget to drop in a page. For that there are VS Code and
Monaco.

**State: version 0.8.** All that is below works and is tested, but few apps have used it, and the API may still change until
1.0. [What is stable](docs/guide/stable.md) says which part may change, and [CHANGELOG.md](CHANGELOG.md) how to move.

## What it has

| Part | What it does |
| --- | --- |
| Text | Documents in UTF-8, undo, snapshots for other threads, places that follow the text, search |
| Editing | Many cursors, brackets that close, indentation, comments, snippets, and the commands of Monaco |
| Languages | Colours, brackets and indentation of 95 languages, with the grammars of Monaco |
| View | The rows to paint, with wrapping, folds, hints, decorations, and text from right to left |
| Around the text | Find and replace, the difference of two texts, completion, suggestions |
| Apart, only if you link them | A client of language servers, the keys of Vim, several people in one document, files larger than memory, colours by tree-sitter |

**What the app does:** the window, the fonts and the painting, the keyboard and the mouse, files, processes, network, threads
and clocks. The library calls none of them, and asks for memory only through the functions that the app gives.

## A whole program

It types some code as a person would. The bracket closes itself, and Enter indents:

```c
#define BLK_UNSTABLE // Editors may still change before 1.0.
#include <blinky.h>
#include <blinky_grammars.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void *app_allocate(void *context, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    const uint64_t rounded = (size_bytes + alignment_bytes - 1) / alignment_bytes;
    return aligned_alloc((size_t)alignment_bytes, (size_t)(rounded * alignment_bytes));
}

static void app_release(
    void *context, void *memory, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    (void)size_bytes;
    (void)alignment_bytes;
    free(memory);
}

static void check(blk_result result) {
    if (result == BLK_OK) return;
    (void)fprintf(stderr, "%s\n", blk_result_name(result));
    exit(EXIT_FAILURE);
}

int main(void) {
    const blk_allocator allocator = {.allocate = app_allocate, .release = app_release};

    // The text and its undo, with room for 1 MiB.
    const blk_document_options text_options = {
        .size = sizeof(text_options), .allocator = allocator, .text_bytes_max = 1048576};
    blk_document *document = NULL;
    check(blk_document_create(&text_options, &document));

    // The cursors, and the rules of the language.
    const blk_editor_options options = {
        .size = sizeof(options), .allocator = allocator, .document = document};
    blk_editor *editor = NULL;
    check(blk_editor_create(&options, &editor));
    const blk_grammar *const grammars[] = {blk_grammar_c()};
    blk_languages *languages = NULL;
    check(blk_languages_create(&allocator, grammars, 1, &languages));
    check(blk_editor_language_set(editor, languages, 0));

    // What a person types.
    const char *keys = "int main(void) {\nreturn 0;";
    const blk_editor_command type = {.size = sizeof(type),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = (const uint8_t *)keys,
        .text_bytes = strlen(keys)};
    check(blk_editor_do(editor, &type, NULL));

    uint8_t text[256];
    uint64_t bytes = 0;
    check(blk_text_read(blk_document_text(document), 0, text, sizeof(text), &bytes));
    (void)printf("%.*s\n", (int)bytes, (const char *)text);

    blk_editor_destroy(editor);
    check(blk_document_destroy(document));
    blk_languages_destroy(languages);
    return 0;
}
```

```output
int main(void) {
    return 0;
}
```

[Getting started](docs/guide/start.md) goes on from here: the view, the rows to paint, and saving.

## Trying it

An editor in a terminal, which is an example of this repository:

```sh
cmake -B build
cmake --build build --target blinky_terminal
./build/blinky_terminal FILE
```

`Ctrl+S` saves and `Ctrl+Q` quits. With `--vim` before the file it has the keys of Vim. With clangd, zls, rust-analyzer or gopls
in the `PATH` it also has proposals, errors and definitions. The start of [`examples/terminal.c`](examples/terminal.c) says all
of its keys.

## Adding it to a project

It needs a compiler of C11, gcc or clang, and nothing else: no library, no program that writes code, and nothing is
downloaded. Put this repository in a folder of yours, as `blinky/`.

**With CMake**, 3.25 or later:

```cmake
add_subdirectory(blinky) # Or install it, and: find_package(blinky 0.8 REQUIRED CONFIG)
target_link_libraries(app PRIVATE blinky::blinky blinky::blinky_grammars)
```

**With nothing but a compiler:**

```sh
cc -std=c11 -O2 -ffp-contract=off -Iblinky/include -Iblinky/src -Iblinky/grammars app.c blinky/src/*/*.c blinky/grammars/c.c -o app
```

**With Zig** 0.17.1, after `zig fetch --save=blinky ./blinky`, or with `.blinky = .{ .path = "blinky" }` in the
`dependencies` of `build.zig.zon`:

```zig
const blinky = b.dependency("blinky", .{ .target = target, .optimize = optimize });
app.root_module.addImport("blinky", blinky.module("blinky_all"));
```

**With Swift** 6, `.package(url: "https://github.com/Osmait/blinky", branch: "main")` and its product `Blinky`, which has classes over
the C ([how](docs/guide/swift.md)).

**With Go**, `go get github.com/Osmait/blinky/go/blinky@main` ([how](docs/guide/go.md)).

**With Python** 3.11 or later: [In Python](docs/guide/python.md).

```sh
pip install "blinky-editor @ git+https://github.com/Osmait/blinky#subdirectory=python"
```

**With Kotlin or Java**, in the JVM: [In Kotlin and Java](docs/guide/kotlin.md). In `settings.gradle.kts`:

```kotlin
sourceControl {
    gitRepository(uri("https://github.com/Osmait/blinky.git")) {
        producesModule("io.github.osmait:blinky")
        rootDir = "kotlin"
    }
}
```

**In a web page** it is a module of WebAssembly with its JavaScript: [In a web page](docs/guide/web.md).

| Where | What is known |
| --- | --- |
| Linux with gcc or clang, of 64 and 32 bits, and WebAssembly | Every change is tested there |
| macOS with Apple silicon | It builds and works, but no machine tests each change |
| Windows with MSVC | Nobody has tried it. The code avoids what MSVC lacks, but that is no promise |

An app that carries Blinky also carries some notices of others: [what an app has to say](THIRD_PARTY_NOTICES.md#what-an-app-has-to-say).

## How fast it is

Against Monaco, with a file of 52,000 lines of code. Milliseconds at p99, which is the slowest of each hundred: the least and the
most of the ways it was measured, wrapped or not, new or with 50,000 edits.

| | Monaco | Blinky |
| --- | --- | --- |
| Opening the file | 340 to 373 | 4.5 to 4.8 |
| Typing a letter | 7.9 to 14.1 | 0.8 to 1.1 |
| Scrolling a page | 42 to 52 | 1.1 to 1.7 |

**Monaco also writes its page in that time, and Blinky ends when the app has the rows**, which the app still has to paint. It is
one text and one computer, in December 2026. In a new file both use the same memory, 29 MiB, but Blinky reserves 160 MiB from the
start, and Monaco 34: [all the figures, and what to know to read them](docs/benchmarks/phase-4-monaco.md), and
[how to measure it again](oracle/speed/README.md).

Beside Neovim, the example for the terminal opens 3 MB in 6 ms, and Neovim in 21. A letter takes less in Neovim: 0.22 ms at
the median, and 0.33 here. Of the commands of Vim over 100,000 lines most are faster here, and some are slower, as `:sort!`,
`:%s` and `}`: [the tables](docs/benchmarks/neovim.md). What ran both programs is not in this repository, so these figures cannot be
repeated with it yet.

**How it is known that it does what Monaco does:** Monaco itself was recorded, with its own tests and with random sessions, and C
plays them again. Of 116,571 random sessions of editing two were different, for [a reason that is written](docs/DIVERGENCES.md), as
every other difference is. [What was measured](docs/criteria.md) has the rest.

## Where to go on

| To | Read |
| --- | --- |
| Use it | [The guide](docs/guide/README.md), page by page. A test runs the code of each one |
| Look for a function | [`include/blinky.h`](include/blinky.h), whose comments say everything about each one |
| See a whole app | [`examples/terminal.c`](examples/terminal.c), an editor in a terminal, and [`examples/web/`](examples/web/), one in a web page |
| Know how it is made | [The architecture](docs/ARCHITECTURE.md), and [the decisions](docs/adr/) with their reasons |
| See all of it as [a web site](https://osmait.github.io/blinky/), or change the site | [`site/`](site/README.md) makes it from these same pages, with an editor to try and `llms.txt` for agents: `node site/build.mjs` |
| Ask, tell an error or send a change | [CONTRIBUTING.md](CONTRIBUTING.md) |
| Tell a hole of security | [SECURITY.md](SECURITY.md) |

Only who works on Blinky needs the clang of the checks, CMake presets, sanitizers and fuzzers. Who uses it does not.

## License

[MIT](LICENSE). What others made is in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

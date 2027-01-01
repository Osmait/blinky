// The words of the home page. They are few on purpose: what is not needed to decide is in the documentation.
// What has a number says where it comes from, with a page of this repository.
// In a text, `code` and [links](to) are as in Markdown, and `docs/...` goes to the page of the site.

export const words = {
    title: "Blinky, an embeddable code editor core in C",
    description: "The core of a code editor as a library in C11. Your app gives it commands and memory, and " +
        "gets back the rows to paint. It behaves like Monaco, and it draws nothing.",
    name: "Blinky",
    headline: ["A whole code editor,", "except the pixels."],
    lead: "Blinky is the core of a code editor, as a library in C11. Your app gives it commands and memory, and " +
        "gets back the rows to paint. It behaves like Monaco, the editor of VS Code, and it draws nothing.",
    state: "Version 0.8. The API may still change before 1.0.",
    begin: { text: "Get started", to: "docs/guide/start.md" },
    menu: [
        { text: "Documentation", to: "docs/guide/README.md" },
        { text: "GitHub", to: "https://github.com/Osmait/blinky" },
    ],
    leave: "Tab writes a tab. Press Esc and then Tab to leave.",

    how: {
        title: "How it works",
        text: "Everything a person does is one function. Everything on the screen is one frame: rows, and pieces " +
            "of text with their type of colour. The library never opens a window, a file or a thread, and it asks " +
            "for memory only through the functions that you give it.",
        code: `check(blk_editor_do(editor, &command, NULL));

blk_frame frame = {.size = sizeof(frame)};
check(blk_view_frame(view, &frame));
`,
    },

    who: {
        title: "Who it is for",
        yes: "You write an app with a code editor inside, in C or in a language that calls C, and you paint with " +
            "something of your own: a window, a terminal, a game, a web page.",
        no: "If you want an editor that is ready to use, there is VS Code. For a page there is also [an editor to put in " +
            "it](docs/guide/page.md), as the one above, which paints by itself.",
    },

    parts: {
        title: "What is inside",
        list: [
            "Undo, search, and [snapshots](docs/guide/threads.md) for other threads.",
            "Many cursors and the [commands](docs/guide/person.md) of Monaco.",
            "[Colours](docs/guide/code.md), brackets and indentation of 95 languages.",
            "[Rows](docs/guide/frame.md) with wrapping, folds, hints, and text from right to left.",
        ],
        apart: "Apart, only if you link them: [language servers](docs/guide/servers.md), [the keys of " +
            "Vim](docs/guide/vim.md), [several people in one document](docs/guide/together.md), [files larger than " +
            "memory](docs/guide/large.md) and [tree-sitter](docs/budgets/tree-sitter.md). The editor of this page " +
            "has none of them.",
    },

    speed: {
        title: "How fast it is",
        head: ["Milliseconds, p99", "Monaco", "Blinky"],
        rows: [
            ["Opening the file", "340 to 373", "4.5 to 4.8"],
            ["Typing a letter", "7.9 to 14.1", "0.8 to 1.1"],
            ["Scrolling a page", "42 to 52", "1.1 to 1.7"],
        ],
        fair: "With one file of 52,000 lines, on a Ryzen 5 5600X with Linux, on December 23, 2026. Monaco also writes " +
            "its page in that time, and with Blinky the app still has to paint. Blinky reserves 160 MiB from the " +
            "start, and Monaco 34. [All the figures](docs/benchmarks/phase-4-monaco.md), and [beside " +
            "Neovim](docs/benchmarks/neovim.md), where some commands are slower.",
    },

    same: {
        title: "Like Monaco",
        text: "Monaco itself was recorded, and C plays its sessions again. Of 116,571 random ones, [two were " +
            "different](docs/criteria.md). [Every difference](docs/DIVERGENCES.md) is written down, with its reason.",
    },

    start: {
        title: "Put it in your project",
        language: "cmake",
        code: `add_subdirectory(blinky)
target_link_libraries(app PRIVATE
  blinky::blinky blinky::blinky_grammars)
`,
        text: "It needs a compiler of C11 and nothing else. There are also ways [without CMake, and for " +
            "Zig](docs/guide/start.md), and [for a web page](docs/guide/web.md). This repository has packages too for " +
            "[Rust](docs/guide/rust.md), [Swift](docs/guide/swift.md), [Go](docs/guide/go.md), " +
            "[Python](docs/guide/python.md), and [Kotlin and Java](docs/guide/kotlin.md).",
        where: "Every change is tested on Linux and in WebAssembly. It builds and works on macOS with Apple silicon, " +
            "and nobody has tried Windows with MSVC.",
    },

    agents: {
        title: "For your coding agent",
        text: "Give it [llms.txt](llms.txt), and it finds the rest. [llms-full.txt](llms-full.txt) has all the pages in " +
            "one file, and each page is also there as Markdown: change `.html` for `.md` in its address.",
    },

    end: {
        license: "Blinky is free software under the MIT license. Copyright © 2026 Osmait.",
        links: [
            { text: "License", to: "LICENSE" },
            { text: "Notices of others", to: "THIRD_PARTY_NOTICES.md" },
            { text: "Changes", to: "CHANGELOG.md" },
        ],
    },
};

// What the editor of the home page opens.
export const files = [
    { name: "paint.c", language: "c", text: `// This is Blinky, and you can type in it.
// The page around it paints the rows, as your app would.

static void frame_draw(blk_view *view) {
    blk_frame frame = {.size = sizeof(frame)};
    check(blk_view_frame(view, &frame));
    for (uint32_t at = 0; at < frame.rows_count; at += 1) {
        const blk_frame_row *row = &frame.rows[at];
        row_begin(row->line + 1, row->top - frame.scroll_top);
        for (uint32_t one = 0; one < row->pieces_count; one += 1) {
            piece_draw(&frame, row, &frame.pieces[row->pieces + one]);
        }
    }
}
` },
    { name: "page.js", language: "javascript", text: `// How a web page paints the same rows.
import { load, themed } from "./blinky/blinky.js";

const theme = { keyword: "purple", string: "green", number: "orange" };

export function paint(editor, page) {
    const frame = editor.frame();
    page.replaceChildren(...frame.rows.map((row) => {
        const line = document.createElement("div");
        line.style.top = \`\${row.top - frame.scrollTop}px\`;
        for (const { text, type } of row.content.pieces) {
            const piece = document.createElement("span");
            piece.style.color = themed(theme, type) ?? "";
            piece.textContent = text;
            line.append(piece);
        }
        return line;
    }));
}
` },
    { name: "notes.md", language: "markdown", text: `# Things to try

- Put the cursor in a word and press **Ctrl+D** a few times.
- Hold **Alt** and click somewhere else: there are two cursors.
- Press **Ctrl+F**, and replace a word everywhere.
- Write a list, or a block of code:

\`\`\`json
{ "name": "blinky", "draws": false, "languages": 95 }
\`\`\`
` },
];

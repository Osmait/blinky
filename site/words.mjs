// The words of the home page. Every design of it says these, so that only the design is compared.
// What has a number says where it comes from, with a page of this repository.
// In a text, `code` and [links](to) are as in Markdown, and `docs/...` goes to the page of the site.

export const words = {
    title: "Blinky, an embeddable code editor core in C",
    description: "The core of a code editor as a library in C11. Your app gives it commands and memory, and " +
        "gets back the rows to paint. It behaves like Monaco, and it draws nothing.",
    name: "Blinky",
    headline: "A whole code editor, except the pixels.",
    lead: "Blinky is the core of a code editor, as a library in C11. Your app gives it commands and memory, and " +
        "gets back the rows to paint. It behaves like Monaco, the editor of VS Code, and it draws nothing.",
    state: "Version 0.8. The API may still change before 1.0.",
    begin: { text: "Get started", to: "docs/guide/start.md" },
    source: { text: "Source on GitHub", to: "https://github.com/Osmait/blinky" },
    menu: [
        { text: "Documentation", to: "docs/guide/README.md" },
        { text: "For agents", to: "#agents" },
        { text: "GitHub", to: "https://github.com/Osmait/blinky" },
    ],

    live: {
        title: "This is Blinky. Type in it.",
        text: "The core runs here as WebAssembly, and a small script of this page paints the rows that it gives.",
        leave: "Tab writes a tab. To leave with the keyboard, press Esc and then Tab.",
    },

    who: {
        title: "Who it is for",
        yes: "You write an app with a code editor inside, in C or in a language that calls C, and you paint with " +
            "something of your own: a window, a terminal, a game, a web page.",
        no: "It is not for you if you want an editor that is ready to use, or a widget to drop in a page. " +
            "For that there are VS Code and Monaco.",
    },

    how: {
        title: "Commands go in, rows come out",
        text: "Everything a person does is one function and the kind of the command. Everything on the screen is " +
            "one frame: rows, and pieces of text with their type of colour. The library never opens a window, " +
            "a file or a thread, and it asks for memory only through the functions that you give it.",
        code: `// What the person did.
const blk_editor_command command = {
    .size = sizeof(command),
    .kind = BLK_DO_TYPE,
    .flags = BLK_HOW_KEYBOARD,
    .text = (const uint8_t *)text,
    .text_bytes = strlen(text),
};
check(blk_editor_do(editor, &command, NULL));

// What there is to paint.
blk_frame frame = {.size = sizeof(frame)};
check(blk_view_frame(view, &frame));
`,
        more: { text: "The whole program is in Getting started", to: "docs/guide/start.md" },
        yours: ["The window, fonts and painting", "The keyboard and the mouse", "Files, processes and network",
            "Threads and clocks"],
        its: ["Text, undo and search", "Cursors and every command", "Colours, brackets and folds",
            "Wrapping, scrolling and rows"],
        yoursTitle: "Your app does",
        itsTitle: "Blinky does",
    },

    parts: {
        title: "What is inside",
        list: [
            ["Text", "Documents in UTF-8, undo, snapshots for other threads, places that follow the text, search.",
                "docs/guide/threads.md"],
            ["Editing", "Many cursors, brackets that close, indentation, comments, snippets, and the commands of " +
                "Monaco.", "docs/guide/person.md"],
            ["Languages", "Colours, brackets and indentation of 95 languages, with the grammars of Monaco.",
                "docs/guide/code.md"],
            ["View", "The rows to paint, with wrapping, folds, hints, decorations, and text from right to left.",
                "docs/guide/frame.md"],
            ["Around the text", "Find and replace, the difference of two texts, completion, suggestions.",
                "docs/guide/find.md"],
        ],
        apart: {
            title: "Modules you link only if you want them",
            list: [
                ["Language servers", "docs/guide/servers.md"],
                ["The keys of Vim", "docs/guide/vim.md"],
                ["Several people in one document", "docs/guide/together.md"],
                ["Files larger than memory", "docs/guide/large.md"],
                ["Colours by tree-sitter", "docs/budgets/tree-sitter.md"],
            ],
            note: "They are in C. The editor of this page has none of them.",
        },
    },

    speed: {
        title: "How fast it is",
        text: "Against Monaco, with a file of 52,000 lines. Milliseconds at p99, the slowest of each hundred. " +
            "Each range is the least and the most of the ways it was measured.",
        head: ["", "Monaco", "Blinky"],
        rows: [
            ["Opening the file", "340 to 373", "4.5 to 4.8", 373, 4.8],
            ["Typing a letter", "7.9 to 14.1", "0.8 to 1.1", 14.1, 1.1],
            ["Scrolling a page", "42 to 52", "1.1 to 1.7", 52, 1.7],
        ],
        fair: "Monaco also writes its page in that time, and Blinky ends when the app has the rows, which it still " +
            "has to paint. Blinky reserves 160 MiB from the start, and Monaco 34.",
        where: "One text on one computer: a Ryzen 5 5600X with Linux, on December 23, 2026.",
        more: [
            { text: "All the figures", to: "docs/benchmarks/phase-4-monaco.md" },
            { text: "Beside Neovim, where some commands are slower", to: "docs/benchmarks/neovim.md" },
        ],
    },

    same: {
        title: "How we know it behaves like Monaco",
        text: "Monaco itself was recorded, with its own tests and with random sessions, and C plays them again. Of " +
            "116,571 random sessions of editing, two were different, for a reason that is written down, as every " +
            "other difference is.",
        more: [
            { text: "What was measured", to: "docs/criteria.md" },
            { text: "Every difference", to: "docs/DIVERGENCES.md" },
        ],
    },

    start: {
        title: "Put it in your project",
        text: "It needs a compiler of C11 and nothing else: no library, no program that writes code, no download. " +
            "Put the repository in a folder of yours, as `blinky/`.",
        ways: [
            { name: "CMake", language: "cmake", code: `add_subdirectory(blinky)
target_link_libraries(app PRIVATE
  blinky::blinky blinky::blinky_grammars)
` },
            { name: "A compiler", language: "shell", code: `cc -std=c11 -O2 -ffp-contract=off \\
  -Iblinky/include -Iblinky/src -Iblinky/grammars \\
  app.c blinky/src/*/*.c blinky/grammars/c.c -o app
` },
            { name: "Zig 0.17.1", language: "zig", code: `const blinky = b.dependency("blinky", .{
    .target = target,
    .optimize = optimize,
});
app.root_module.addImport("blinky",
    blinky.module("blinky_all"));
` },
            { name: "A web page", language: "javascript", code: `import { load } from "./blinky/blinky.js";

const blinky = await load();
const file = blinky.open("let a = 1;", {
    language: "javascript",
});
const editor = file.editor({ width: 600, height: 400,
    rowHeight: 20, letterWidth: 8 });
const { rows, cursors } = editor.frame(); // Paint them.
` },
        ],
        next: { text: "Read Getting started", to: "docs/guide/start.md" },
    },

    where: {
        title: "Where it runs",
        rows: [
            ["Linux, with gcc or clang, 64 and 32 bits", "Every change is tested there"],
            ["WebAssembly", "Every change is tested there"],
            ["macOS with Apple silicon", "It builds and works, but no machine tests each change"],
            ["Windows with MSVC", "Nobody has tried it"],
        ],
    },

    agents: {
        title: "For your coding agent",
        text: "The whole documentation is also plain text. Give your agent the first address, and it finds the rest.",
        list: [
            ["llms.txt", "The list of the pages, with what each one is for", "llms.txt"],
            ["llms-full.txt", "All the pages in one file", "llms-full.txt"],
            ["blinky.h", "The header, whose comments say everything about each function", "include/blinky.h"],
        ],
        note: "Each page of the documentation is also there as Markdown: change `.html` for `.md` in its address.",
    },

    end: {
        license: "Blinky is free software under the MIT license. Copyright © 2026 Osmait.",
        links: [
            { text: "License", to: "LICENSE" },
            { text: "Notices of others", to: "THIRD_PARTY_NOTICES.md" },
            { text: "Changes", to: "CHANGELOG.md" },
            { text: "Security", to: "SECURITY.md" },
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

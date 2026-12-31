// Which pages of the repository are in the site, in their order. Their words are only there: here is
// one line about each one that the index of the guide does not have.
export const groups = [
    { title: "Guide", isGuide: true, pages: [["docs/guide/README.md", "The list of the guide, page by page"]] },
    { title: "Beside others", pages: [
        ["docs/DIVERGENCES.md", "Every difference with Monaco, and of the module of Vim with Neovim, with its reason"],
        ["docs/PARITY.md", "How each test, feature and option of Monaco is followed"],
        ["docs/criteria.md", "What was measured to say that it does what Monaco does"],
        ["docs/benchmarks/phase-4-monaco.md", "Time and memory against Monaco, with what to know to read them"],
        ["docs/benchmarks/neovim.md", "Time of the commands of Vim, beside Neovim"],
    ] },
    { title: "How it is made", pages: [
        ["docs/ARCHITECTURE.md", "The layers of the core, and the modules beside it"],
        ["docs/MEMORY.md", "Where memory comes from, who owns it, and what happens when it ends"],
        ["docs/api-1.0.md", "The review of the API before version 1.0"],
    ] },
    { title: "Decisions", isOptional: true, folder: "docs/adr", pages: [] },
    { title: "The project", isOptional: true, pages: [
        ["CHANGELOG.md", "What changed in each version, and how to move to it"],
        ["THIRD_PARTY_NOTICES.md", "What others made, and what an app that carries Blinky has to say"],
        ["CONTRIBUTING.md", "How to ask, tell an error or send a change"],
        ["SECURITY.md", "How to tell a hole of security"],
    ] },
];

// These go as they are, for who reads them or for an agent.
export const files = [
    ["include/blinky.h", "The API of the core. The comments say everything about each function"],
    ["include/blinky_large.h", "Files larger than memory"],
    ["include/blinky_lsp.h", "The client of language servers"],
    ["include/blinky_together.h", "Several people in one document"],
    ["include/blinky_treesitter.h", "Colours by tree-sitter"],
    ["include/blinky_vim.h", "The keys of Vim"],
    ["web/blinky.d.ts", "The types of the package for the web"],
    ["web/editor.d.ts", "The types of its editor, for an element of a page"],
    ["docs/guide/app.h", "The allocator and the small helpers that the code of the guide starts with"],
    ["LICENSE", "MIT"],
];

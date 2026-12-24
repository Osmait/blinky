# What was measured for each criterion

The criteria are in section 8 of `PLAN.md`. This is what says that the ones of the phases 2b to 5c are met, and
G6.2, which is of phase 6. A test that is
named here runs with `cmake --workflow --preset check`. The sessions made by chance do not, for they need a compiled copy
of VS Code: `oracle/README.md` says how to make them.

The long ones were repeated on December 23, 2026, over the code of version 0.8, with seeds that nobody had used.

| Criterion | What says it |
| --- | --- |
| G2.1, the cursor tests of Monaco | `cursor_replay`, and the rows of `docs/DIVERGENCES.md` |
| G2.2, sessions of editing | 116,571 sessions, on December 21, 2026. Two differ, for a reason in `docs/DIVERGENCES.md` |
| G2.5, commands that wait for tokens | `cursor_replay_waiting` and `api_waiting_test` |
| G2.7 and G3.3, use with real files | `docs/by-hand.md`, which the owner accepted |
| G3.1, how long a frame takes | `docs/benchmarks/phase-3.md`: five goals are not met, and the owner accepted it |
| G3.2, patching the rows equals making them again | `view_steps`, 12,049,092 steps: 4,023,998 of the projection, 4,022,740 of frames and 4,002,354 of cursors by rows. No difference |
| G3.4, the text of a screen reader | `reader_page_test`: the pages of Monaco, and each selection of small texts, so it does not matter which command made it |
| G3.5, cursors with wrapping, hidden lines and hints | 100,000 sessions of `view-sessions.mjs` with 5,856,869 steps, from the seed 70100000 on. No difference |
| G3.6, a coloured file with real fonts | `examples/window/`, over gpuzi |
| G4.1, tree-sitter and Monarch | `docs/benchmarks/phase-4-tree-sitter.md`. Its goal of 5 ms in C is not met, and the owner accepted it |
| G4.2, a key with everything on | `docs/benchmarks/phase-4-everything.md` |
| G4.3, colours and folds in the terminal | `examples/terminal.c`, and its test |
| G4.4, the speed against Monaco | `docs/benchmarks/phase-4-monaco.md` |
| G4.5, folds, brackets and guides | 3,000 sessions of folds, 6,900 texts with brackets and 6,000 with guides. No difference after what is said below |
| G5.1, the difference of two texts | `diff_replay`, with the fixtures of Monaco |
| G5.2, every method of LSP | `lsp_protocol_test` |
| G5.3, real servers | The target `lsp_servers`, with clangd, gopls, rust-analyzer and zls: they answered 24, 20, 23 and 19 methods |
| G5.4, find and replace | 1,750 sessions. One differed, as is said below |
| G5.5, completion | `completion_replay` and `completion_session_replay` |
| G5.6, an edit of several documents | `api_document_test` |
| G6.2, a frame of the window | `docs/benchmarks/phase-6.md`: 0.67 ms at p99 the slowest kind of frame. The goal is 1 ms |

**G8.2, two versions that break nothing**, is of phase 8, and it has its check already: the tests `promise_*` compare the
stable part of `blinky.h` with the header of each release in `data/api/`. A release adds its own there. One that breaks
the API, which only a 0.x may do, takes the older ones out in the same change, and `CHANGELOG.md` says how to move.

**What the repetition found.** With a bracket of several bytes, as `«`, the guides could stop the program: what comes
after its first byte is not a place of the text. `bracket_lead_test` has it now. And one session of find differed after
an edit left an end of a match between the halves of an emoji, which is the first row about letters of
`docs/DIVERGENCES.md`: the sessions end there now, as they did for the scopes.

# The four large features

Four features that the plan left for after version 1.0. On December 23, 2026 the owner chose to do them when the core was solid.
On December 25, 2026, with phases 0 to 5c closed, they chose to **do them before 1.0**, each one in its own branch.

Each one starts as any other work here: its sketch in `docs/budgets/`, a record in `docs/adr/`, goals that can be measured, and an
experiment if nobody knows whether it can work.

| Feature | For whom | What is here today | What it would change |
| --- | --- | --- | --- |
| **Text from right to left** | Arabic, Hebrew | **Done** on December 25, 2026: [ADR 0016](adr/0016-text-from-right-to-left.md), [`bidi.md`](budgets/bidi.md) and [the guide](guide/direction.md) | Nothing more in the core. The package for the web has it with `bidi: true` |
| **Editing together** | Several people in one file | **Done**: `modules/together`, with `docs/guide/together.md` and ADR 0018 | Edits of others that come late and out of order, undo of only one's own, and the cursors of the others. The network stays in the app |
| **The rest of the AI suggestions of Monaco** | Changes proposed away from the cursor | **Done**: `docs/budgets/next-edit.md` | Nothing more. Whoever proposes stays in the app |
| **Files larger than memory** | Logs of many GB | **Done** as a window over the file: `modules/large/`, [ADR 0017](adr/0017-files-larger-than-memory.md) and [the guide](guide/large.md) | Text that comes in parts when it is needed, so reading may have to wait. Lines, search and colours count on having all of it |

## What each one has to respect

- **Who does not use it pays nothing.** Editing together and files larger than memory touch the buffer, so they are measured
  against the goals of section 10 of `PLAN.md`: a file of one person that fits in memory cannot get slower because of them.
- Files larger than memory go in two parts: a design with an experiment and its numbers, and the code after they are read.
- What each one adds to the public API is under `BLK_UNSTABLE` until 1.0. After it, the API does not break.

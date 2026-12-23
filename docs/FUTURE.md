# For later

Four large features that version 1.0 does not have. On December 23, 2026 the owner chose to do them when the core is solid:
used every day, with its bugs solved, and with version 1.0 out. Everything else of `PLAN.md` comes before 1.0.

None of them has a design yet. Each one starts as any other work here: its section in `PLAN.md` with goals that can be
measured, its sketch in `docs/budgets/`, and an experiment if nobody knows whether it can work.

| Feature | For whom | What is here today | What it would change |
| --- | --- | --- | --- |
| **Text from right to left** | Arabic, Hebrew | `src/base/direction.h` knows which letters go from right to left. Rows are always laid out from left to right | The places of the letters in a row, the clicks, the selections, which become several boxes, and the arrow keys |
| **Editing together** | Several people in one file | Nothing. Each command says what it changed, with its places before and after, and marks move with the text | Edits of others that come late and out of order, undo of only one's own, and the cursors of the others. The network stays in the app |
| **Files larger than memory** | Logs of many GB | The whole text is in memory. The goals of the plan go up to 100 MiB | Text that comes in parts when it is needed, so reading may have to wait. Lines, search and colours count on having all of it |
| **The rest of the AI suggestions of Monaco** | Changes proposed away from the cursor | Ghost text in the line of the cursor, with its accepting by words and by lines | Showing an edit beside the text or on top of it, and jumping to it. Whoever proposes it stays in the app |

## Before starting one

- An app has to need it. None of the four is needed by gpuzi or by atomis.
- Editing together and files larger than memory touch the buffer, so they are measured first against the goals of
  section 10 of `PLAN.md`: a file of one person that fits in memory cannot get slower because of them.
- After 1.0 the public API does not break. If one of them needs another shape of a function, that is known before writing it.

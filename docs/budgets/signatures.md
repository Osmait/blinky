# Signatures

Phase 5b. The help that is seen while the arguments of a function are written: `parameterHints` of Monaco. The texts are
of the app, which paints them. The core only says when to ask, which ones are seen and which one of them is active.

| Part | What it does | In Monaco |
| --- | --- | --- |
| State (`signatures.c`) | The letters that open them, the delay, the request, the ones that are seen | `parameterHintsModel.ts` |
| Editor (`src/api/signatures.c`) | Whether a command changed the text or moved the cursors, and what the keyboard typed | The events of the editor |

**Memory.** Less than 1 KiB for each editor, once: both lists of letters, of 64 each, and some numbers. Nothing grows.

**What does not fit.** More than 64 letters are refused, and the ones before stay. No other thing has a size.

**Two things that are not as in Monaco**, and that no test of it sees:

- A source always answers later. In Monaco one that answers at once, and closes them before it returns, is told that it is
  asked again. Here it is the first time.
- After a key, the request that is on its way is of no use, and the state says so at once. Monaco drops its answer, and
  cancels it only when the delay ends.

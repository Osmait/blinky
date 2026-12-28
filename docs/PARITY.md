# Parity with Monaco

`parity/ledger.json` has every test, feature and option of Monaco, and what happened with each one here. `oracle/ledger.mjs`
writes it from the sources of VS Code and from what the tests here play. `tools/ledger/` reads it in each change.

| State | What it means |
| --- | --- |
| `pending` | Its phase has not got there yet. In a closed phase, the check fails |
| `ported` | It does the same, and a test says so |
| `different` | It does something else on purpose. The row says why, and `docs/DIVERGENCES.md` tells it |
| `own` | It looks inside of something that only Monaco has. What it protects is tested here in another way |
| `app` | Painting, windows and menus. It belongs to the app |
| `after 1.0` | It waits. It needs the date on which the owner approved it |

A test has the phase of the last thing that it needs. If one searches with a regular expression, it waits for phase 5a,
also if the rest of it already passes: `text_replay` plays that part today.

The tests of cursors take their state from `parity/recorded/cursor-states.tsv`: what `cursor_replay` did with each one,
`played` or why it did not play it. The replay fails when that file is not what it plays; `BLINKY_REPLAY_STATES=path`
writes it again. The ones that are `different` say at which step they stop, and `tests/known/cursor.txt` has their reasons. The ones with wrapping,
folds, hints or a screen say `played by rows`, and they are of phase 3.

`parity/lsp.json` has the methods of the Language Server Protocol, from the official package of version 3.18.
`oracle/lsp.mjs` writes it, with `modules/lsp/methods.h`. The `layer` of each one is who does it: `module` if the client needs
nobody, `core` if its answer becomes something that the core takes, and `app` if it is a value for the app.

`parity/lsp-client.json` has every name that the capabilities of a client may have there. `oracle/lsp-client.mjs` writes it
from the types that Neovim brings. `lsp_capabilities_test` fails if the client says another name, or if what it says is not
what `tests/lsp/capabilities.txt` has. With `BLINKY_CAPABILITIES_WRITE=path` it writes that file again, to read what changed.

To see how it goes: `build/check/ledger . parity/ledger.json`.

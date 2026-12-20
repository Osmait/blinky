# The oracle

Monaco says what is right, and C plays it again without Node or a browser. This folder is the only one with
JavaScript: it reads what is written in that language.

| File | What it does |
| --- | --- |
| `ledger.mjs` | Writes `parity/ledger.json`, the list of everything in Monaco. `--check` says whether it is up to date |
| `text.mjs` | Turns what the tests of Monaco about text did into steps, in `parity/recorded/text.jsonl` |
| `sessions.mjs` | Makes random sessions of edits, undo and markers in its text model, in `parity/recorded/sessions.jsonl` |
| `lib.mjs` | What both need |

`tests/parity/` plays the steps. A call that this core does not have yet is a `skip` with its name. A test that cannot be
the same is `different`, with its reason.

The recorder is still the one of the `phase-0` branch, in `experiments/e3/`. It needs a copy of VS Code at the commit that
`PLAN.md` fixes.

## More sessions

The repository has 250. With a compiled copy of VS Code there can be any number:

```sh
node oracle/sessions.mjs VSCODE more.jsonl 1000 20001
build/gcc/text_replay more.jsonl
```

The 20th of December of 2026, 12,000 sessions with 970,000 steps had no difference. They avoid the cases of
`docs/DIVERGENCES.md`, and each of those has its own test.

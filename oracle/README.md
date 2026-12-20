# The oracle

Monaco says what is right, and C plays it again without Node or a browser. This folder is the only one with
JavaScript: it reads what is written in that language.

| File | What it does |
| --- | --- |
| `text.mjs` | Turns what the tests of Monaco about text did into steps, in `parity/recorded/text.jsonl` |

`tests/parity/` plays the steps. A call that this core does not have yet is a `skip` with its name. A test that cannot be
the same is `different`, with its reason.

The recorder is still the one of the `phase-0` branch, in `experiments/e3/`. It needs a copy of VS Code at the commit that
`PLAN.md` fixes.

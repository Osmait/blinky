# The oracle

Monaco says what is right, and C plays it again without Node or a browser. This folder is the only one with
JavaScript: it reads what is written in that language.

| File | What it does |
| --- | --- |
| `ledger.mjs` | Writes `parity/ledger.json`, the list of everything in Monaco. `--check` says whether it is up to date |
| `record.mjs` | Runs the tests of Monaco about text and saves all that they do. It adds its hooks while Monaco loads, and changes no file |
| `patterns.mjs` | Writes `parity/recorded/patterns.jsonl`: every pattern of the grammars and the language files, with what V8 answers |
| `grammars.mjs` | Loads the grammars of monaco-editor |
| `grammars-write.mjs` | Writes `grammars/`: each grammar of monaco-editor as data in C |
| `tokens.mjs` | Writes `parity/recorded/tokens.jsonl`: the colours that Monaco gives to some lines, with every grammar |
| `text.mjs` | Turns what the tests of Monaco about text did into steps, in `parity/recorded/text.jsonl` |
| `sessions.mjs` | Makes random sessions of edits, undo and markers in its text model, in `parity/recorded/sessions.jsonl` |
| `lib.mjs` | What both need |

`tests/parity/` plays the steps. A call that this core does not have yet is a `skip` with its name. A test that cannot be
the same is `different`, with its reason.

## Doing it again

It needs a compiled copy of VS Code at the commit that `PLAN.md` fixes. Nobody needs it to run the tests.
DEFINITIONS is the folder `esm/vs/languages/definitions` of the package `monaco-editor` 0.57.0.

```sh
node oracle/record.mjs VSCODE build/oracle/text.jsonl
node oracle/text.mjs build/oracle/text.jsonl parity/recorded/text.jsonl
node oracle/sessions.mjs VSCODE parity/recorded/sessions.jsonl 250
node oracle/patterns.mjs VSCODE DEFINITIONS parity/recorded/patterns.jsonl
node oracle/grammars-write.mjs DEFINITIONS grammars
node oracle/tokens.mjs VSCODE DEFINITIONS parity/recorded/tokens.jsonl
node oracle/ledger.mjs VSCODE
```

## More sessions

The repository has 250. With a compiled copy of VS Code there can be any number:

```sh
node oracle/sessions.mjs VSCODE more.jsonl 1000 20001
build/gcc/text_replay more.jsonl
```

The 20th of December of 2026, 12,000 sessions with 970,000 steps had no difference. They avoid the cases of
`docs/DIVERGENCES.md`, and each of those has its own test.

# The oracle

Monaco says what is right, and C plays it again without Node or a browser. This folder is the only one with
JavaScript: it reads what is written in that language.

| File | What it does |
| --- | --- |
| `ledger.mjs` | Writes `parity/ledger.json`, the list of everything in Monaco. `--check` says whether it is up to date |
| `record.mjs` | Runs the tests of Monaco about text and saves all that they do. It adds its hooks while Monaco loads, and changes no file |
| `find.mjs` | Writes `parity/recorded/find.jsonl`: what Monaco finds with regular expressions, in patterns and texts made by chance |
| `replace.mjs` | Writes `parity/recorded/replace.jsonl`: what Monaco writes in the place of a match, with replacements made by chance |
| `finding.mjs` | Writes `parity/recorded/finding.jsonl`: what its box of find does, in its own tests and in random sessions with the real editor |
| `patterns.mjs` | Writes `parity/recorded/patterns.jsonl`: every pattern of the grammars and the language files, with what V8 answers |
| `grammars.mjs` | Loads the languages: the ones of monaco-editor, and the ones of `own/` |
| `own/` | The languages that Monaco has no grammar for: JSON, Zig, TOML, Make, CMake and plain text |
| `convert.mjs` | Turns a grammar, and the rules of its language, into the numbers and texts that the core reads |
| `grammars-write.mjs` | Writes `grammars/`: each language as data in C |
| `tokens.mjs` | Writes `parity/recorded/tokens.jsonl`: the colours that Monaco gives to some lines, with every grammar |
| `rules.mjs` | Writes `parity/recorded/rules.jsonl`: words, indentation, Enter and names of files, with every language |
| `monarch.mjs` | Writes `parity/recorded/monarch.jsonl`: the tests of VS Code about Monarch, and grammars made by chance |
| `text.mjs` | Turns what the tests of Monaco about text did into steps, in `parity/recorded/text.jsonl` |
| `sessions.mjs` | Makes random sessions of edits, undo and markers in its text model, in `parity/recorded/sessions.jsonl` |
| `supports.mjs` | Writes `parity/recorded/supports.jsonl`: the tests of VS Code about brackets and Enter, with the small language of each |
| `guess.mjs` | Writes `parity/recorded/guess.jsonl`: the indentation that Monaco guesses for the texts of its tests, and for others made by chance |
| `columns.mjs` | Writes `parity/recorded/columns.jsonl`: the visible columns of Monaco, in the lines of its tests and lines made by chance |
| `cursor.mjs` | Runs the tests of Monaco about the cursor in Chromium without a window, and saves each step with the state after it. `cursor-page.js` is what it adds to the page |
| `cursor-own.test.js` | Cases that the tests of Monaco leave out, written here and run by `cursor.mjs` as if they were its own. They assert nothing: what Monaco does is what gets recorded |
| `lines-own.test.js` | The commands about lines, and typing and pasting any line break, over texts and selections made by chance, in the same way. Its seed is the third number too: `own:lines-own?0/1/7` |
| `small-own.test.js` | The small commands, in the same way: dropping text, the next value, the anchor of a selection, the ends of lines and of the text, and the options of deleting and cutting. `own:small-own?0/1/7` |
| `mix-own.test.js` | Whole sessions of editing made by chance, in the same way: typing, moving, words, the clipboard, compositions, undo and the actions, mixed, in a language with colours. `own:mix-own?PART/PARTS/SEED/HOW_MANY/MORE/INSIDE`: with a `1` at the end, also cursors in other lines, another main cursor and `lineBreakInsert`, many times. With a `1` in the place of `INSIDE`, the language has another one inside, and each one has rules of its own for Enter, brackets and, in some sessions, indentation. With a `2`, nobody registered the one inside |
| `snippet-own.test.js` | Sessions of snippets made by chance, and a few small ones, in the same way. `own:snippet-own?PART/PARTS/SEED` runs one part, so that several can run at once, and another seed makes other sessions |
| `completion-own.test.js` | Sessions of suggestions made by chance, in the same way: typing, moving, answers of three sources, accepting, undo and snippets, with every option. It writes `parity/recorded/completion-sessions.jsonl` as `tests/parity/completion_session_replay.c` reads it. `own:completion-own?PART/PARTS/SEED/HOW_MANY`. A session ends before a step that Blinky does in another way, and `over` says why (`docs/DIVERGENCES.md`) |
| `cursor-steps.mjs` | Turns what `cursor.mjs` saved into steps, in `parity/recorded/cursor.jsonl`, and the languages of the tests into `cursor-languages.jsonl` |
| `wrapping.mjs` | Writes `parity/recorded/wrapping.jsonl`: where Monaco cuts the long lines of its tests, and others made by chance with hints and every option |
| `line-rows.mjs` | Writes `parity/recorded/line-rows.jsonl`: which row each place of a line is in, and back, around cuts and hints |
| `scroll.mjs` | Writes `parity/recorded/scroll.jsonl`: which rows are on the screen after each thing that moves it |
| `decorations.mjs` | Writes `parity/recorded/decorations.jsonl`: which decorations a text has after random steps |
| `reader.mjs` | Writes `parity/recorded/reader.jsonl`: the page of text that a screen reader gets |
| `rows.mjs` | Writes `parity/recorded/rows.jsonl`: the parts that each row is painted with |
| `frames.mjs` | Writes `parity/recorded/frames.jsonl`: what the view of Monaco paints in each row, with wrapping, hidden lines, hints, decorations and selections |
| `view-sessions.mjs` | Writes `parity/recorded/view-sessions.jsonl`: where the cursors go in random sessions with wrapping, hidden lines and hints |
| `brackets.mjs` | Writes `parity/recorded/brackets.jsonl`: which brackets a text has, their pairs, levels and guides, and the commands about them, in the tests of Monaco and in random sessions of edits |
| `given.mjs` | Writes `parity/recorded/given.jsonl`: semantic tokens through edits and answers made by chance, in the store of Monaco, and the colours of a line with them |
| `letters.mjs` | Writes `parity/recorded/letters.jsonl`: what changes between two short texts made by chance, letter by letter |
| `smaller.mjs` | Writes `parity/recorded/smaller.jsonl`: the smaller edits that Monaco makes from the ones of a formatter |
| `suggestions.mjs` | Writes `parity/recorded/suggestions.jsonl`: which suggestions are seen, and what the other cursors write |
| `ghosts.mjs` | Writes `parity/recorded/ghosts.jsonl`: the ghost text of suggestions made by chance |
| `looks.mjs` | Writes `parity/recorded/looks.jsonl`: in which way an edit away from the cursor is shown, and the lines and the words that change |
| `places.mjs` | Writes `parity/recorded/places.jsonl`: where the small window goes that shows an edit out of the screen |
| `headings.mjs` | Writes `parity/recorded/headings.jsonl`: the headings that Monaco finds in texts made by chance |
| `written.mjs` | Writes `parity/recorded/written.jsonl`: the addresses, the colours and the letters that look like others that Monaco finds in texts made by chance, and how it writes a colour |
| `lookalikes.mjs` | Writes `src/language/lookalike_tables.h` from the data of Monaco |
| `folds.mjs` | Writes `parity/recorded/folds.jsonl`: what folds, which lines are hidden and where the guides are, in random sessions of edits, commands, clicks and options with the editor of Monaco |
| `speed/` | How fast Monaco is and how much memory it takes, with the data of Blinky (E6). It records nothing, and has its own [README](speed/README.md) |
| `page.mjs` | A page that is not there, for the parts of Monaco that need one to load |
| `marks.mjs` | Writes `parity/recorded/marks.jsonl`: where a decoration goes with an edit, for every small case |
| `snippets.mjs` | Writes `parity/recorded/snippets.jsonl`: the trees that Monaco makes of the snippets of its tests, and of others made by chance |
| `snippet-variables.mjs` | Writes `parity/recorded/snippet-variables.jsonl`: what Monaco puts in the variables of a snippet, and the names in paths |
| `diff.mjs` | Writes `parity/recorded/diff.jsonl`: what the default diff of Monaco answers for its 58 fixtures, the texts of its unit tests, and others made by chance |
| `completion.mjs` | Writes `parity/recorded/completion.jsonl`: which proposals are seen and in what order while somebody types, and which one is selected by what was accepted before, as `completionModel.ts` and `suggestMemory.ts` answer it |
| `completion-near.mjs` | Writes `parity/recorded/completion-near.jsonl`: how far from the cursor the closest use of a word is, as `wordDistance.ts` answers it |
| `fuzzy.mjs` | Writes `parity/recorded/fuzzy.jsonl`: how well some letters match a word, as the fuzzy filter of Monaco answers its tests, and others made by chance |
| `lib.mjs` | What all of them need |
| `vim.mjs` | Writes `parity/recorded/vim.tsv`: what Neovim 0.12.5 did with the keys of 22,376 cases, from the corpus of libeditor, but for 102 cases with an undo and 26 with a `.`, which Neovim 0.13.0 answered, and `vim-codemirror.tsv` with 572 of the tests of CodeMirror 5, which Neovim 0.13.0 answered. It and the next one are the only ones that do not ask Monaco |
| `vim-night.mjs` | Asks Neovim for whole commands in texts made by chance, new ones for each seed: `cmake/compare.cmake` plays them. It records nothing, and leaves out what `docs/DIVERGENCES.md` has |
| `vim-objects.mjs` | Writes `parity/recorded/vim-objects.tsv`: what Neovim 0.13.0 does with text objects in texts made by chance. It asks the Neovim of this computer, and needs nothing else |

`tests/parity/` plays the steps. A call that this core does not have yet is a `skip` with its name. A test that cannot be
the same is `different`, with its reason.

## Doing it again

It needs a compiled copy of VS Code at the commit that `PLAN.md` fixes. Nobody needs it to run the tests. The tests
of the cursor need a browser: CHROMIUM is the Chromium without a window that Playwright downloads, and `ORACLE_SECONDS`
is how long it may take (600 by default).
DEFINITIONS is the folder `esm/vs/languages/definitions` of the package `monaco-editor` 0.57.0. JSON_FOLDER
has its scanner of JSON in `vs/`, and the package `jsonc-parser` in `external/`.

```sh
node oracle/record.mjs VSCODE build/oracle/text.jsonl
node oracle/text.mjs build/oracle/text.jsonl parity/recorded/text.jsonl
node oracle/sessions.mjs VSCODE parity/recorded/sessions.jsonl 250
node oracle/patterns.mjs VSCODE DEFINITIONS parity/recorded/patterns.jsonl
node oracle/find.mjs VSCODE parity/recorded/find.jsonl 1500 20261222
node oracle/replace.mjs VSCODE parity/recorded/replace.jsonl 1000 1
node oracle/finding.mjs VSCODE parity/recorded/finding.jsonl 150 20261223
node oracle/grammars-write.mjs DEFINITIONS grammars
node oracle/tokens.mjs VSCODE DEFINITIONS JSON_FOLDER parity/recorded/tokens.jsonl
node oracle/rules.mjs VSCODE DEFINITIONS parity/recorded/rules.jsonl
node oracle/monarch.mjs VSCODE parity/recorded/monarch.jsonl
node oracle/supports.mjs VSCODE parity/recorded/supports.jsonl
node oracle/columns.mjs VSCODE parity/recorded/columns.jsonl 300 1
node oracle/guess.mjs VSCODE parity/recorded/guess.jsonl 2000 1
node oracle/snippets.mjs VSCODE parity/recorded/snippets.jsonl
node oracle/wrapping.mjs VSCODE parity/recorded/wrapping.jsonl
node oracle/line-rows.mjs VSCODE parity/recorded/line-rows.jsonl
node oracle/scroll.mjs VSCODE parity/recorded/scroll.jsonl
node oracle/decorations.mjs VSCODE parity/recorded/decorations.jsonl
node oracle/reader.mjs VSCODE parity/recorded/reader.jsonl
node oracle/rows.mjs VSCODE parity/recorded/rows.jsonl
node oracle/frames.mjs VSCODE parity/recorded/frames.jsonl
node oracle/view-sessions.mjs VSCODE parity/recorded/view-sessions.jsonl 400
node oracle/folds.mjs VSCODE DEFINITIONS parity/recorded/folds.jsonl 150
node oracle/marks.mjs VSCODE parity/recorded/marks.jsonl
node oracle/brackets.mjs VSCODE parity/recorded/brackets.jsonl
node oracle/diff.mjs VSCODE parity/recorded/diff.jsonl
node oracle/looks.mjs VSCODE parity/recorded/looks.jsonl
node oracle/places.mjs VSCODE parity/recorded/places.jsonl
node oracle/completion.mjs VSCODE parity/recorded/completion.jsonl
node oracle/completion-near.mjs VSCODE parity/recorded/completion-near.jsonl
CHROMIUM=... node oracle/cursor.mjs VSCODE parity/recorded/completion-sessions.jsonl 'own:completion-own?0/1/1/300'
node oracle/fuzzy.mjs VSCODE parity/recorded/fuzzy.jsonl
node oracle/snippet-variables.mjs VSCODE parity/recorded/snippet-variables.jsonl
CHROMIUM=... node oracle/cursor.mjs VSCODE build/oracle/c-cursor.jsonl vs/editor/test/browser/controller/cursor.test
CHROMIUM=... node oracle/cursor.mjs VSCODE build/oracle/c-side.jsonl vs/editor/test/browser/commands/sideEditing.test
CHROMIUM=... node oracle/cursor.mjs VSCODE build/oracle/c-paste.jsonl \
  vs/editor/test/browser/controller/columnSelectionPaste.test vs/editor/test/browser/controller/cursorMoveCommand.test
CHROMIUM=... node oracle/cursor.mjs VSCODE build/oracle/c-shift.jsonl vs/editor/test/browser/commands/shiftCommand.test
CHROMIUM=... node oracle/cursor.mjs VSCODE build/oracle/c-own.jsonl own:cursor-own
CHROMIUM=... node oracle/cursor.mjs VSCODE build/oracle/c-word.jsonl \
  vs/editor/contrib/wordOperations/test/browser/wordOperations.test \
  vs/editor/contrib/wordPartOperations/test/browser/wordPartOperations.test
CHROMIUM=... node oracle/cursor.mjs VSCODE build/oracle/c-contrib.jsonl \
  vs/editor/contrib/linesOperations/test/browser/{linesOperations,copyLinesCommand,moveLinesCommand,sortLinesCommand}.test \
  vs/editor/contrib/caretOperations/test/browser/moveCarretCommand.test \
  vs/editor/contrib/lineSelection/test/browser/lineSelection.test vs/editor/contrib/cursorUndo/test/browser/cursorUndo.test \
  vs/editor/contrib/comment/test/browser/{lineCommentCommand,blockCommentCommand}.test
CHROMIUM=... node oracle/cursor.mjs VSCODE build/oracle/c-indent.jsonl \
  vs/editor/contrib/indentation/test/browser/indentation.test
CHROMIUM=... node oracle/cursor.mjs VSCODE build/oracle/c-multi.jsonl \
  vs/editor/contrib/multicursor/test/browser/multicursor.test
CHROMIUM=... node oracle/cursor.mjs VSCODE build/oracle/c-snippet-session.jsonl \
  vs/editor/contrib/snippet/test/browser/snippetSession.test
CHROMIUM=... node oracle/cursor.mjs VSCODE build/oracle/c-snippet-controller.jsonl \
  vs/editor/contrib/snippet/test/browser/snippetController2.test
CHROMIUM=... node oracle/cursor.mjs VSCODE build/oracle/c-snippet-old.jsonl \
  vs/editor/contrib/snippet/test/browser/snippetController2.old.test
CHROMIUM=... node oracle/cursor.mjs VSCODE build/oracle/c-snippet-own-0.jsonl own:snippet-own?0/6 # And 1 to 5.
CHROMIUM=... node oracle/cursor.mjs VSCODE build/oracle/c-lines-own.jsonl own:lines-own
CHROMIUM=... node oracle/cursor.mjs VSCODE build/oracle/c-small-own.jsonl own:small-own
CHROMIUM=... node oracle/cursor.mjs VSCODE build/oracle/c-mix-more.jsonl "own:mix-own?0/1/0/60/1"
CHROMIUM=... node oracle/cursor.mjs VSCODE build/oracle/c-mix-inside.jsonl "own:mix-own?0/1/106/60/0/1"
CHROMIUM=... node oracle/cursor.mjs VSCODE build/oracle/c-mix-unknown.jsonl "own:mix-own?0/1/754/60/0/2"
node oracle/cursor-steps.mjs parity/recorded/cursor.jsonl parity/recorded/cursor-languages.jsonl build/oracle/c-*.jsonl
node oracle/ledger.mjs VSCODE
```

Any number of sessions of editing comes from other seeds of `own:mix-own`, in batches that are played and thrown away:

```sh
CHROMIUM=... node oracle/cursor.mjs VSCODE more.jsonl "own:mix-own?0/1/20000003/1600"
node oracle/cursor-steps.mjs more-steps.jsonl more-languages.jsonl more.jsonl
BLINKY_REPLAY_LANGUAGES=more-languages.jsonl build/gcc/cursor_replay more-steps.jsonl
```

The 21st of December of 2026, 116,571 of them (G2.2) had 2 that differ, both by the row of `docs/DIVERGENCES.md` about a
command that changes nothing, which the generator leaves out since then.

## More sessions

The repository has 250, and 150 grammars made by chance. With a compiled copy of VS Code there can be any number:

```sh
node oracle/sessions.mjs VSCODE more.jsonl 1000 20001
build/gcc/text_replay more.jsonl
node oracle/monarch.mjs VSCODE grammars.jsonl 900 11
build/gcc/monarch_replay grammars.jsonl
```

The brackets go in the same way:

```sh
node oracle/brackets.mjs VSCODE brackets.jsonl 500 2001
build/gcc/brackets_replay brackets.jsonl
```

The 22nd of December of 2026, 35,500 sessions with 3,950,000 answers had no difference (seeds 2001 to 37500), and
neither had the 2,000 multiples of 20 up to 40000, which are the ones with brackets too deep.

And any number of pairs of texts for the difference, from any seed:

```sh
node oracle/diff.mjs VSCODE pairs.jsonl 100000 10000000
build/gcc/diff_replay pairs.jsonl
```

And any number of sessions of folds, which are played and thrown away:

```sh
node oracle/folds.mjs VSCODE DEFINITIONS folds.jsonl 5000 300001
node oracle/finding.mjs VSCODE finding.jsonl 1500 1000000
build/gcc/finding_replay finding.jsonl
build/gcc/folds_replay folds.jsonl
```

The 22nd of December of 2026, 56,000 of them (from 100001 to 108000, 200001 to 208000 and 300001 to 340000) with 1.8
million steps had no difference, but for the rows of `docs/DIVERGENCES.md` about folds.

The 20th of December of 2026, 12,000 sessions with 970,000 steps had no difference, nor 3,433 grammars. They avoid the cases of
`docs/DIVERGENCES.md`, and each of those has its own test.

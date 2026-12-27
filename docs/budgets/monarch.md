# Monarch: the colours of each line

Monarch is how Monaco colours code. A grammar has states, a state has rules, and a rule has a pattern and what to do when
it matches. The state at the end of a line is the one at the start of the next one. ADR 0006 tried it.

## What there is

| Object | Who makes it | Size |
| --- | --- | --- |
| The languages: every grammar that an app wants, compiled | The app, once. Nothing changes after that, so all its documents and threads share it | 45 KiB for C++, 6.3 MiB for all 95. Compiling needs 1.7 MiB more, which go back |
| A lexer: the states that appeared, and the room to colour one line | One for each document | 1.6 MiB, and the system only gives what is touched |

## States are numbers

The state of a line is a stack of names, such as `root > string.double`, and maybe another language with a state of its
own. The same stack has always the same number, so comparing two states is comparing two numbers. When a line ends as it
did before, the lines after it keep their colours.

Some names appear while colouring: the end of a raw string of C++ is in the name of its state. A file with many of them would
fill the room. So whoever keeps the states of the lines says which ones are in use, and the others go away. Numbers in
use never change.

## What a line can cost

| What | Limit | What happens |
| --- | --- | --- |
| Its length | 20,000 letters of UTF-16, as Monaco | It has no colours, and the state goes over it |
| Steps of all its patterns together | 2 million | The same |
| Ways that a pattern leaves open | 65,536 | The same. The longest line of VS Code needs more than 20,000, and a string of 10,000 letters in JavaScript more than 32,768 |
| States | 4,096 stacks, 4,096 states and 2,048 names | It says that it is full, somebody makes room, and it is tried again |
| Languages one inside of another | 8 | The line has no colours |

A rule that starts with a repetition, as `\w+\s*=`, and does not match, is not tried again from the other letters of that
repetition: it would fail too. The last four of those rules are remembered, in 52 bytes of the stack. Before, the value of
a key in an `.ini` file took the square of its length.

In a line of 256 bytes or more, a pattern that fails also leaves what it found out for its next start, as
`docs/budgets/patterns.md` says. So a word of 19,990 letters in reStructuredText, a number of 19,990 digits in Verilog and as
much of a minified file of Less have their colours, in 2 to 6 ms. The word had none from 930 letters on, the number from
1,010, and Less from 11,440. The 24th of December of 2026, 53 of 10,636 lines of 19,990 letters, made with 28 pieces in the
95 languages, had none: `docs/DIVERGENCES.md` has the shortest ones.

Here a repetition counts one step for each two letters, and not for each eight as in a search. So a line that uses its 2
million steps gives up in less than 25 ms. The slowest line of each language is in `bench/limits.c`.

A grammar that never ends in Monaco ends here at the limit of steps. Of 3,600 grammars made by chance, 200 were like that.

**Going on from the middle of a line.** `bk_lexer_type_at` gives the type of the token at one column, without reading more
than it needs. Each match says the last letter that it looked at, also when it failed or looked ahead, so between two tokens
it is known how much of the line decides what was found. Those places hold for any line that is the same up to there, and
the next question starts from the last one that does. No place is inside of a token, so a rule that is only a repetition, as
the one of the blanks, also keeps up to where it was. After another language inside of the line there are none, because
looking for its end reads all of the line. The 24th of December of 2026, a quote with 4,000 cursors in a list of one line went
from 9.4 s to 30 ms in TypeScript, and from 5.4 s to 18 ms in JSON. Colouring a whole file takes 3 to 5% more instructions
for it.

## What each language knows besides its colours

`grammars/` has the 89 languages of monaco-editor 0.57.0 that have data of their own, and six that Monaco has no grammar
for: JSON, Zig, TOML, Make, CMake and plain text. Each one also says its words, its brackets and pairs, its comments,
what Enter and the indentation do, and which files it has.

## What an app sees

`blk_languages` never changes, so one is enough for a whole app. `blk_lexer` colours a line from the state of the one
before it, and is all that a piece of code outside of a document needs: a block inside a hover, or a line of a diff. The
colours of a document, kept up to date while somebody types, come with the commands of phase 2b and use the same states.

## How it is checked

- The colours that the Monarch of VS Code gives, recorded for the 95 languages. Each one reads lines of its own language and
  pieces of all the others. The 20th of December of 2026, 52,000 more lines had no difference, and neither had 408,000
  lines of TypeScript, HTML and C++, nor 150,000 hostile lines of JSON against the scanner of Monaco.
- The tests of VS Code about Monarch, with their small grammars, and 142 grammars made by chance that use all that Monarch
  has. That day, 3,433 more had no difference.
- The same lines, forgetting everything after each one.
- The type at each column of those lines, going forward, back and jumping, against the colours of the whole line. And any
  pattern over any text, which has the same answer with another text after the last letter that it looked at.
- Lines that nobody writes by hand, as 20,000 brackets that never close, in every language: each one ends inside its
  limit of steps (`hostile_test`). With the usual limits, in the 11 languages of the goals only rows of `[`, `{`, `#{`,
  `${` and `0` reach it.
- A grammar with numbers changed by chance, which has to be refused or to colour badly, and nothing else. A grammar is
  refused if a list is of words and of actions at once, if it does not start in one of its states, or if its states have
  more than 65,536 rules between all of them (the largest one of Monaco has 378).

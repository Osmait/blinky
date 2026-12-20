# Monarch: the colours of each line

Monarch is how Monaco colours code. A grammar has states, a state has rules, and a rule has a pattern and what to do when
it matches. The state at the end of a line is the one at the start of the next one. ADR 0006 tried it.

## What there is

| Object | Who makes it | Size |
| --- | --- | --- |
| The languages: every grammar that an app wants, compiled | The app, once. Nothing changes after that, so all its documents and threads share it | 30 KiB for a usual one, 5.4 MiB for the 86 of Monaco. Compiling needs 1.8 MiB more, which go back |
| A lexer: the states that appeared, and the room to colour one line | One for each document | 1.2 MiB, and the system only gives what is touched |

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
| Ways that a pattern leaves open | 32,768 | The same. The longest line of VS Code needs more than 20,000 |
| States | 4,096 stacks, 4,096 states and 2,048 names | It says that it is full, somebody makes room, and it is tried again |
| Languages one inside of another | 8 | The line has no colours |

## How it is checked

- The colours that the Monarch of VS Code gives, recorded for 86 grammars. Each one reads lines of its own language and pieces
  of all the others. The 20th of December of 2026, 52,000 more lines had no difference, and neither had 408,000 lines of
  TypeScript, HTML and C++.
- The same lines, forgetting everything after each one.
- A grammar with numbers changed by chance, which has to be refused or to colour badly, and nothing else.

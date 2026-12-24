# Patterns: the regular expressions of the language rules

The grammars of Monaco and its language files are written with the patterns of JavaScript. ADR 0006 tried an engine of our
own and kept it. This is what the real one takes, and what it does when there is too much.

## The pieces

| File | What it does |
| --- | --- |
| `rules/pattern.h` | A compiled pattern: a small program, its sets of letters, and the bytes where a match may start |
| `rules/pattern_set.c` | Sets of letters while they are being made |
| `rules/pattern_parse.c` | From the text of a pattern to a tree |
| `rules/pattern_build.c` | From the tree to the program |
| `rules/pattern_match.c` | Runs the program over a line |

`\p{…}` takes every property of JavaScript from `rules/unicode_properties.h`, which `tools/unicode` writes. Each value is a
stream of bytes: how many letters are not of it, how many are, and so on. There are 363 of them in 43 KiB, and a group such
as `L` reads several at once. `(?i:…)` changes the flags while its parenthesis is open: what they mean goes into the sets and
into the ops, so running a pattern does not look at them.

Nothing is recursive. The parser keeps what is open in an array, and so does the builder.

## Memory

| What | Size | Who owns it |
| --- | --- | --- |
| A compiled pattern | 8 bytes for each step, 24 for each set, 8 for each range of letters that are not ASCII | Who compiles it. It never changes |
| The workshop, where one is made | 0.5 MiB with the usual limits | Of one thread. It is only needed while compiling |
| The room, where one is run | 12 bytes for each way back, and one bit for each step and letter | Of one thread. A document has one |

A pattern has at most 24 groups, 8,192 nodes and 60,000 steps. The longest one of Monaco has 6,220 bytes.

## Time

Trying a pattern goes back over the ways that it left open, and that can take for ever. Two things stop it:

1. When it takes longer than it should, it marks each step and place that already failed, and does not try it again. Then
   the time is the size of the text by the size of the program. It cannot be done with references to a group, with a
   repetition whose inside may be empty, nor inside of a lookahead.
2. **There is a number of steps for all of a line.** When it ends, the answer is that it gave up, and whoever asked decides.
   It is the only promise (D17).

How many steps something takes does not depend on how many each call had: it stops, and goes on, exactly where it was.

**The ways have a limit too**, 65,536 with the usual options, and then it also gives up. So as few as possible are left open:

- A choice looks at the letter that comes before it leaves its other option open. In `(.|\n)*?` or `([^"\\]|\\.)*` there is
  only one that can go on, so they take no room, however long the match is.
- What a group or a repetition changes is only kept if there is somewhere to go back to, and once after each open way.

What still fills them is a repetition whose options take the same letters, as `(?:\w|[a-z])*`, over 65,536 letters.

## How it is checked

- What V8 answers, recorded for each pattern of the grammars and the language files, over lines of code and random text.
- The same without marks, which has to answer the same.
- A fuzzer that writes any pattern over any text.

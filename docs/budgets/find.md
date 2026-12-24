# Find with a pattern

What somebody writes in the search box with regular expressions on. `search.md` is about literals, and `patterns.md` about
the engine. Record 0012 says why there is only one. The code is `src/features/find.h`, `src/rules/pattern_hint.h` and
`src/rules/pattern_match.h`.

## The pieces

| Piece | What it does |
| --- | --- |
| The pattern | The same program as for the colours, with a hint |
| The hint | Two bytes that every match has, at a distance from each other. Each one may be any of four, for the options of a choice or for capitals |
| The window | How the engine reads a text in pieces. It has the piece of now, and asks the tree for another one only when it leaves it |
| The search | Goes from candidate to candidate, runs the engine there, and answers one match for each call |

**A line is never copied.** A line of 10 MiB is in many pieces, and a pattern with `\n` may go over the whole text, so a
copy would need a limit. The colours keep reading a line that is in one place, without paying for the window.

**There are no lines apart.** Monaco takes each line out of the text and runs the pattern on it. Here the pattern runs over
the whole text at once, and gives the same: with `BK_PATTERN_LINE_BY_LINE` no set of letters has `\n`, so nothing goes over
a line break, and `^` and `$` are the ends of a line. A pattern that names a line break, as Monaco decides it, is compiled
without that.

## Memory

| What | Size | Who owns it |
| --- | --- | --- |
| The pattern | As in `patterns.md` | Who compiles it |
| The room of the engine | As in `patterns.md` | Of one search at a time |
| The search | Under 512 bytes | The app |

## Time

1. **With letters that every match has**, such as `function` in `function\s+\w+\(`, the search of two bytes at once goes
   over the text, and the engine only sees the lines that have them. If those letters are always at the same distance from
   the start of the match, it only sees that place.
2. **Without them**, a table says at which bytes a match may start.
3. Only then the engine runs.
4. **A repetition that never has to give back** takes its letters and forgets: in `\w+\s*=`, a blank and `=` are not letters
   of a word. It is known when the pattern is compiled.
5. **If a pattern starts with a repetition**, and there was no match from one place, there is none from the other letters
   that it took. So `\w+$` reads each word once. It is not so if the pattern compared something with a group.

A call has a limit of work, as in `search.md`. **The engine can stop in the middle of a match and go on in the next call**,
because everything that it knows is in its room. So a hostile pattern takes many calls and none of them is long.

**A line has two million steps, and 16 more for each byte that the pattern goes over.** After them the rest of the line is left
without its matches, and a counter says it. A pattern that only goes on takes at most some 10 steps for each letter, so it
gets to the end of any line. They are looked at each 65,536 steps, and not when a call ends, so the answer is the same for
any work. What the lines above did not use does not count: a line that takes too long is left after the same steps at the
start of a text and at its end.

**When there is no room for more ways** (`patterns.md`), the search goes on from the next letter, and the line is counted
too: there may be a match there that nobody saw.

## Goals

Written on December 22, 2026, before any of this existed. The other side is V8, with the pattern run over each line as
Monaco does, and without counting what Monaco takes to make each line. The same file, computer and patterns, on one core.

| What | Goal |
| --- | --- |
| Each pattern of the list | Not slower than V8 |
| Each one of the list that has letters in every match | At least 2× as fast |
| One call, also with a hostile pattern | ≤ 500 µs |
| Memory that is allocated while searching | 0 |

The list: `getLineContent`, `function\s+\w+\(`, `\bconst\b.*=>`, `[A-Z]\w+Service`, `\d+`, `(\w+)\s*=\s*\1\b`,
`todo|fixme` without looking at the case, `\w+$`, `^\s*//.*$` and `zzz[a-z]+q`.

## How it will be checked

- What Monaco finds, over random patterns and texts: `oracle/find.mjs` and `find_replay`. Its own tests: `text_replay`.
- A slow model that takes each line apart and has no hint: `find_test` and `find_fuzz`. The text is in many pieces, and
  the limits of work are of every size.
- The times: `find_bench`, and `oracle/speed/find.mjs` for V8.
- The sessions of find and replace against Monaco [G5.4]: `finding.md`, which is about the box and what it writes.

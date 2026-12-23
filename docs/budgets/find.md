# Find with a pattern

What somebody writes in the search box with regular expressions on. `search.md` is about literals, and `patterns.md` about
the engine. Record 0012 says why there is only one. **This is a sketch: nothing of it is built yet.**

## The pieces

| Piece | What it does |
| --- | --- |
| The pattern | The same program as for the colours, with two things more: the letters that every match has, and whether it can go over a line break |
| The window | How the engine reads a text in pieces. It has the piece of now, and asks the tree for another one only when it leaves it |
| The search | Goes from candidate to candidate, runs the engine there, and answers one match for each call |

**A line is never copied.** A line of 10 MiB is in many pieces, and a pattern with `\n` may go over the whole text, so a
copy would need a limit. The colours keep reading a line that is in one place, without paying for the window.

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
2. **Without them**, a vector looks for the bytes where a match may start.
3. Only then the engine runs.

A call has a limit of work, as in `search.md`. **The engine can stop in the middle of a match and go on in the next call**,
because everything that it knows is in its room. So a hostile pattern takes many calls and none of them is long. After a
limit of steps in one line, that line is left without its matches and a counter says it, as with the colours.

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

- The matches of V8, recorded with the rules of `textModelSearch.ts`, over random patterns and texts.
- The same text in one piece and in many, with limits of work of every size: the matches have to be the same.
- The sessions of find and replace against Monaco [G5.4].

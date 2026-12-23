# 0006: Our own engine runs the patterns of Monaco, and Monarch runs in C

- Status: accepted on December 19, 2026
- Plan: E4, D11, D17, O5, sections 6 and 7
- Changed by [0012](0012-find-with-our-engine.md): find uses our engine too, and there is no PCRE2
- Code: `e4/` in the branch `phase-0`

## Context

The language rules and the grammars of Monaco are patterns of JavaScript. The core cannot have V8 inside. E4 asked
whether a small engine of ours accepts all of them, answers the same, and is fast enough to colour with Monarch.

## What was done

- **An engine** in C over UTF-8. A pattern becomes a small program, and trying it goes back over an explicit stack. If
  it takes longer than it should, the places that already failed are marked and never tried again. There is a limit of
  steps.
- **Monarch** in C. The grammars become data before, with a script, and the core reads no JavaScript. States are
  numbers, so the state of a line takes 4 bytes.
- V8 is the judge of the patterns, and the Monarch of VS Code is the judge of the colours.

## Results

**Patterns.** Every one of the 1,748 different patterns is accepted: 86 grammars, 56 language files, and the ones made
while colouring. In 2.6 million matches, 12 were not the same as in V8. Eleven have an emoji in a pattern without the
flag `u`, where V8 sees two letters and can stop in the middle. One, with a backreference, had no steps left.

**Colours.** No line is different from Monaco, also with the WASM build:

| Text | Lines | Tokens | Lines that are different |
| --- | --- | --- | --- |
| TypeScript | 141,958 | 1,414,003 | 0 |
| HTML with scripts and styles inside | 87,658 | 1,308,751 | 0 |
| C++ with 3,000 raw strings | 178,442 | 925,191 | 0 |
| The 86 grammars, with pieces of every language (native only) | 39,436 | 153,636 | 0 |

**Speed**, with 100 MiB of each text. The worst of three rounds, two of them with the computer 88% busy:

| | Limit | TypeScript | HTML | C++ |
| --- | --- | --- | --- | --- |
| Speed | 10 MiB/s | 32.7 | 31.0 | 41.4 |
| A line of up to 1,000 letters, p99 | 100 µs | 6.2 µs | 11.0 µs | 4.1 µs |
| 100 MiB | 10 s | 3.1 s | 3.2 s | 2.4 s |
| State of the lines | 0.25× the text | 0.090× | 0.056× | 0.111× |

In WASM, with Node, it makes 23 to 33 MiB/s. The module takes 70 KB and has no imports.

**Hostile lines.** A limit for each pattern was not enough: a line of 20,000 `[` in MDX took 13.6 s, because every
letter starts again. With a limit of 2 million steps for the **whole line**, the worst of 10,148 hostile lines took 12
ms. The worst real line needs 34,707 steps. A line that gives up has no colours, and the next one goes on from the
same state.

**PCRE2 in a fixed block.** Eight patterns over 1 MiB used at most 21 KB, and worked with a block of 4 KB. Nothing was
left behind. Its JIT was not used, because it takes executable memory on its own.

### What find and snippets need

| | Ours | PCRE2 | V8 |
| --- | --- | --- | --- |
| Transforms of snippets: groups, lookahead, `i`, `g` | Yes | `.` and `$` see other ends of line | Yes |
| Backreferences and lookbehind | Yes | Yes | Yes |
| `\p{Lu}`, `\p{Script=Greek}`, `\p{Emoji}` | **No**, only the five that grammars use | Yes | Yes |
| `^` and `$` in each line (`m`), and `.` with `\n` (`s`) | **No** | Yes | Yes |
| `(?i:…)` | **No** | Yes | Yes |
| `[^]` | Yes | **No** | Yes |
| `[\p{L}--[a-z]]` (`v`) | **No** | **No** | Yes |

With all the patterns of the grammars, PCRE2 refuses 16 of 1,748 and answers something different in 81. The reasons seen
are the ends of line (`\r`, U+2028), what `\s` and `\w` contain, and `ſ` and `K` without case. Each one goes to
`docs/DIVERGENCES.md` in phase 5a.

## Decision

1. Monarch and the language rules use **our engine**. PCRE2 stays optional and only for find, as O5 says.
2. The grammars are converted to data when the core is built.
3. The limit of steps is for the whole line.

## What phase 1 and phase 4 have to change

- **D17 promised linear time, and this engine does not have it.** The marks do not work with loops that may match
  nothing, such as `(a*)*b`, nor inside a lookahead. They are also not enough when a pattern has many parts, such as
  `(?:a?){30}a{30}`. Those end because of the limit. The owner chose on December 19 to keep the limit of steps for the
  whole line, instead of paying for a second way to run a pattern. D17 says so now.
- **Some harmless lines give up.** 1,000 zeros in C++ need more than a million steps, and a word of 20,000 letters in
  ABAP fills the stack. Monaco colours them.
- **Names are never forgotten.** Each new tag or raw string adds a name and a state. Here the room ends in an
  assertion. The real one has to drop the ones that no line uses.
- **The state of a line has to be saved by spans.** With 4 bytes for each line, a text of very short lines goes over
  0.25×. Only 2% to 6% of the lines have a state different from the one before.

## What it does not say

- The grammars are the ones of monaco-editor **0.57.0**, from npm, and not of the commit `0418f24` that the plan pins.
  The Monarch that judges them is the one of the pinned VS Code.
- All the embedded languages were ready from the start. In Monaco they may arrive a moment later.
- PCRE2 was not built for WASM.
- The grammar of C++ never closes a raw string with a dot in its mark, such as `R"a.b(`. It is like that in Monaco too.

# 0012: Find uses our own regex engine, and there is no PCRE2

- Status: accepted on December 22, 2026, by the owner. How it is built is not decided here
- Plan: D17, O5, phase 5a, G5.4

## Context

The plan had two engines: ours for the colours and the language rules, and PCRE2, in an optional module, for what a
person writes in the search box. The owner asked for the best speed possible and for no dependencies.

Record [0006](0006-own-patterns-and-monarch.md) says what is known. Our engine agreed with V8 in all but 12 of 2.6 million
matches. PCRE2 answered something different from JavaScript in 81 of 1,748 patterns, and its fast mode takes executable
memory on its own, so it was never going to be used here.

## Decision

1. Find, replace and the pattern of a transform use the engine in `src/rules`. The `pcre2` module does not exist.
2. **What find has to accept is what Monaco accepts.** It makes its patterns with the flags `g` and `u`, with `i` if the
   case does not count, and with `m` if the pattern can go over a line break. It never uses `s` nor `v`.
3. The promise is the one of D17: a limit of steps, and an answer that says that it gave up.

## What is missing

- `\p{…}` with every property of JavaScript. Today it has the five that the grammars use. The categories can be made from
  `data/unicode`. The scripts, such as `\p{Script=Greek}`, need `Scripts.txt` and `ScriptExtensions.txt`, which are
  in the repository since the same day. The second one says `Grek` and not `Greek`, and JavaScript takes both, so the
  short names are needed too.
- `(?i:…)`, and letters without case outside of ASCII, also in a backreference.
- A match that goes over the pieces of the text, and over many lines.

## Speed

Most lines of a file have no match, so what counts is how fast they are left behind. A pattern usually has some letters
that every match needs. The search of literals already looks for two bytes at once in 16 places, so the engine only has to
run in the lines that have them. A pattern without such letters depends on the engine itself.

`docs/budgets/find.md` will have the sketch, and the goals are written there **before measuring**. V8 turns a pattern
into machine code, and this core cannot do that. So nobody can say yet that every pattern is faster than in Monaco.

A first look, with the computer busy: over 16 MiB of TypeScript, line by line, V8 went through eight of ten usual
patterns at 350 to 1,200 MiB/s, and through the other two at 35 and 69.

## What it costs

- The work that PCRE2 would have saved, and its tests against V8.
- What PCRE2 has and JavaScript does not is not in find. Monaco does not have it either.

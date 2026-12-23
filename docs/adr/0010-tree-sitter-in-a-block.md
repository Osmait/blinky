# 0010: tree-sitter runs in a block of memory that is dropped whole

- Status: accepted on December 22, 2026, with one more try from zero after a key that fills the block
- Plan: E7, D11, D16, D18, sections 4 and 10
- Code: `e7/` in the branch `e7-tree-sitter`, made from `phase-0`. `make -C e7 check SIZES=sizes` repeats everything

## Context

tree-sitter does not handle a failed allocation: it ends the process. In libeditor a text of 14 bytes made it grow to 17
GB. E7 asked whether it can run out of memory without harming anybody.

The text is the same one: `({t,c/*:):X.E ` with its last space, from `docs/architecture/syntax.md` of libeditor. Only
the grammar of **TSX** grows with it. The ones of TypeScript and JavaScript parse it.

## What was done

- **One block for each document**, with the parser, the trees and all that they use meanwhile. When it is full, a
  `longjmp` leaves tree-sitter in the middle, and the block is empty again without visiting it. The assertions of
  tree-sitter end the same way.
- **tree-sitter 0.27.0 with its names prefixed**, and ten grammars: C, C++, Zig, Rust, Go, JavaScript, TypeScript and
  Python, and also TSX and JSON. The plan says "the 8 languages" and does not name them: these are the ones of G2.3
  whose grammar was on this computer, without JSON.
- **The core of `main`** (`46974f7`) around it: its text, its undo and its decorations as colours.
- The protections were also taken away, one by one, and then the checks have to fail.

The first idea of the plan worked and there was no redesign. It needed two changes inside of tree-sitter that the plan
did not expect, for the pause and for the stack of the thread. They are some 80 lines in two files, in
`e7/private.patch`.

## Results

| Criterion | Result |
| --- | --- |
| 1. The text of 14 bytes with 64 MiB | **Met** |
| 2. Two documents in two threads | **Met** |
| 3. An app with its own tree-sitter | **Met** |
| 4. Pause, and run out | **Met, with a patch.** Without it, a pause changes the tree in 72 of 2,000 cases |
| 5. WASM | **It works**, with and without `setjmp` |
| 6. The regex of the queries | **Met**, with the engine of `src/rules` |
| 7. The largest file | **Set**, in the table below |

**1. A full block.** One key opens the comment. The block was full after 45,077 checks, and the process never had more
than 93 MiB. The text, 34,220 old colours and 6 steps of undo and redo were the same, and another document got the same
colours as before. Two more things were tried:

- Abandoning tree-sitter in **each one of its 5,485 allocations**, over a small text of each language, and also while it
  compiles a query. It always started again with the same tree and the same colours, with ASan and UBSan.
- Counting every `malloc` of the process: none came from tree-sitter. With only `TREE_SITTER_REUSE_ALLOCATOR` there are
  6, because the scanner of **Python calls `calloc` and `free` by their names**.

**The stack of the thread also has an end**, and a block does not protect it. Two functions of tree-sitter call
themselves once for each node of a stack. In C, `(x)*` again and again took 505 KiB of stack with 32,000 bytes, and
1,005 KiB before the block was full. Many threads have less than that. Now the two look at the stack first, and more
than 256 KiB is as a full block. Random texts reached that in C and in Go.

**2. Threads.** 60 rounds of two documents at once, with 1,200 keys meanwhile. One of them was full 12 times, and the
other one never noticed. TSan, ASan and UBSan found nothing. With one current block for both, it breaks at once.

**3. Names.** The 302 names that tree-sitter and its grammars show can be prefixed **without changing their code**, with
a list of `#define` made from the objects. Some do not start with `ts_`, such as `range_within`. The app had its own
tree-sitter in the same program (0.27.0), and in the library of the computer (0.26.9), with its own allocator. It paused
a parse, ours was full, and the app went on to the same tree. Its allocator saw nothing. Without the prefix, it sees
ours.

**4. Pauses.** tree-sitter asks every 100 operations, and it stopped at each one of its checks: from 239 to 585 pauses
in 58 KiB. Each time another thread went on. With the patch, no operation is done twice and the tree is the same in
2,000 of 2,000 cases, also after a key. The original goes back to the first version of its stack, forgets the token that
it had, and balances the tree in another way. It changed fields and even the number of nodes, always in text with
mistakes.

**A check does not come for each letter**, only for each operation. A comment of 8 MiB is one token: it has no checks,
and nobody can stop it for 40 to 74 ms (provisional).

When it runs out, it does not start again with the next keys. It starts from zero when the app asks or when the text has
half the size, and not with one byte more.

**5. WASM**, with the same documents and no imports, in Node 24:

| Way | What a full block does | What it needs |
| --- | --- | --- |
| Trap | The module stops, the page catches it and calls `recover` | A page that catches. `recover` also puts back the pointer of the stack |
| `setjmp` with exceptions of WASM | The same as native. The old and the new form work | An engine with exceptions, and three small functions of ours |
| Keeping some room free, and stopping at the next check | Nothing special | **It is not enough.** With 2 MiB free, one step asked for more. With 8 MiB it worked for this text only |

If tree-sitter calls itself too many times, the stack of the **engine** is full, which our check does not see. That is a
`RangeError`. The way with the trap recovers from it too, and exceptions alone would not.

**6. Queries.** The files of queries have 14 different regex, and there are 6 more in the ones of VS Code. Our engine
takes the 20. In 3.2 million matches with the text of real nodes, none was different from V8. The three `#lua-match?` of
Zig are patterns of Lua, and mean the same as a regex. There are other predicates too, such as `#eq?`, `#any-of?` and
`#is-not?`. tree-sitter only keeps them, so we have to run them.

**7. The largest file, with 64 MiB.** Five mixes of real files for each language. "Opened" is only opening it. "Edited"
also makes 24 keys, and the first ones open comments and strings near the start:

| Language | Opened | Edited | Tree and parser, times the text | **Limit** |
| --- | --- | --- | --- | --- |
| C | 2.31 to 3.12 MiB | 1.59 to 2.89 MiB | 20 to 27× | **2.25 MiB** |
| C++ | 2.48 to 2.75 MiB | 2.14 to 2.37 MiB | 23 to 25× | **2.25 MiB** |
| Zig | 1.56 to 1.88 MiB | 1.44 to 1.73 MiB | 34 to 41× | **1.5 MiB** |
| Rust | 2.16 to 2.42 MiB | 0.64 to 2.15 MiB | 26 to 30× | **2 MiB** |
| Go | 2.03 to 2.72 MiB | 0.88 to 2.08 MiB | 23 to 31× | **2 MiB** |
| JavaScript | 2.39 to 3.28 MiB | 1.98 to 2.56 MiB | 19 to 27× | **2.25 MiB** |
| TypeScript | 2.45 to 2.55 MiB | 1.80 to 2.44 MiB | 25 to 26× | **2.25 MiB** |
| Python | 2.05 to 3.12 MiB | 1.08 to 1.95 MiB | 17 to 28× | **2 MiB** |
| TSX | 2.47 to 2.80 MiB | 2.10 to 2.44 MiB | 22 to 26× | 2.25 MiB |
| JSON | 6.25 to 6.94 MiB | 6.10 to 6.63 MiB | 9 to 10× | 6 MiB |

The limit is where every mix could be opened. **The 3 MiB of the plan were too many**, and Zig was the worst one.
Between "edited" and the limit, a key that opens a comment or a string may fill the block. No limit makes it impossible:
`!` again and again takes 1,136 times its size in Zig, so some 57 KiB would fill it. So the limit only avoids useless
work, and the block is what protects.

## Decision

1. E7 is met. Phase 4 may use tree-sitter as an option, as D11 says, with a block for each document.
2. The private copy has a patch of its own, in two files of the runtime and none of the grammars.
3. In WASM the way with the **trap** is the one to use, because it also covers the stack of the engine. The page has to
   catch every error and call `recover`.
4. The limits of the table are the first ones.

## What phase 4 has to do differently

- **`TREE_SITTER_REUSE_ALLOCATOR` is not enough.** `malloc`, `calloc`, `realloc` and `free` change their name in every
  grammar too, and a check of the objects refuses one that asks libc for memory.
- **It needs a limit of steps as well.** The text of 14 bytes takes more than 3 s of a core until its block is full
  (provisional). Real text needs 3 to 11 checks for each KiB.
- **Trees never leave their job.** A block is of one thread at a time, so the job answers with colours and not with a
  tree.
- **A key does not call tree-sitter**, because `ts_tree_edit` allocates. The writer keeps a list of edits for the job.
- **An edit needs a column that `blk_change` does not have:** the one of the old end, in bytes. The text of before is
  needed to know it.
- **Colours that arrive late have to be moved** through the keys written meanwhile. Here they were only thrown away.
- **Queries have their own block**, one for each language. Compiling needs up to 4.8 MB (C++), and what stays takes 20
  KB at most.
- **The scanners ask libc what a letter is**, so the locale of the app changes the tree: 12 of 130 small texts were
  different between `C` and `C.UTF-8`. Our copy needs its own `iswalpha` and the like.
- **Each job says how much stack it has.**
- **STYLE.md forbids `setjmp`**, so this module needs a written exception. The private copy also has one pointer for
  each thread, which is not part of any object.

**What the owner decided:** the rule of section 4 was hard when an edit fills the block, because then the old tree is
in it too. With files of the size of the limit and one key near the start, 75 of 400 keys filled the block, most of
them in Python, C and JavaScript. **72 of those 75 texts fit from zero**, without the old tree. So one more try from
zero, right after, keeps tree-sitter in almost all of them. The owner accepted it on December 22, and section 4 says
so now. The experiment measured that those texts fit, but it did not build the second try: phase 4 does, with its
test.

## What it does not say

- **HTML and Markdown** were not tried: their grammars are not on this computer. Neither were grammars with languages
  inside.
- Nothing proves that no other text breaks tree-sitter. Random texts ran for 25 seconds for each language. No assertion
  of tree-sitter failed in them.
- Running a query over a tree has no limit of steps here, only of memory. tree-sitter has a callback for it that was not
  used. The module uses it since December 23, 2026: a fuzzer found texts that needed it.
- Every time here is **provisional**: the computer was busy.
- The colours are only counted and compared before and after. Nobody looked at whether they are good, and the predicates
  were not applied to them. That is G4.1.
- WASM was only tried in Node 24. Safari, Firefox, other engines, and threads inside of WASM are not proven.
- Only Linux with clang and x86-64. The programs of the experiment were not built with gcc nor for 32 bits. macOS and
  Windows were not tried.
- With this version of glibc (2.44), TSan stopped also a program of ten lines that uses `longjmp`. That build used the
  one of the compiler instead, so the `longjmp` of glibc was seen with ASan and UBSan, and not with TSan.
- The regex were compared with V8. Other editors run them with the engine of Rust, which takes things that JavaScript
  does not, such as `(?i)`. None of these queries has them.

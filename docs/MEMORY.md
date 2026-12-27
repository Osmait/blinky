# Memory

Section 4 of `PLAN.md` has the contract with the app, and what happens at each limit. This page says how to write
code that follows it.

## The life of an object

1. **Measure.** The function that creates it runs over `bk_arena_measure()`, and counts.
2. **Ask.** The app gives one block of that size. This is the only moment when something can be missing.
3. **Share out.** The same function runs again over the block. The sizes are equal because the code is the same.
4. **Seal.** `bk_arena_seal()`. From here on, asking for memory stops the program.
5. **Close.** `bk_app_memory_release()`, and the app takes its block back. Nothing is released piece by piece.

```c
static void thing_layout(thing *self, bk_arena *arena, const thing_options *options) {
    const uint64_t nodes_bytes = (uint64_t)sizeof(thing_node) * options->node_count_max;
    self->nodes = bk_arena_take(arena, nodes_bytes, alignof(thing_node));
    if (!bk_arena_is_measuring(arena)) bk_memory_forbid(self->nodes, nodes_bytes);
}
```

## Rules

- **One owner.** The header says who it is. A pointer that is only borrowed says until when it is valid.
- **What comes and goes lives in an array with a list of its free places**, and is named by its index, which takes 4
  bytes. The section below says how.
- **Check first, change later.** A function makes sure that everything fits before its first change. So an error
  leaves nothing half done, and there is nothing to undo.
- **Sizes are `uint64_t` and offsets are `uint32_t`.** `size_t` only appears in `src/base`, next to a pointer.
  Multiply after widening: `(uint64_t)count * size_bytes`.
- **A piece of an arena has undefined contents**, and so has a place that is taken again.
- **No arrays of variable length and no recursion**, so the stack has a known size.

## Places that come and go

Each structure keeps its own list of free places, inside of the places themselves, so the list takes no memory. There
is no pool for all of them: it would need 4 bytes more for each place, and each one has something that the others do not.

| Structure | What a free place still has | What catches a use that comes too late |
| --- | --- | --- |
| `text/marks.c`, `text/anchors.c` | Its age, because the app may ask with an old number | The age, in every build, and AddressSanitizer for the rest |
| `base/tree_nodes.c` | Who points to it, the next one, its count and its level | An assertion, and AddressSanitizer for its items |
| `text/blocks.c` | Nothing of the text. Its state is in a table apart | AddressSanitizer |
| `rules/names.c` | A size that no name has | An assertion, and AddressSanitizer for its letters and for the places that nobody used |
| `rules/lexer.c`, `language/bracket_tree.c`, `features/diff_walk.c` | Nothing. The next one is in it | AddressSanitizer |
| `language/indents.c`, `language/given_tokens.c` | Nothing. The list is in a table apart | AddressSanitizer |

The room of a key of Vim (`modules/vim/scratch.c`) is not a list, but what goes back is forbidden too, and so is what is
left at the end of each piece.

- Take the places that nobody used in order, with a count, and not from the list. So nothing writes in all of them when
  the object is created, and the system does not give their pages before they are needed.
- Forbid a place when it goes to the list and all of them when they are created, and allow it before reading the next one
  of the list. What has to be read in a free place goes first in its struct: `bk_mark_node` is an example.
- AddressSanitizer knows the memory by 8 bytes. In a place whose size is not a multiple of 8, what shares them with the
  start of the next place may not be caught. An anchor has 12 bytes: its place is always caught, and its side in one of
  each two.

## Why the sanitizers still work

AddressSanitizer watches `malloc`, and here nobody calls it. So `src/base/memory.h` tells it what can be used:

| Error | How it is caught | Proved by |
| --- | --- | --- |
| Using a mark or an anchor that was given back | Its bytes are forbidden until it is taken again | `memory_mark_released.c`, `memory_anchor_released.c` |
| Using a name, a token, a line, a bracket or a room of Vim that went back | The same | `memory_free_place.c`, `memory_vim_released.c` |
| Using a block of the heap of the web that was given back, or what is after its end | The same, in `web/heap.c` | `memory_web_released.c` |
| Using a block of the edited text of a large file that went back, or what is after its text | The same | `memory_large_released.c` |
| Writing after the end of a piece | 16 forbidden bytes between two pieces, only in those builds | `memory_past_end.c` |
| Reading what nobody wrote | Each piece is marked for MemorySanitizer | `memory_undefined.c` |
| Giving back twice, or an index out of range | An assertion, in every build | `marks_test.c`, `anchors_test.c` |

A new structure that keeps its own free space must use `bk_memory_forbid` and `bk_memory_allow` too. The layer of the web
includes nothing of `src/`, so its heap has two functions of its own. Writing after
the end of a place **into the next one in use is not caught**: they are side by side.

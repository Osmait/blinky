# Memory

Section 4 of `PLAN.md` has the contract with the app, and what happens at each limit. This page says how to write
code that follows it.

## The life of an object

1. **Measure.** The function that creates it runs over `blk_arena_measure()`, and counts.
2. **Ask.** The app gives one block of that size. This is the only moment when something can be missing.
3. **Share out.** The same function runs again over the block. The sizes are equal because the code is the same.
4. **Seal.** `blk_arena_seal()`. From here on, asking for memory stops the program.
5. **Close.** `blk_arena_close()`, and the app takes its block back. Nothing is released piece by piece.

```c
static void thing_layout(thing *self, blk_arena *arena, const thing_options *options) {
    blk_pool_init(&self->nodes, arena, &(blk_pool_options){
        .item_size_bytes = sizeof(thing_node),
        .item_alignment_bytes = alignof(thing_node),
        .count_max = options->node_count_max,
    });
}
```

## Rules

- **One owner.** The header says who it is. A pointer that is only borrowed says until when it is valid.
- **What comes and goes lives in a pool**, and is named by its index. The index takes 4 bytes, and using one that
  was given back is caught.
- **Check first, change later.** A function makes sure that everything fits before its first change. So an error
  leaves nothing half done, and there is nothing to undo.
- **Sizes are `uint64_t` and offsets are `uint32_t`.** `size_t` only appears in `src/base`, next to a pointer.
  Multiply after widening: `(uint64_t)count * size_bytes`.
- **A piece of an arena has undefined contents**, and an item of a pool is full of zeros.
- **No arrays of variable length and no recursion**, so the stack has a known size.

## Why the sanitizers still work

AddressSanitizer watches `malloc`, and here nobody calls it. So `src/base/memory.h` tells it what can be used:

| Error | How it is caught | Proved by |
| --- | --- | --- |
| Using an item that was given back | Its bytes are forbidden until it is taken again | `memory_released.c` |
| Writing after the end of a piece | 16 forbidden bytes between two pieces, only in those builds | `memory_past_end.c` |
| Reading what nobody wrote | Each piece is marked for MemorySanitizer | `memory_undefined.c` |
| Giving back twice, or an index out of range | An assertion, in every build | `pool_test.c` |

A new structure that keeps its own free space must use `blk_memory_forbid` and `blk_memory_allow` too. Writing after
the end of an item **into the next one in use is not caught**: items of a pool are side by side.

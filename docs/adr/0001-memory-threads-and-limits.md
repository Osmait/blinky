# 0001: Memory, threads and limits

- Status: accepted on December 19, 2026, before the first experiment
- Plan: D3, D5, D6, D15, D16, T1, T2, T15

## Context

The tree of the text, the undo and the view depend on who owns memory, who may call what, and what happens when
something is full. Deciding it after writing the tree means writing it twice.

## Decision

The tables "Memory and threads" and "What happens at each limit" of section 4 of `PLAN.md` are the contract. They are
not copied here, so that they cannot say two things. In short:

1. All the memory of an object is reserved when it is created, through the allocator of the app. Only create, open,
   `reserve` and destroy call it, and always from the thread of the writer.
2. One thread writes in a document. Any thread reads a snapshot, and may release it: it goes into a queue without
   locks, and the writer takes back a limited number of nodes in each edit.
3. Text and undo share their room, because undo points to the text and does not copy it. The room to recover memory is
   apart, and no edit can use it.
4. A key forgets the oldest undo before it is refused. It is only refused when a snapshot holds the memory, or when the
   text alone fills the document after a warning that nobody heard. Larger edits are refused without forgetting
   anything, and say how many bytes are missing.
5. A refused operation changes nothing. A sequence that needs tokens is the only one that stays open, in one group of
   undo, and cancelling it undoes all of it.
6. The core has no clock. Every budget is a number of steps.

## What would change it

- E2 fails in what it reserves: the owner chooses between 2.25× and allowing the text to allocate (O10).
- E7 shows that tree-sitter cannot live inside a fixed block: it stays out of the process, and the contract does not
  change.

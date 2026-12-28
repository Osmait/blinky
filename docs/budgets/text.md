# Sketch: the text of a document

Plan: steps 5 and 6 of section 12, D2, D3, D16, D19, D22, and ADR 0004.

## Pieces

- **Blocks** hold the bytes. One block has 2^n bytes, from 1 KiB to 64 KiB. What is written in it never changes, so a
  snapshot reads it without asking anybody. The last byte is never used: then two pieces of different blocks can never
  join, and the sums of one block fit in 16 bits.
- **Marks** keep the sums before each 256 bytes of a block. Finding a place inside a piece reads one mark and up to
  256 bytes.
- **The tree** says in which order the pieces go. Its four sums are bytes, line breaks, code points and UTF-16 units.
- **Records** are the undo: where each edit was, how much it wrote, and what it took out. They point to the text and
  never copy it.

## Going on from a place

A search goes from the root to a piece, some hundreds of instructions, and a command over 20,000 lines asked for each line
five times or more. Who goes over a text keeps a `bk_reader_near`, 32 bytes with the last piece and its leaf, and the piece
after it needs no search. `bk_reader_seen`, 80 bytes, has two of them and the last line, so asking for the same line or for
the next one only reads the text up to its end. They are of who reads, on its stack or in the executor, and never of the
reader, which threads share. Nobody keeps one after the text changes.

The edits of a command, its undo and its redo go one after the other too. What is before an edit does not move, so the sums
of the next place come from counting the bytes from where the last edit starts, if they are 256 at most.

## Memory

For a limit of `T` bytes, which the text and its undo share:

| What | How much | Why |
| --- | --- | --- |
| Blocks | `T` × 1.10 + 6 blocks | 1/15 of garbage before recovering, and 1/32 where the recovery copies |
| Marks | 2.4% of the blocks | 6 bytes for each 256 |
| Nodes | `T` × 0.14 + 64 nodes | Pieces of 256 bytes with nodes a bit more than half full |
| Nodes for the edits | 993 bytes × `edits_max` | Two nodes for each edit, so a command of so many never lacks them, nor its undo. The API gives 1,000 with zero |
| Changes that are told | 48 bytes × (`changes_max` + 1) | The API gives 16,384 with zero, and the same as `edits_max` with a number |
| Records | 32 bytes for each step of undo | A ring. The oldest one leaves. There are 65,536 by default, 2 MiB: each cursor needs one for a word |
| Snapshots | 16 of 96 bytes | Fixed |

Everything belongs to the document. It is reserved when it is created, and only `bk_document_reserve` asks for more. What
was reserved before stays where it was. There are at most 32 regions, so what is missing is never less than half of the
limit, and a document grows to some 3.6 GiB: its blocks, with the ones
of garbage, are up to 4 GiB.

## When something does not fit

`bk_room_make` knows before the first change if a command fits. It counts the nodes as if everything that may be
forgotten was, and as if there were no snapshots. If they are not enough even so, nothing is forgotten and no snapshot
is blamed: the answer says how much to reserve. What only a snapshot holds is in no count of bytes, and its blocks are not
free either, so while there is one the answer counts the blocks that are missing too, and one reserve is enough. With the
bytes alone, 15 of 1,154 edits that were refused in random documents needed a second one.

A command with more than `edits_max` edits also counts what its undo needs, so nothing is written that cannot be undone: the
nodes of the whole undo, and after the command at least the ones that one change of it may need. Undo is counted in the order in which it goes: a tree gives its nodes back only when its turn
comes, so the middle of a step may need more than its end.

Undo looks for the room of its redo before it goes back without it, and that moves text and splits pieces. So for a step
of more than `edits_max` edits there is one node more for each seven blocks in use, both to accept a command and before the
first old step is forgotten for it. Without them, undo was one to three nodes short in 1 of each 20 random documents
that were filled with single edits.

Next to a snapshot a change copies the nodes that it reads, once: after that they are only of the text. So what a command
needs is counted against the nodes that no other version has, and an app that asks for the room of some edits gets the
copies too. The box of find replaces next to its own snapshot, and the first round pays most of them.

**Only what takes out more than one piece needs a tree**, and a tree is a node of 3.5 KiB at least. What fits in one piece
stays in its record. `edit.c` looks at the pieces of the text to count them, also for undo and redo, where it follows the
records to know where each one is now. Making room moves text and splits a piece at the end of each block, so there is one
more tree for each block in use, and it counts again after. It used to count a tree for each removal of two bytes or more:
replacing a word in each of 800,000 lines asked for 3.7 GB, and it was refused.

What undo takes out is kept for redo, and a word typed with thousands of cursors needs a node for each one. If there is no
room for that, undo gives the text back and redo goes away: nothing of before is lost for what nobody asked yet. So undo
asks in three turns: with its redo, without it, and only then forgetting the oldest undo.

**The number of a content has 40 bits inside**, which are 35 years of a thousand edits each second. A record has room for
them in its 32 bytes: 8 bits are where the flags had some that nobody used. The records are in the order of these numbers,
so they cannot start again inside. An app sees the low 32 bits, and `version`, which has 64, says which of two texts with
the same ones it is: each new content is a new version too.

**A step of undo is not left without its first half.** Only the records that a command adds are counted, and a key that
goes on typing, or deleting, adds none. When the nodes of the undo of its step are missing, or the text, what that step
holds and what is new have more bytes than the limit, the key is refused with what to reserve, and the step stays. Before,
its first keys were forgotten, and undo left a text that nobody wrote: with 1,600 cursors, from the second key of a word, and
with one that replaced nearly all of the text. It is forgotten only if the document cannot grow any more, or if its records
pass `undo_steps_max`, where more memory is of no use.

**No edit waits for all of the recovery.** A text with thousands of random edits runs out of nodes before it runs out of
bytes. The recovery wins some by joining pieces, but it may go over all of the text to win a few. So after 512 steps in
one edit, less than 2 ms, the oldest undo is forgotten if its nodes are the ones that are missing, looking at 2,048 records
at most. It is only for edits that may forget, and without snapshots. The recovery also sees again only the records that
changed since it saw them, and not all of the document. The 23rd of December of 2026, in one shared computer:

| 150 bytes replaced in random places | Longest edit before | Now |
| --- | --- | --- |
| 64 MiB with 8 MiB to spare, 400,000 edits | 37 to 68 ms | 1.7 to 1.9 ms |
| 32 MiB in a document created with 64 KiB, from one paste | 6 s | 3.1 ms |

What is left: if the oldest 2,048 records only wrote text, they have no nodes, and an edit took up to 34 ms.

## The guess of the indentation

`guessIndentation` of Monaco, which an app asks once when it opens a file. It keeps nothing: about 100 bytes on the
stack, with the counts of each size from 2 to 8 and the places of the last line that had text. Of each of the first
10,000 lines it reads the indentation, its last byte and one more letter, never the whole line.

## Who can wait

Only the writer. A reader never takes a lock and never waits. When it releases its snapshot, it pushes it into a list with
one atomic exchange, and the writer takes it from there in its next edit.

## How it is checked

- One array of bytes, with every old version copied whole, against the document. The same model feeds the fuzzer. It
  knows how much room there must be, so it also notices when an edit is refused without a reason.
  Inputs that it found once stay in `tests/text/document_found.c`, and `edit_test` runs them.
- `document_check` of the tests goes over the tree, the undo and the blocks, and adds up again every number that is kept.
- The guess of the indentation against the ones that Monaco makes, in its own tests and in texts by chance.
- A thread that reads snapshots while another one edits, with ThreadSanitizer.

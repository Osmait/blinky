# 0016: Editing together is a structure that joins by itself

- Status: proposed on December 25, 2026. The owner has not looked at it yet
- Plan: `docs/FUTURE.md`, before version 1.0

## Context

Several people write in one document. Their edits come late, repeated and out of order, and one of them may be away for
hours. All the copies have to end with the same text, and undo has to take back only what one did. The network is of the
app.

There are two families. In the first one, a server puts all the edits in one order, and each computer moves its own ones
over what comes (OT, as Google Docs). In the second one, each letter has a name that never changes, and any order gives
the same text (CRDT, as Yjs, Automerge or Zed).

Monaco has none. Its `applyEdits`, which is what a program gives the edits of others with, says that it "can have dire
consequences on the undo stack": the undo of one person breaks when another one writes.

## Numbers

From an experiment that was thrown away, on the Ryzen 5 5600X, with clang -O2, a file of 1 MiB, and without the
document.

| | Order of a server | Joins by itself (RGA by runs) |
| --- | --- | --- |
| Memory for an edit | 12 bytes and its text, for the ones that wait. The server keeps them all | 64 bytes for a run and 24 for an edit: 17 bytes of runs for each key of a session of 100,000 |
| A key | An entry in a list | 0.13 µs p50, 0.84 µs p99 |
| Joining 10,000 edits, with none of mine waiting | Nothing | 9.1 ms |
| The same with 1,000 of mine | 10.6 ms | 7.0 ms |
| The same with 10,000 of mine | 196 ms | 8.4 ms |
| Undo of only mine: one edit of another over 65,536 steps | 119 µs each | Nothing: undo names its letters |
| Who has to understand the edits | Each computer, and a server that all of them reach | Each computer |

## Decision

1. **A structure that joins by itself.** The order of a server costs less while everybody is there and has nothing to
   undo. It costs more just in what was asked for: hours away, and undo by author. And an app without a server that
   knows about texts could not use it.
2. **RGA, by runs.** Its rule for two people in the same place needs only the letter before and one number, and the
   place is found by going down a tree. The rule of Yjs goes over all that others wrote there, so one message could make
   it slow.
3. **Undo is an edit** that turns others off, as Zed does. Undo that writes the text again gives new letters: what
   somebody wrote inside of a word that was deleted would end beside it, and not inside.
4. **The history of the document stays**, with two numbers for each step in place of its text. The other way was to move
   all of it for each edit of others.
5. **One format.** A message, a state and what is missing are the same edits. There is one reader to check and to fuzz.
6. **All that is seen is written at once.** A step changes the runs, and then the document gets the difference in one
   command. Joining 10,000 edits is one change on the screen, and what came and went is never written.

## Consequences

- Deleted letters are kept while the session lasts, and so is the list of edits. It has a limit, and an app starts a new
  session when it wants that memory back.
- Two people who write *backwards* in the same place at the same time, each letter before the one before it, may find
  their letters mixed. Words typed as always never mix. Fugue avoids it, with a rule whose search has no limit here.
- `blinky.h` gets `blk_document_author_set`, `blk_author` and `BLK_COMMAND_OF_OTHERS`, under `BLK_UNSTABLE`. An app with
  a CRDT of its own can use them and leave the module out.
- An author is one for each document.
- How lines end when saving is not shared: it is of each file.
- The number of a person is used for one session of one program and never again. If two programs had the same one, two
  letters would have the same name.

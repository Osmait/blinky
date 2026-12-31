# Editing together

Several people in one document at the same time. It is a module, `together`, a library of its own, `blinky_together`,
with its header `include/blinky_together.h`. ADR 0018 says why it is a structure that joins by itself, with the numbers.

It never reads or writes by itself: bytes in, bytes out. The app has the network. Any one that takes bytes from one
person to the others is good, and it may delay them, repeat them or change their order. Nobody has to put them in order,
so a server only has to pass them on, and two computers alone need none.

| Part | What it does |
| --- | --- |
| `runs.c` | The letters that were ever written, in the order of the text, also the ones that somebody deleted |
| `letters.c` | What each edit does to the runs, for the edits of this person and for the ones of others |
| `people.c` | Who wrote, and how much of each one is here |
| `cursors.c` | The cursors of the ones that are there now |
| `saved.c` | How the text is saved: how its lines end, and its byte order mark |
| `edits.c` | The list of all that was done, to give it to who does not have it |
| `wire.c` | Numbers and texts in the bytes of a message, and the check of all of its form |
| `inbox.c` | The messages that wait: for a turn, or for others that come before them |
| `step.c` | Takes the messages in their turn, and stops when the work of the step ends |
| `join.c` | Puts what another person did in the runs |
| `show.c` | Writes in the document what is not there yet |
| `own.c`, `turn.c` | Takes what this person does, and undoes it: the three functions of the door |
| `send.c` | Writes messages |
| `module.c` | Creates it, makes it larger and destroys it |

## How it joins

- **A number for each letter.** It is the number of who wrote it and a count of all that this person did. It never
  changes, so an edit says "after this letter" and "these letters", and not a place that others move.
- **Where a letter goes.** After the letter that it was written after. If several people wrote there, by a *key*: one
  more than the keys of the letter before it and of the one after it when it was written. The larger one goes first, and
  then the larger person. A key is always larger than the one of the letter before, so everybody finds the same order,
  whatever came first. It is RGA.
- **A new text goes after what the same person took out in its place**, in the same change or before it, and not only after
  the letter that is seen before it. If not, what others write behind the new text would go between both, and undo would give
  back the old one after it. Only the 16 hidden runs before the next letter that is seen are looked at. Who gets it needs to
  know nothing of this: the edit says after which letter it goes, as always, and that one may be hidden.
- **A letter that is deleted stays**, hidden, with a count of who hides it. Somebody may be writing after it, or may
  take the deletion back. It is seen when nobody hides it.
- **Undo is one more edit**: "what I did from here to here is off", or on again. So it never deletes what others wrote
  inside, and a letter that two people deleted comes back only when both undo it.
- **A run** is some letters in a row of one person, with numbers and keys in a row. A word that is typed is one run, and
  so is a file when it is opened.

## Memory

One owner: the module. All of it comes once, when it is created. `blk_together_reserve` asks for a larger block, copies
everything and gives the old one back: nothing has a pointer inside, only numbers.

| Part | Bytes | Usual limit | In all |
| --- | --- | --- | --- |
| A run (`runs_max`) | 64 | 65,536 | 4 MiB |
| An edit in the list (`edits_max`) | 32 | 65,536 | 2 MiB |
| Letters that were deleted, once each (`kept_bytes_max`) | 1 | 1 MiB | 1 MiB |
| Messages that wait (`inbox_bytes_max`, `messages_max`) | 1, and 24 each | 1 MiB, 1,024 | 1 MiB |
| Letters on their way to the document, and its edits (`writes_max`) | 1, and 40 each | 256 KiB, 16,384 | 0.9 MiB |
| Who ever wrote (`people_max`) | 32 | 256 | 8 KiB |
| Who is there now (`present_max`), with 64 selections | 1.1 KiB | 32 | 36 KiB |

A run is in two balanced trees (AVL), by the text and by its number, with links of 4 bytes. What is seen is only in the
document: it is read there when somebody needs it.

A session of one person who types and deletes takes some 18 bytes for each key. Two people in different places do not
make more runs than each one alone.

## What happens at each limit

Nothing is ever lost in silence. What does not fit is refused, whole, before anything changes, and `blk_together_info`
says which limit it was. `blk_together_reserve` makes room, and everything goes on.

| What ends | What happens |
| --- | --- |
| Runs, edits or letters kept, with an edit of this person | The command is refused with `BLK_LIMIT_REACHED`, as when the document is full. The text does not change |
| The same, with undo | The same. All of the step is there, or nothing |
| A command that writes more than the room that is left for letters kept | It is refused too, as its undo has to fit |
| Undo, while what others did is not in the document yet | `BLK_LIMIT_REACHED`, and `full` says the document: first a step |
| The same, with what another person did | It waits in its message. `blk_together_step` answers `BLK_LIMIT_REACHED`, and goes on after a reserve |
| The document | The same. What joined already waits to be written, and the app reserves in the document. If only a snapshot holds the memory it is `BLK_SNAPSHOT_HOLDS_MEMORY`, with the same `full` and `missing_bytes` |
| The room for messages | `blk_together_receive` refuses the message. The app gives it again later, or asks for what is missing |
| Messages that wait for one that never comes | They hold their room. `blk_together_forget_waiting` drops them, and the app asks for what is missing |
| People who ever wrote | Their messages wait, as with the runs |
| People who are there now | Their cursors are refused. Their edits are not |
| A person who did 4,294,967,295 things | Their commands are refused. The app opens the state again with another number |

The list of edits and the hidden letters only grow, because somebody who is away may still need them. To start again,
one person makes a new session from the text once all have the same.

## Messages

All of them start with a version, a kind, and the number of the session, so a message of another document is refused. The
version is the one that first had that kind. So a new kind breaks nothing: an older copy refuses that message alone, with
`BLK_UNSUPPORTED`, and a session in a file opens as before.
Numbers take from 1 to 5 bytes, by their size.

| Kind | What it has |
| --- | --- |
| Edits | The people that it names. Then the edits, each one with who did it and its count: write, delete, undo or redo. The letters that they name say what is needed before |
| Seen | How much of each person is here. Who gets it answers with the edits that are missing |
| Cursors | Who, a count that goes up, a name, and the selections, as letters and not as places. Each end is the number of who wrote its letter in the list of people, and the count of the letter. The start of the text is 0, alone |

| How it is saved | Since version 2. For the end of the lines, and then for the byte order mark: who changed it last, a count and the value, 0 or 1. Or 0 alone, if nobody did |

How the text is saved is of who changed it last. A change has one more than the count that its person knew. The larger count
stays, and of two equal ones the larger person, as with the keys of the letters, so everybody ends with the same. A session
whose lines end with `\n` and that has no mark never says it, and its messages are the ones of version 1. What each one has
seen does not have it, as an older copy would refuse that message, so `blk_together_missing` always writes it, some 40 bytes
at most, and who has it already answers `BLK_NOTHING_TO_DO`. A document says nothing when its lines change: the module
compares it with what it knew, before it sends, joins or steps. The change of another person is a command of others in the
document, without a step of undo.

The first end of a selection is before its letter, and its number has the people of the list added to it. The other end and
a cursor are after theirs. A copy from before this was so refuses a message with a selection that has letters, and one here
takes all of the old ones. The edits, and so a session in a file, are the same as before.

- **Repeated**: what is here already is passed over. **Early**: it waits in the inbox.
- **The list of edits has what an edit speaks of before it**, also the letters that its key had seen. A text goes on in an
  older entry only if its key is the next one, which says that it had seen nothing new there.
- **A state is the same as all the edits**, from the first one. Opening it, joining and coming back after hours are one
  thing.
- A long text goes in several messages, cut between letters. Each one can come alone.

## What comes from others is not trusted

- All the form of a message is checked before it is kept: sizes, UTF-8, no `\r`, kinds, nothing after its end.
- An edit about letters that are not here is early. One that is wrong, as a cut inside of a letter, drops its message,
  and the step says so with the `tag` that the app gave to it.
- Who did nothing that makes sense takes no place among the people, and a text that is refused cuts no run.
- **Time has a limit too.** `blk_together_step` does so much work and no more, 100 pieces if nobody says another number.
  An edit is two, and a long text one more for each 4 KiB. A deletion of 10 bytes may hide a million
  runs, so it can stop in the middle of one: a deletion is as many small ones as letters, and what is done of it is a
  part of it.
- No walk depends on what a message says but through the trees, whose depth has a limit. There is no recursion.
- A key may not be larger than all that was written. If not, one message with the largest key would leave no place after
  a letter.
- **What it does not do**: say who a message is from. A person who is let in may delete all the text, or use the number
  of another one. Who may write is for the app and its server. If somebody uses the number of this person, `BLK_INVALID`
  says it.

## The door in the core

Undo of the core is a list of places and texts. Another person moves all of those places, and may write inside of them.
To pass one edit of another over 65,536 steps takes 0.12 ms, and each one may cut a step in two. So the document has a
small door, for whoever joins edits, this module or another one:

| | |
| --- | --- |
| `blk_document_author_set` | Somebody keeps the edits of this person: a struct with three functions |
| `fits` | Before a command. It may refuse it |
| `change` | Before each change of the text, while the old one can be read. It answers a count of all that this person did |
| `undo` | Undo or redo of what goes from one count to another |
| `BLK_COMMAND_OF_OTHERS` | A command that is not of this person: undo does not know it, and what can be done again stays |
| The same without edits | Others did something that changes nothing here, as deleting what this person deleted too. The text and its number stay, and undo gives back no number of before |

The document still decides what a step is, as it did: `BLK_COMMAND_CONTINUES`, its tag, how many steps are kept,
`can_undo`. Its list has only two numbers for each step, so the editor, Vim and the app undo as always, and with the
same groups.

- The text that this person deletes is not kept in the document, but in the module.
- What was there to undo before the author came is forgotten.
- An edit of others does not end the word that this person is typing: the editor asks the document whether all that
  changed was of others.
- What others write at an end of a selection is not selected, and a cursor stays before it. So two words that are typed at
  once in one place are both whole, and no key deletes what somebody else wrote after the text was selected. What the app
  writes in the same document is of this person, and moves the selections as in Monaco (`anchors.md`).
- A number of the text, `content`, never comes back once something of others joined, also if nothing of it is seen here.
  If two people delete one line and one undoes it, the line stays out, so the text is not the one of before.
- So no number says whether a step was undone. Who has to know it, as an open snippet or a proposal whose other edits come
  late, keeps a `bk_step`: the first count of its record, which undo and redo leave as it is. `bk_document_is_taken_back` looks
  for it in halves, as the counts go up along the records.
- And no number says that a text is back. A command that was refused in the middle, as a proposal with no room after its other
  edits, or a replacement of all, takes back what it did, and the text may have another number then. It is the same text, as
  nobody wrote meanwhile, and who took it back says so to the editor: `bk_editor_group_undone` puts the selections of then,
  which undo alone would not.
- After an edit of others, the selections that undo would give back are of another text. The cursor goes to what
  changed.

| Without an author | |
| --- | --- |
| Memory of a document | 72 bytes more, with what is left to align them |
| A command | One `if` for the command and one for each change |

## Goals

Measured on the Ryzen 5 5600X with gcc and `RelWithDebInfo`, three times each one. The worst of the three is here.

| Measure | Goal | Now |
| --- | --- | --- |
| A key, with it on, over the one without it, in 1 MiB with 100,000 edits before | ≤ 1 µs more at p50, ≤ 5 µs more at p99 | 0.5 µs more, 1 µs more |
| Joining 10,000 edits of another person, with 10,000 of mine that they do not have | ≤ 50 ms in all | 33 ms |
| One step, with the usual work | ≤ 500 µs | p50 231 µs, p99 455 µs, the slowest one 504 µs |
| Memory for each key of a session that types and deletes | ≤ 32 bytes | 18 bytes |
| A message with one letter | ≤ 48 bytes | 37 bytes |
| Section 10 of `PLAN.md` with it off | The same | The same: 0.33 % more instructions, some 74 for each command |

Without a goal, and slower than a key: an edit in a place at random is 2.4 µs more than without the module (3.3 µs at
p50), undoing one is 3.2 µs more (3.9 µs), and a key of another person takes 2.5 µs, from its message to the document.

## How it is tested

- **The model** (`tests/together/letters_model.c`) has one letter in each place of an array, and sorts them by the rule
  above, going over all of them each time. It has no runs, no trees and no messages.
- **The network** (`tests/together/network.c`) has several copies, and a queue for each two of them that delays,
  repeats, loses and changes the order. After each step, each copy has the text that the model gives for what that copy
  has seen. At the end, all of them are equal, and so is somebody new who gets the session from any of them. In half of the
  sessions people write mostly at the end of the text, or go on with their own word, and see what the others wrote before:
  only there is a key as large as all that was written. `together_network_fuzz` does the same with what libFuzzer says.
- **Anything as a message**: `together_message_fuzz`, with bytes at random and with good messages that are changed a
  little.
- **The editors** (`tests/together/editors.c`): two people with an editor each edit, undo and get what the other one did,
  at any moment. A number of the text is always of the same text, both end equal, and so does somebody who comes at the
  end. In others, one selects and another one writes: what is selected are the letters of before that are still there. In
  others (`steps.c`), one writes snippets and accepts proposals, and undoes them: a snippet is open only while its text is
  there, and the late edits of a proposal go in only while the proposal is. In a third of those the other person writes at the
  cursor or among the letters before it, before the answer, before a letter and before accepting, also the ends of pairs or the
  same letter again, and all of it is there after a proposal is accepted. Some proposals are longer than the text may be, and
  some replacements of all stop in the middle, also after a change of the other person that is not seen here: the text, the
  cursors and the list are as before. `together_editors_fuzz` does the same with what libFuzzer says.
- **The same undo**: two editors get the same commands, one with the module and one without. Text, cursors, `can_undo`
  and every step of undo are equal.
- **Small limits**: the same sessions with room for almost nothing, that reserves when it is asked to.
- **Nothing lost, and nobody asks**: some sessions of the network repeat, delay and change the order, but lose nothing. In
  them nobody asks for what is missing, so an edit that the module forgets is seen.
- **Vim** types, repeats and undoes in a document where others write, and takes out nothing that others wrote at its cursor.
- **A larger version**: the tests run over a library whose structs have one field more, as the ones of the other modules.

# Suggestions

Phase 5b. Text that a source suggests, painted inside of the text before it is accepted: `inlineSuggest` of Monaco. The app
asks its sources, and paints. The core says which one is seen, which letters are painted and where, and what is written.

| Part | What it does | In Monaco |
| --- | --- | --- |
| Ghost text (`ghost_text.c`) | The letters that are not there yet, and their places | `computeGhostText.ts` |
| List (`suggestions.c`) | The suggestions follow each edit. Which ones agree with what is typed, and which one is seen | `inlineSuggestionItem.ts`, `inlineCompletionIsVisible.ts`, `InlineCompletionsState` |
| Accepting (`suggestion_accept.c`) | All of it, a word or a line, with every cursor | `inlineCompletionsModel.ts` |
| Behind a list (`suggestions.c`) | The suggestion that goes on from the proposal that is selected in a list | `_computeAugmentation` |
| Edits anywhere (`next_edit.c`, `edit_piece.c`) | An edit cut in the pieces that change, which follow what is typed. `next-edit.md` has how it is shown | `InlineEditItem`, `SingleUpdatedNextEdit` |
| Renames (`rename_guess.c`) | Whether an edit is another name for something | `renameSymbolProcessor.ts` |

## Memory

All of it comes once, with the list.

| Part | Bytes |
| --- | --- |
| The list | 52 for each suggestion, up to 8 more to find the one that writes the same, and the bytes of their texts |
| The comparison | 8 for each letter of 5,000 on each side, and 8 for each one of the square of the rounds (`smaller-edits.md`) |
| The parts that are painted | 16 for each one |
| The proposal of a list | The text that it may have, 16 KiB |
| An edit anywhere, in an object of its own | Two small documents for what goes out and what comes in, a comparison of both (`diff.md`), and for each piece 32 bytes, and 92 more to give it to the app and to accept it |
| The guess of a rename, with that object | 20 KB for the letters of 5,000 bytes on each side, twice, and their comparison |

**What does not fit.** A suggestion that has no room in the list is refused, and the app may give fewer. More than 5,000
letters on one side are not painted, as in Monaco. A comparison that needs more rounds, or a ghost text with more parts, is
not painted either.

## Two that write the same

Only the first one is in the list. What each one writes, without what the text has already at its ends, is found once, when
it comes, and the ones with the same hash of it are in one group. Nobody is compared with all the others. In one computer of
2026, three times each:

| Suggestions | Each one with all before it | With groups |
| --- | --- | --- |
| 64 that share the last 4,000 letters | 179, 179, 180 ms | 2.9, 2.6, 2.6 ms |
| 4,096 of five letters | 333, 324, 298 ms | 0.6, 0.6, 0.5 ms |

## How it follows the text

An edit moves what is after it. What is written at an end of a suggestion, or over it, is part of what it replaces, so a
suggestion agrees with the text while the person types it. It is seen while all of this is true:

- it starts at the line and column where it started when it came;
- the cursor is in the line where its first new letter is;
- what is before the cursor is the start of what it writes, and what is after it has its letters in the rest, in any case.

## An edit anywhere

It is made once from the comparison of what goes out with what comes in, with its changes as small as whole words. Each piece
keeps its text and how much of its start and of its end the text has already, so it is painted as a whole word and still
knows what is left of it. After each change of the document, a piece does one of these:

- letters that go in where it writes, and that are the next ones of it, are taken out of what is left;
- the same with letters that go out of what it takes out;
- a change before it moves it, and one after it does nothing;
- any other change that touches it drops all of the edit, and so do 20 commands without any part of it.

A piece with nothing left goes away. Accepting writes all of them in one command.

Two parts of the comparison that touch are one piece. In Monaco they are two, and doing one of them drops all of the edit.

### How long it takes

`blk_next_edit_set` compares both texts in one call, with 2^22 steps at most (`NEXT_EDIT_STEPS`). Each line of
`self.total_1 += item.price;` becomes `this.sum[1] = this.sum[1] + price_of(item);`. An optimized build in a Mac of
2026, the middle one of three times. The last two columns are the same with the 2^24 steps that there were before:

| Lines | Bytes | Time | Answer | With 2^24 | Answer |
| --- | --- | --- | --- | --- | --- |
| 20 | 651 to 982 | 3.6 ms | 40 pieces | 3.5 ms | 40 pieces |
| 50 | 1,641 to 2,482 | 22 ms | 100 pieces | 22 ms | 100 pieces |
| 100 | 3,292 to 4,984 | 21 ms | 1 piece | 46 ms | 201 pieces |
| 200 | 6,692 to 10,184 | 21 ms | 1 piece | 86 ms | It does not fit |
| 1,200 | 40,893 to 62,586 | 20 ms | 1 piece | 83 ms | It does not fit |

Who types waits for it, and nobody reads 200 pieces, so a large edit is one piece that comes sooner.

## What is not as in Monaco

- **The one that the person chose stays.** With the second one of three on the screen, Monaco goes back to the first one
  after the next key, because it knows them by what is left to write. Here each one has the number that the app gave it.
- Places are compared in whole letters. Monaco may cut an emoji in two when two of them share their first half.

The delay, the time that they wait before they are seen, asking again and the suggestions of another file are of the app.

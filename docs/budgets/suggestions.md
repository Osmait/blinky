# Suggestions

Phase 5b. Text that a source suggests, painted inside of the text before it is accepted: `inlineSuggest` of Monaco. The app
asks its sources, and paints. The core says which one is seen, which letters are painted and where, and what is written.

| Part | What it does | In Monaco |
| --- | --- | --- |
| Ghost text (`ghost_text.c`) | The letters that are not there yet, and their places | `computeGhostText.ts` |
| List (`suggestions.c`) | The suggestions follow each edit. Which ones agree with what is typed, and which one is seen | `inlineSuggestionItem.ts`, `inlineCompletionIsVisible.ts`, `InlineCompletionsState` |
| Accepting (`suggestion_accept.c`) | All of it, a word or a line, with every cursor | `inlineCompletionsModel.ts` |

## Memory

All of it comes once, with the list.

| Part | Bytes |
| --- | --- |
| The list | 40 for each suggestion, and the bytes of their texts |
| The comparison | 8 for each letter of 5,000 on each side, and 8 for each one of the square of the rounds (`smaller-edits.md`) |
| The parts that are painted | 16 for each one |

**What does not fit.** A suggestion that has no room in the list is refused, and the app may give fewer. More than 5,000
letters on one side are not painted, as in Monaco. A comparison that needs more rounds, or a ghost text with more parts, is
not painted either.

## How it follows the text

An edit moves what is after it. What is written at an end of a suggestion, or over it, is part of what it replaces, so a
suggestion agrees with the text while the person types it. It is seen while all of this is true:

- it starts at the line and column where it started when it came;
- the cursor is in the line where its first new letter is;
- what is before the cursor is the start of what it writes, and what is after it has its letters in the rest, in any case.

## What is not as in Monaco

- **The one that the person chose stays.** With the second one of three on the screen, Monaco goes back to the first one
  after the next key, because it knows them by what is left to write. Here each one has the number that the app gave it.
- Places are compared in whole letters. Monaco may cut an emoji in two when two of them share their first half.

The delay, the time that they wait before they are seen, asking again and the suggestions of another file are of the app.

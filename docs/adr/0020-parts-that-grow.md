# 0020: The parts of a document grow when it does

- Status: proposed on December 25, 2026. The owner asked for it, and has not looked at how it is done
- Plan: D15, and `docs/api-1.0.md`

## Context

`blk_document_reserve` gave more room to the text and not to its colours, its brackets and its indentation. The lines
after the old room had no colours, and `blk_document_colours_run` said that all was done. An app had to destroy the
three and the folds, make them again, keep what was folded, and colour the whole text again. Three of the four apps did
it, each in its own way.

In Monaco there is no limit: `TokenizationStateStore` and the lists of tokens are arrays of JavaScript, that grow with
each edit. Here nothing is allocated in the middle of a key.

## Decision

- **They grow in `blk_document_reserve`, and only there.** It is the only call that already asks for memory after an
  object is made, so no other one gets slower or may fail in a new way.
- **All of them or none.** Everybody asks for its memory first, and only then somebody changes. If the allocator gives
  nothing to the last one, the document has no more room either, and the app gets `BLK_OUT_OF_MEMORY`. The other way, a
  document that grew with colours that did not, is the silence that this takes away.
- **One new block for each part, and what is used is copied.** The arrays stay in one piece, so nothing that reads them
  changes.
- **The list of who grows is in the text layer**, as the one of who follows the changes. A layer below does not know the
  ones above, and `src/text` only calls two functions.
- **A limit that the app gave grows too.** It is the one to start with. An app that gives `lines_max` does it for the
  lines that it counted in the file, and after reserving it needs more of them.

## What was not chosen

- **Tables of pieces, that never move**, as the ones of the text. Each state of a line and each node of a bracket would
  be read through one more pointer, also for who never reserves. The text does it because snapshots read it from other
  threads, and nobody reads these from another one.
- **Two blocks for each object from its start**, to give the first room back. It changes what the header promises, that
  creating allocates once, to save memory that is only lost by who reserves.
- **A new function to grow each part.** The app would have to know the list, as now, and forget one of them.
- **Growing by itself when it is full.** Then a key would wait for an allocator.
- **The `followers` of a document.** They are 32 at most, and the colours are not one of them.

## Consequences

- An app does nothing after reserving. What was folded stays so, and no line is coloured again.
- `blk_document_reserve` takes longer in a large text, because it copies the three parts. It is still far less than
  making them again. `docs/budgets/helpers.md` has the goal.
- The first room of a part that grew stays reserved until the part is destroyed.
- `is_full` has a way out in the three of them. The indentation could not say it, so there is a
  `blk_document_indents_info_get`.

## The other seven

They are additions without a structure of their own, and `docs/budgets/helpers.md` says what each one does. Two choices
of them stay in the API:

- **`blk_editor_command_next` is a function without a callback and without an object.** With callbacks for widths,
  colours and room, an app in another language would need functions of C, and the web cannot wait inside of one. It
  answers what to do, and the loop stays in the app, which knows how long a key may wait.
- **`blk_editor_answer` grows, and its `reserved` is not used.** An app that is newer than the library has to hear
  `BLK_UNSUPPORTED`, and with the same size it would read a zero that nobody wrote.

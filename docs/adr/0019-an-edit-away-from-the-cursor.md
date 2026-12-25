# 0019: An edit away from the cursor is a list of boxes

- Status: accepted on December 25, 2026
- Plan: phase 5b, and the row of `docs/FUTURE.md` about the AI suggestions of Monaco

## Context

Monaco shows an edit that is not at the cursor in nine ways. Each one is a widget that measures the page and paints itself.
The core has no widgets, no clock and nobody to call. It knows what a widget asks for: the rows, the folds, the widths of the
letters and the colours of the language. An app that had to put that together would write some 4,000 lines again.

## Decision

- **One question for each frame, and boxes as the answer.** `blk_next_edit_show` says which way is right and gives boxes with
  a kind, in pixels, and the letters that go inside. The rules are the ones of Monaco, with the same numbers.
- **The core paints nothing in the view.** When rows have to move, the answer says how much room it needs. The app adds the
  zone or the hint, because it also has to take them out, and it may prefer not to move anything.
- **One function says what Tab does.** `blk_next_edit_key` answers nothing, go there or accept. The app asks when the key is
  pressed, so what was on the screen a moment before does not matter.
- **What happened waits in a list.** Each edit ends once: accepted, rejected or ignored. The app takes the ends one by one
  with `blk_next_edit_end_get` when it wants. Nobody is called.
- **It is an option of the object.** Without `boxes_max` there is no memory for it, and no other object knows that it exists.
- **The colours start from the state of the line.** The new lines are coloured as if they were already in the text, with the
  lexer of the document. That gives the same as Monaco and needs no second document.

## What was not chosen

- **Decorations, hints and zones made by the core.** It is less work for the app, but an edit that is only looked at would
  change the view: the rows move, their stamps change, and going back is one more thing that may fail for lack of room.
- **A function for each way.** The app would choose the way, and the choice is the difficult part.
- **A second document and a second view for the new lines.** Monaco does it. It costs two objects and their memory for some
  lines that nobody edits.
- **A call for each event.** Nothing in this API calls the app, and an event in the middle of a command could come back in.

## Consequences

- `blk_next_edit_set` still works as before. `blk_next_edit_offer` is the same with what a source may say of its edit.
- The options of `blk_next_edit` get two fields at the end. With zeros in them everything is as it was.
- In a view that orders its rows from right to left there are three more kinds of box, and a line from there is a mirror.
  Another view never answers them. A field for the direction would change the size of a box, which apps read in a list.
- An app paints rectangles and letters, and chooses the colours. It has to add the room for new lines by itself.
- Another way of showing an edit is another number of the way, and an app has to treat one that it does not know as *mark*.

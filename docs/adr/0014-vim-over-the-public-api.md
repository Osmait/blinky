# 0014: Vim edits the document, and waits in a list of keys

- Status: proposed on December 24, 2026. The owner has not looked at it yet
- Plan: D6, D15, D21, phase 7, G7.1

## Context

The module `vim` has to give the same result as Neovim in 22,376 recorded cases (G7.1). It is a library apart that only
has the public header of Blinky. The engine that it ports, of libeditor, allocates as it goes, and calls itself for
macros, mappings, `:normal` and `:g`. Here nothing is allocated after an object is made, and nothing calls itself.

## Decision

- **It edits the document, and not the editor.** The commands of the editor are the ones of Monaco: they close brackets,
  indent, and move many cursors. Those of Vim are not made of them. So the module writes with `blk_document_edit`, with a
  tag from `BLK_VIM_TAG_FIRST` on, and the editor gets only the selection, when each call ends. A command of Vim is one
  step of undo: its other edits have `BLK_COMMAND_CONTINUES`. The tag says where the cursor was before the step.
- **One list of keys, and frames.** What a mapping, a macro, `.` or `:normal` types goes before the keys that wait. `:g` and
  `:normal` push a frame, of 32 at most, that says how many keys waited below it. One loop takes the keys. Vim calls its
  main loop again inside of itself, and here the depth is a number with a limit.
- **There is one room for a command.** Lines, edits and the texts of a command are in a block that is empty again before the
  next key. What does not fit sets a flag, and the only function that writes to the document does nothing while it is set.
  So no command has to look for a lack of memory in the middle.
- **A document without room is a request that waits.** The module asks before the first edit of a key. If it does not fit,
  the key is not done, and the same one is done again after the app reserves. The other way was that the app gives the key
  again, but it does not know the keys of a macro, of `.` or of `:g`, which are the ones that need the room.
- **A pattern of Vim is translated.** Its four kinds of magic become the syntax of JavaScript, and `blk_pattern` runs it.
  What has no translation is refused with the error that Vim gives to a wrong pattern.
- **The screen is the one of the view.** How many rows a line has is asked to `blk_view`, and not counted again, so a fold,
  a zone or a line that is cut at a word are right. To be as Vim to the letter, the app gives the view empty
  `break_before` and `break_after`: with the usual ones a line is cut between words, as Monaco does.

## Consequences

- The undo of Vim and the one of the editor are the same, and an app may mix both.
- The public API got `blk_pattern_*`, `blk_letter_columns`, `rows_seen`, `blk_document_edit_room`,
  `blk_document_undo_room` and `blk_document_undo_step`. Another module may use them.
- With several cursors in the editor, Vim takes the first one, and gives one back.
- An app has to answer `BLK_VIM_REQUEST_ROOM`, or nothing goes on until `blk_vim_escape`.
- `:g` inside of `:g` is refused, as Vim does, and so is a depth of more than 32.

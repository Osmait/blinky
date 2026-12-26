# Formatting

A server formats; the core says when to ask, about which range, and whether its answer is still good. `FormatOnType`,
`FormatOnPaste` and the command of Monaco. `src/features/formatting.h` does it.

## Memory

One object for each editor, reserved when it is made: one request, and 64 letters that ask after they are typed. Nothing
grows. The edits of the answer are the ones of the app, and go in as one group of undo.

## When an answer is dropped

- There is one request. A new one takes the place of the one before, and only the answer to the last one is used.
- After a letter, an edit up to the line of that letter drops it. One below does not, because most answers say nothing of
  it. The first place that changed below is kept, in 4 bytes, and an answer with an edit that reaches it is dropped whole:
  it would take out what was written since.
- After a paste or the command, any edit drops it, and so does moving the cursor.

## Time

Each key looks at 64 letters at most, and only if exactly one cursor wrote. An answer takes what its edits take.

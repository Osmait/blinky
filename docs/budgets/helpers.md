# The eight helpers

What the apps of `docs/api-1.0.md` wrote again and again, and what each one costs. Only the first one has memory of its
own. ADR 0020 says what was not chosen.

## Parts that grow with their document

`blk_document_reserve` gives room for more text. The colours, the brackets and the indentation of that document get room
for the lines that may come with it, in the same call. The folds need nothing: they read the indentation.

Who grows is in a list of the document (`src/text/growers.h`), as the text does not know what they are. Each one does
two things: `prepare`, which asks its allocator for a block and changes nothing, and `finish`, which goes to the new
block or gives it back.

| Step | What happens | If it fails |
| --- | --- | --- |
| 1 | Each part prepares | The ones that did give their block back |
| 2 | The document asks for its own block, as before | The same |
| 3 | Each part copies what it uses, and goes on in its new block | It cannot fail |

So it is all or nothing. A failure is the result of `blk_document_reserve`, and nothing is wrong in silence.

| What | Who owns it | How much | When it is given back |
| --- | --- | --- | --- |
| The first room | The object, in its only block | As before | With the object |
| The room after growing | The object, in one block of the allocator that made it | All of the new room: it does not add to the first one | When it grows again, or with the object |
| The list | The document has a pointer, and each object its place in it | 8 bytes, and less than 100 for each object | With the object |

The first room is not used after growing, and it is not given back, because the object is in the same block. It is half
a byte for each byte of the first text for colours, less than two for brackets and a quarter for indentation, and only
what was written of it is real memory.

### How much more room

| Part | Grows by | And at least |
| --- | --- | --- |
| Colours | One line for each 8 bytes reserved | The lines that the text has now, and that |
| Brackets | One for each 10 bytes | Twice what it had, if it was full |
| Indentation | One line for each 16 bytes | The lines that the text has now, and that |

It is the same with a limit of the app (`lines_max`, `brackets_max`): it is the one to start with. So `is_full` always
has a way out, which is `blk_document_reserve`. The indentation had no way to say that it is full, and gets
`blk_document_indents_info_get`.

### What stays the same

- What was known stays known: no line is coloured or read again. Only the lines that had no room are new.
- The version of the brackets and the one of the indentation do not change, as nothing that they said does. The `epoch`
  of the colours goes up, because a line that was plain is not any more, and a view has to paint it again.
- No other call allocates. A key never pays: the hot paths read the same pointers as before.

### Goals

| Measure | Goal |
| --- | --- |
| A frame, a key, and colouring, for who never reserves | The same as before, within the noise of the machine |
| An object | Less than 100 bytes more |
| Reserving in a text of 100 MiB with its three parts whole | Less than making them again and reading the text, by ten times or more |

With code of TypeScript, in the machine of the goals of `PLAN.md` and with other programs working:

| Text | Reserving, with the three parts whole | Making them again and reading the text |
| --- | --- | --- |
| 1 MiB | 0.4 to 0.7 ms | 125 ms |
| 10 MiB | 3.2 to 4.1 ms | 1.4 s |
| 100 MiB | 24 to 27 ms | 18 s |

### Checks

- The model: a document that had all the room from its start. After any mix of edits and reserves, the tokens of each
  line, the pairs of brackets, how each line starts and the folds are the same in both. A fuzzer runs the same model.
- An allocator that fails at the call number N, for each N: the result is an error, and everything goes on as before.
- 31 reserves in a row, and one more.

## The fold of a line, the version, the names and the settings

`blk_folds_at_line` is a binary search over what there is. An editor and its proposals keep the settings as they were
given, some 70 and 40 bytes more; a view did already, but for the text of its break letters, and a flag says that they
stay. The rest are flags that go back to what they were. `blk_..._settings_get` writes the settings that the object has,
in the form in which the app gave them.

The model of the fold of a line is a walk over all the folds.

## What a command says

`blk_editor_answer` grows by two numbers, 8 bytes at its end:

| Field | What it says |
| --- | --- |
| `is_edited` | The text is another one than before the call, also when the result is not BLK_OK, as after a part of a typed text |
| `limit_full` | BLK_FULL_...: which limit refused the command, and so which option has to be larger |

`is_edited` compares `content` of the document, which is what the apps did by hand. `limit_full` is written where the
limit is found, in the paths that refuse, so a command that is done pays nothing for it.

The model of `limit_full` is an app that makes the limit larger, only that one, and runs the command again: it is done,
or it is refused by another one.

## The command that goes next

`blk_editor_command_next` takes a command, its result and its answer. It changes the command to the one that goes next,
and says what the app does before it: nothing more, widths, colours or room. It has no state and calls nothing, so an
app decides how long a key waits for colours, and how much it reserves.

The model is an editor that has everything from the start: enough room, every colour and every width. The loop over a
poor one has to end with the same text and the same cursors. A fuzzer runs both, and counts the turns, which have a
limit.

## Edits of the app

`blk_editor_edit` runs edits of the app as one step of undo of the editor, as `executeEdits` of Monaco. Each cursor goes
with its text, and undo gives back the cursors that there were. Nobody saves where they were after the edits, so redo
leaves them where they are now, moved by the text. It uses what the formatter used already, so it has no memory of its
own. More edits than `edits_max` of the editor are refused, and nothing changes.

The model applies the edits to a plain text, from the last one to the first one, and moves each cursor by hand.

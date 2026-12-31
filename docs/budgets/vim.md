# Vim

Phase 7, the module `vim` (D21, D15). It is a library of its own, `blinky_vim`, with its header `include/blinky_vim.h`.
It is the only part of Blinky that receives keys. It is a port of the engine of libeditor, of the same owner, and it is
checked against 22,376 cases that Neovim 0.12.5 answered, and 0.13.0 for the 102 where undo goes to another place (G7.1).

It does nothing by itself and calls nobody: keys go in, the document and the selections of the editor change, and the app
reads the state and takes the events, one by one. What only the app can do, as the clipboard, a file or a fold, is a
request with a number, which the app answers.

## Who owns what

| Object | Who makes it | Holds |
| --- | --- | --- |
| Document, editor, view | The app | As always. The module changes the document with `blk_document_edit` |
| `blk_vim` | The app, one for all of its windows | Registers, mappings, options, histories, macros, the keys that wait, events, requests |
| A window | The app attaches it | The mode, the cursor, the command that is half written, the jumps, what an insert has done |
| A buffer | The first window of a document | The marks, the last visual area, the options of the buffer, the cursors of undo. It goes with its last window |

## Memory

All of it comes once, with `blk_vim_create` (D6). Windows and buffers are places of a table. The limits are of the app; the
usual ones are in parentheses.

| What | How much | What happens at the limit |
| --- | --- | --- |
| Room of one key | `work_bytes_max` (256 MiB) | The lines, the edits and the texts of one command. It is empty again after each key. A command that does not fit changes nothing, and the call answers `BLK_LIMIT_REACHED` |
| Registers | `text_bytes_max` (64 MiB), all together | The oldest of `"2` to `"9` go first. If that is not enough, the yank or the delete is refused, and the text stays |
| Keys that wait | `keys_max` (65,536) × 8 bytes | What mappings, macros, `:normal` and `.` still have to type. Of a macro with a count, one turn and a copy of its keys. A mapping that does not fit ends as one that calls itself: `E223` |
| Commands inside of others | 2 × 32 × 128 bytes | `:g`, `:normal`, a line with bars, a text that the app writes at once, and an insert with a count. One more is refused with `E192`. The second half is of the one that may have to start again |
| Mappings | `mappings_max` (512) × 24 bytes, and `mapping_keys_max` (16,384) × 4 | `:map` ends with an error |
| Histories | `history_bytes_max` (64 KiB) for each of two | The oldest lines go |
| What `.` repeats, the keys that made the area of Visual mode, and a macro that is recorded | 4 × `repeat_keys_max` (16,384) × 4 bytes | A change that is longer is done, and `.` repeats nothing after it. A macro ends there. Both ring. After an area with more keys, `.` takes one as large |
| Events | `events_max` (256) × 88 bytes, and `event_bytes_max` (64 KiB) for their texts, but the one of a clipboard, which is read from its register | The oldest that is not a request goes, and a new write of a clipboard takes the place of the one that waits. A request without room is refused with its command |
| Which window made a request | 64 × 8 bytes | The message of the answer to an older one shows nowhere |
| The state of a window | `windows_max` (16) × 3.5 KiB, and 12 KiB of the lines of `:`, its message and its question | `blk_vim_window_open` answers `BLK_LIMIT_REACHED` |
| Its jumps | 100 × 20 bytes, as in Vim | The oldest goes |
| The changes of a document, for `g;` | 100 × 20 bytes, as in Vim, of the ones of its buffer | The oldest goes, and each window stays at its own |
| The insert of a window | 5 × `insert_bytes_max` (64 KiB): what is typed, and what Replace took away | As what `.` repeats. CTRL-A, `".p` and whoever else asks for the last insert get nothing of a longer one, and a message. Never a part of it |
| A buffer | `windows_max` × 35 KiB | It has always one, for there is a place for each window |
| The name of its file | 1 KiB, of those | A longer one is refused with `BLK_LIMIT_REACHED`, and its marks go away with it |
| The marks `A` to `Z` of files without a window | 26 × 1,044 bytes, with the name of the file in each one | There is always a place, as there is one mark for each letter |
| Its undo cursors, with the second of each step | 1,024 × 16 bytes, of those | Undo that is older leaves the cursor in the first line that changed, and `:earlier 10s` stops before it |
| Its last line that changed, for `U` | 4,096 bytes, of those | `U` says that the line is too long, and does nothing |
| Its steps that only moved lines | 64 × 16 bytes, of those | Undo of one that is older leaves the marks where the lines were |
| Where its 52 marks of letters, and the area of `gv`, were on the other side of a step | 32 steps × 456 bytes, of those | Undo of a step that is older gives back no mark whose line had gone away. The others go with their lines |
| Rows of a block that is inserted | `block_rows_max` (1,000,000) × 4 bytes | The insert is refused |
| The pattern that runs | One `blk_pattern`, of the core | A pattern that does not fit in it is refused as one that is wrong |

With the usual limits it asks for 332 MiB, and most of it is the room of one key: a system that gives memory when it is
touched gives only what the longest command used. A module that did nothing yet uses 2.9 MB. **An app on a system that gives
all of it at once has to say its own limits.** They were 16 MiB, 4 MiB and 10,000 rows until December 24, 2026, and then 8 of
the 37 commands of `docs/benchmarks/neovim.md` were refused over 3 MB of text. Now none is. Over 12 MB only one of
the 20 that change all of the text was, `:%s/o/xy/g`, for its 1,200,000 edits were more than the steps of undo of the app.

In a document, a buffer takes one anchor for each mark that is set, up to 66, and one for each change, up to
100. A window takes one for the place before the last jump, another one for the place before that until the command that
jumped ends, and one for each jump, up to 102. With
a view it takes two more, at the cursor that it shows.

## How each part works

- **The room of one key.** A block that only grows, and is empty again before the next key. Who writes past its end sets
  `is_full` and writes nothing. Nobody has to look at each piece, because there is one door to the document,
  `edits.c`, and it is closed while `is_full`. So a command that does not fit changes nothing.
  An editor that is read-only closes it in the same way: `bk_vim_room_may_write` is the only question, and the unit ends as one
  that failed, with E21. Where Vim writes without that door, in a snippet or with an undo, and where an insert starts, the same
  question is asked.
- **Lines.** Most keys need only what is around the cursor. `near.c` reads a line by pieces of 256 bytes, which are in the
  variable of who asks and cost no room: what it does takes as long as the letters that it goes over, and not as the line. The
  columns before a place are counted over the pieces of the document as they are, 16 letters of ASCII at once.
- **The next line.** A buffer remembers the last line that was looked for, with the piece of the document where it is, 48
  bytes in all. The line after it ends at the next line break of that piece, and the one before starts at the last one, so
  what goes line by line does not search in the tree.
- **Whole lines.** `bk_vim_line` is for who needs all the letters together: brackets, quotes, numbers, comments and blocks.
  `blk_text_chunk` gives a line without copying it if it is in one piece. If not, it is copied to the room of the key, once
  for each version of the document: the room knows its last 8 copies, 40 bytes each, and forgets the ones over the place that
  somebody gives back. A line is valid until the next edit.
- **Rows of the screen.** The number of a row is a guess while the lines before it are not measured, and to look at a line
  measures it. So no number is kept: a key goes from line to line and counts the rows of each one, which are right. Over 1,024
  rows it is cheaper to measure all of the text with `blk_view_step` and to jump: 100,000 lines take 23 ms once.
- **A line that does not fit.** It is a refusal of the command and never an assertion. `bk_vim_line` gives a text without
  letters that has `is_cut`, `is_full` closes the door to the document, and who gets it leaves at once. The cursor goes back to
  where it was before the unit, and the keys after it work: moving, typing, undo and all that `near.c` serves need no
  room for the line.
- **A command is one step of undo.** The first edit of a command opens a step, and each other one has
  `BLK_COMMAND_CONTINUES`. The tag of the step says which place of the ring of undo cursors has where the cursor was, so
  it is right also after another window or the app changed the text.
- **How far `:earlier 10s` goes.** `undo_far.c`. It walks over the tags of the steps with `blk_document_undo_step`, from the
  last one, and looks for the second of each one in the ring, until one is too far. Then it is one undo with a count, which
  waits and goes on as `9u`. A step costs the records that it has, so a walk is never more than the undo itself.
- **`gw` with a width.** `wrap.c`. It reads the lines once, word by word, and has an edit only between two words where something
  changes, so a text that is well has none. An edit takes the room of any other, and nothing is kept after the key. When the
  document asks the app for more room, the command is done again from its start, as any other.
- **What `U` puts back.** `last_line.c`. The only door to the document, in `edits.c`, copies the line before a command that
  changes one alone, if it is not the one that is kept already: 4 KiB at most, once for each line and not for each key. What
  opens a line or takes one away forgets it. A substitution says that its first line counts, and one of a `:g` its last one.
- **Where undo goes.** `undo.c`. A window keeps where the cursor was when a key started a command, 4 bytes that move with
  the text, and the first edit takes it as the place of its step: so `d3w`, `vjd`, `:%s` and a mapping go back to where they
  were typed. An undo always goes there. A redo does if a change of the step is in that line or beside it, and if not it
  goes to the first line that the step left. To know it, it reads the changes of the step once, 64 at a time.
- **So is all that one key did.** A mapping or a macro may be thousands of commands, and `u` takes them back together, as
  `u_sync` of Vim. When a change ends, its window keeps the version of the text. The next change goes on with the same step
  if the text still has that version. A key that a person types, an undo, and a cursor key in an insert forget it. With more changes than `undo_steps_max`, another step starts between two commands.
- **A mark goes away with its line.** `line_marks.c`. An anchor of the document never goes away, so who takes whole lines out
  says it before, and the edit forgets the marks of letters, `` `^ `` and `''` that are there. Each step keeps where the 26
  letters were before it, with the number of that text. Undo gives them back if the text is that one again and nobody set
  them since then, and keeps the ones of the other side for the redo. A letter that was set again goes with its line.
- **A mark keeps its column.** In Vim it is a line and a column, so what comes or goes before it in its line does not move it.
  Before an edit, the marks of the lines that it changes note their column, and after it they go back there: `edits.c`. A line
  that got shorter keeps how far after its end the column was. If the line is joined with the one before, the mark goes with
  its letter. An edit of the app moves all of them with the text.
- **`:g` with many lines.** `:g/x/d`, `:g/x/t.` and `:g/x/s` do up to 1,024 of their lines with one edit of the document, if
  what they do in a line does not depend on the lines before it: `bk_vim_ex_goes_at_once` says when. The rest goes line by
  line. A test compares both ways, and only who listens to the document can tell one from the other.
- **`.` over an area types its keys** (`area_keys.c`), as Neovim 0.13: after `viwd` it takes the word that is there. The keys of
  each command stay when it is done, and the ones of a command that failed go away. A line is kept as it was at the end, and an
  area that a `:` left, as `:normal! wv`, is of that line and not of the keys inside of it. What no key makes again, as an area
  of the mouse, of `gv` or of a page, leaves only its size, which is what `1v` has too. If one of the keys fails while `.` types
  them, the rest is dropped, and Visual mode ends. One inside of a `:normal` ends only that `:normal`.
- **No recursion.** Mappings, macros and `.` put their keys before the ones that wait. `:normal`, `:g` and a line with `|` push a frame, with
  how many keys waited below them; when only those are left, the frame goes on with its next line, or ends. A `.` after CTRL-O
  knows its own keys in the same way. What a person types while the app looks for something goes below all of them, and
  `typeahead.c` adds it to each of those numbers. The loop that takes keys is one, in `run.c`. It takes at most 1,000,000 for
  each one that a person types: then `E169`. An answer of the app, and the end of a wait, go on with the same count.
- **Another window.** All that waits is of one window, `keys_window`. When the app answers a command or an action with another one, it
  all goes there at once, `bk_vim_run_go`: the keys, the frames, which open their changes in the new window, and the CTRL-O of an
  insert. The one that was left ends what it had open, so its step of undo is closed. The lines of a `:g` are places of a text: with
  another text there are none left. A command that nobody defined waits only if something comes after it, so what a person types key
  by key waits for nothing.
- **A macro with a count.** `typeahead.c`. The keys of one turn wait, and below them a mark with how many turns are left and
  one copy of the keys, which gives the next turn. So `99999@a` takes as much as `2@a`, and when a command fails all of it
  goes away with the keys. A mapping that needs one key more than the turn has takes it from the next one. `@:` is the same.
- **A macro after CTRL-O.** In an insert, it puts one more key below its own, which nobody types. That one goes on with
  the insert, and a macro that fails takes it away with the rest.
- **A `:normal` after CTRL-O.** Its frame takes the CTRL-O with it, 16 bytes, and gives it back when it ends, also if it
  fails or if its keys did a CTRL-O of their own. Meanwhile none waits, so those keys go as in Normal mode. As in Vim, only
  whether the insert was at the end of its line, and which one, is the same for all of them.
- **A document without room.** `room.c`. A *unit* is one key, one step of a frame, or one text of the app. Before it starts,
  the state of its window and the frames are copied, 7.7 KiB, and the places of its jumps if
  it changes them, 0.4 KiB. Before its first edit, `blk_document_edit_room` says if the
  edit fits, with some more after it: a command that makes many says how many. If it does not, nothing has changed: the copy
  comes back, the key too, and `BLK_VIM_REQUEST_ROOM` waits. After the answer the unit starts again. So one way serves for an
  operator, `.`, a macro and `:g`, which wait in the middle, between two units. If the app has no more, the unit runs a last
  time: what is typed forgets the oldest undo, an undo forgets the redo, and the others are refused. After the first edit of
  a unit there is no way back, so the ones after it forget the oldest undo if they have to.
- **What more room does not help.** More edits than `undo_steps_max` of the document, and a command that does not fit in the
  room of one key or in `edits_max`, are refused at once, with another message and `missing_bytes` at zero. A step of many
  units, as the one of `:g`, stops when its next edit would take away its own start: undo still gives all of the text back.
  Only who types goes on, and then the start of that insert cannot be undone.
- **The changes of others.** Before each key, a window compares the version of the document with the one that it saw. The
  cursor, the marks and the places of an insert are moved with the list of changes, or with anchors.
- **Who moved the cursor.** The document only knows its last change, so a window with a view has an anchor on each side of the
  cursor that it shows. If the one of the editor is between them, only edits moved it, and `blk_vim_window_follow` leaves the
  screen where it is. Without room for both anchors, the screen goes to the cursor after any edit, as after a key.
- **A click.** `blk_vim_window_follow` changes no text for it, as the app may still have places of the text of before. The
  indentation that nobody typed after, in the line that the click left, goes away with the next key, before what the key
  does, and in the step of undo that wrote it. If the text changed meanwhile, or the mouse selects an area, it stays.
- **Patterns.** `patterns.c` translates the magic of Vim to JavaScript, and `blk_pattern` of the core runs it. There is no
  other engine of patterns (ADR 0012). `\<` and `\>` ask `letters.c` what each letter is, as `w` does, and are 6 bytes of
  pattern each. With the letters of every script written in the pattern they were 20 KiB, and the fourth one did not fit.
- **What `:s` writes, while it looks.** It finds all its matches first, and writes them at once: all or none. Vim writes each
  line before it looks at the next one, so its pattern sees a line that was joined, and the line above as it is by then.
  `behind.c` has that text without writing it: 2 KiB of the room of the key with the last letters, made of the edits that
  wait, and `blk_pattern_find_after` looks in it and then in the document. Only a pattern that may take the end of a line and has
  `^`, `\<`, `\>` or a look behind needs it. It costs the same for each match, whatever is before, and a look behind makes it look
  twice from a line that changes: once in what is left of it, and once from the next line.

- **The object of a tag.** `it` and `at` read from 128 bytes before the cursor, by the pieces of the document, up to the pair
  that they look for. The tags that are open at the cursor say which one it is. If one from before may change the answer, they
  start again from 32 times further back, and the last time from the start of the text, so the answer is always the one of
  all the text. A tag with a `<` in the value of an attribute has 1 KiB at most, so what is read before those 128 bytes to
  know that none of them is inside of a value is 1 KiB too. The room of the key has 12 bytes for each tag that is open at
  once, in a list that starts with 3 KiB and doubles. A page of 20 MB with 900,000 `<br>` before the cursor, all inside of the
  pair, takes 12 MiB, and one where each tag closes takes 3 KiB. In 20,000 lines of `<p>1<br>t</p>`, `:g/^/norm dit` takes
  0.5 s. It took more than 40 s when each key read from the start.
- **What is folded.** The module does not know the folds: it asks the view which lines have no row, for `blk_folds` and for
  `blk_view_lines_hide`. `folds.c` keeps nothing. It believes that lines are folded only if the view knows the row of both
  ends, because `dd` deletes them. A count goes from line to line: `30000j` in a view of 65,000 lines takes 68 to 125 ms,
  and it was nothing before. `1000j` takes 3 to 4. Without a view it is one sum.

## What each part uses of Blinky

| Part | Of the public API |
| --- | --- |
| `lines.c`, `near.c` | `blk_text_line`, `blk_text_chunk`, `blk_text_read`, `blk_text_place`, `blk_text_end`, `blk_letter_columns` (unstable, added for it) |
| `room.c` | `blk_document_edit_room`, `blk_document_undo_room` (unstable, added for it) |
| `edits.c` | `blk_document_edit`, `blk_document_undo_tag`, `blk_anchor_*` |
| `undo.c` | `blk_document_undo`, `blk_document_redo`, `blk_document_changes_from` |
| `undo_far.c` | `blk_document_undo_step` (unstable, added for it) |
| `follow.c` | `blk_document_changes`, `blk_editor_selections`, `blk_editor_select` |
| `folds.c` | `blk_view_box_get`, and what `screen_rows.c` has |
| `matches.c` | `blk_pattern_*` (unstable, added for it) |
| `screen_rows.c` | `blk_view_info_get` (its `rows_seen` was added for it), `blk_view_scroll_set`, `blk_view_step`, `blk_view_box_get`, `blk_view_hit_get` |

Of `src/base/`: letters, graphemes and their classes, case, sorting and the arena.

## The files

| Files | What |
| --- | --- |
| `module.c`, `calls.c`, `answers.c`, `events.c` | What the app calls, the memory, the events and the requests |
| `run.c`, `side.c`, `typeahead.c`, `mappings.c`, `pending.c`, `notation.c` | The loop that takes keys, and the command that is half written |
| `lines.c`, `near.c`, `letters.c`, `edits.c`, `room.c`, `scratch.c`, `kept.c`, `registers.c` | The text, the only door to change it, and the rooms |
| `walk.c`, `motions.c`, `targets*.c`, `jumps.c`, `changes.c`, `names.c`, `line_marks.c`, `far_marks.c`, `brackets.c`, `objects.c`, `object_*.c` | Where motions and text objects go |
| `normal.c`, `prefixed.c`, `operators.c`, `regions.c`, `blocks.c`, `shift.c`, `wrap.c`, `numbers.c`, `put.c`, `undo.c`, `undo_far.c`, `last_line.c`, `repeat.c`, `area_keys.c` | Normal mode |
| `insert*.c`, `visual.c`, `follow.c` | The other modes, and what the app changed by itself |
| `patterns*.c`, `matches.c`, `values.c`, `search*.c`, `seek.c`, `histories.c` | Search |
| `line.c`, `ex*.c`, `substitute.c`, `behind.c`, `global.c`, `sort.c`, `options*.c` | The command line |
| `screen.c`, `screen_rows.c`, `screen_scroll.c`, `folds.c` | The rows that are seen, and scrolling |
| `surround*.c`, `comments.c`, `extensions.c` | What plugins do in Vim |

## How it is checked

`tests/vim/corpus_replay.c` types the 22,376 cases of `parity/recorded/vim.tsv` and compares the text, the cursor, the
mode, the registers and the first line of the screen, and then the 572 of `parity/recorded/vim-codemirror.tsv`, and the
ones of `parity/recorded/vim-objects.tsv`, which are text objects, puts and borders of words in texts made by chance. A
case that differs on purpose is in `tests/known/vim.txt`, which has 8, or in `tests/known/vim_codemirror.txt`, and its
reason in `docs/DIVERGENCES.md`.
`tests/vim/module_test.c` has what is not Vim: limits, requests, and what the app does. `tests/vim/vim_files_test.c` is an app with
several files, and compares with Neovim where the keys go after a command that shows another one.
`tests/vim/vim_keys_test.c` has keys of Vim that are not recorded, compared with Vim and Neovim by hand, and
`tests/vim/vim_screen_test.c` has the keys of rows where lines are not measured or are hidden.

`tests/vim/vim_room_test.c` types commands in a document with little room, whose app reserves when it is asked, and in one
that had the room from the start: the text, the cursor, the registers, the message and each step of undo are the same.
`vim_waiting_replay` types the 22,376 cases again with a build of the module where every command waits for room once, and the
cases of each night too. `vim_waiting_commands_test` and the others with that name are the tests of rows of `tests/vim/` with it.
`vim_waiting_random_test` types random keys in two documents, where only one of them waits, and all that they leave has to be the same.

`tests/vim/vim_random.c` types keys at random in two documents at once, one with little room and one with plenty, and the app
changes the text in between. After each key both are the same and the cursor is on a letter, and at the end undo gives the
first text again, and redo the last one. One case of each sixteen has 70 lines that take several rows of the screen, so
most of them are not measured. One of each 64 is of another kind: a line of 40 to 105 KB in one document, with the least
room of a key, so lines fit at times and at times not. No key ends the program, what is refused says so, and the cursor is
always on a letter. One of each 16 of the usual ones is also of another kind: the app gives its clipboard some keys later in
one of the documents, and at once in the other, and both have to be the same. `vim_random_test` has always the same keys, and
`vim_fuzz` looks for others. It starts from the sessions of `random_sessions`, which `vim_random_test` types too: keys that
make sense together, and what broke once.

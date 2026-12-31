# The API before 1.0

- Status: a proposal, written on December 24, 2026. The owner took 1, 3, 4 and 5 on December 25, 2026. The rest is not
  decided.
- What was read: the three headers of `include/`, the guide, and four apps: `examples/terminal.c`, `examples/window/`, `web/`
  and another editor, in Rust, that is not here.
- What says "proved" was seen with a small program, with ASan and without it. The rest comes from reading.

After 1.0 a struct only grows at its end and a number is never used again (`PLAN.md`, "Rules of the API"). So what matters now
is what cannot be changed then. What only adds can wait, and it is apart.

## What would hurt later

In order of how much. "Breaks" is for who uses it today. Small is some hours, medium is a day or two.

| # | Where | Today | Proposal | Breaks | Work |
| --- | --- | --- | --- | --- | --- |
| 1 | `blinky.h:597`, `1529`, `2468`: the options of an editor, a view and the proposals | `blk_editor_settings settings;` at the end | **Done**: `const blk_editor_settings *settings;` where NULL is the usual, and the same in the other two | The four apps, some lines each | Medium |
| 2 | `blinky_lsp.h:431`: `BLK_LSP_*` | `oracle/lsp.mjs` numbers the methods by their alphabetical order | **Done**: the numbers of today stay in `parity/lsp.json`, and a new method goes after the last one | Nobody | Small |
| 3 | `blinky.h:107` and the `_destroy` functions | `blk_document_destroy` was `BLK_OK` with an editor alive | **Done**: `BLK_BUSY` while an editor or anything else follows it. The others stop with a message, as `blk_editor_destroy` does with its view | Only an app that is wrong already | Medium |
| 4 | `blinky.h:43`, `56`: results | A struct, a command or a flag of a newer version was `BLK_INVALID`, the same as a wrong place | **Done**: `BLK_UNSUPPORTED` for the three, and for a value, a `reserved` or a grammar | Who compares with `BLK_INVALID` for that. No app does | Medium |
| 5 | `blinky.h:1384`: `blk_decoration` | `uint16_t paint; uint8_t flags; uint8_t lane;` | **Done**: `uint32_t paint; uint32_t flags; uint32_t lane;` | To build again | Small |
| 6 | `blinky.h:1296`: `blk_given_token` | `uint32_t start; uint32_t end;` | `uint64_t start; uint64_t end;` and a `reserved` after `value` | No app uses it | Small |
| 7 | `blinky.h:1881`, `3085`: `blk_row_piece`, `blk_echoes_options` | `given[BLK_GIVEN_LAYERS]` and `looks[BLK_ECHO_KINDS]` | `uint32_t given;`, the first one in a list of the frame, and `const blk_decoration *looks; uint32_t looks_count;` | No app uses them | Medium |
| 8 | `blinky.h:399`, `422`, `1322`, `1407`, `3561`: five `_create` | `blk_decorations_create(allocator, document, count_max, &made)` | `blk_decorations_create(const blk_decorations_options *, blk_decorations **)`, as all the others. The same for languages, lexer, given tokens and growing | The four apps, one call each | Medium |
| 9 | Structs that a call fills or reads alone, without `size`: `blk_fold`, `blk_bracket_pair`, `blk_completion_item`, `blk_heading`, `blk_scan_found`, `blk_actions_info`, `blk_problems_question`, `blk_lsp_answer` | `uint32_t start_line;` is the first field | `uint32_t size;` before it | Every app, one line for each use | Medium |
| 10 | `blinky.h:364`, `233`: `blk_match`, `blk_anchor` | The same fields as `blk_range` and `blk_mark`. One that was removed is `BLK_INVALID` as an anchor and `BLK_NOTHING_TO_DO` as a decoration | Only `blk_range` and `blk_mark`, moved to the stable part, and `BLK_NOTHING_TO_DO` for both | The guide. No app uses them | Small |
| 11 | `blinky.h:1970`, `2729`, and the lists of `blinky_lsp.h` | A list that does not fit is `BLK_OK` in `blk_view_letters`, and `BLK_LIMIT_REACHED` in `blk_lsp_*_get` | One rule: the first ones are written, `*count` is how many there are, and the result is `BLK_LIMIT_REACHED` | The window, which takes it as a mistake | Small |

Why each one matters:

1. **The options cannot get a field.** Proved: the settings end where the options end (byte 192 of 192, 232 of 232, 112 of
   112). ADR 0013 says it and gives two ways around, both worse than this one. An app also has to fill the inner `size`: without
   it, an editor with everything else right is `BLK_INVALID` (proved).
2. **A new method moved the others.** One called `textDocument/inlineEdit` would have changed the number of 51 of the 95.
3. **The wrong order is not seen.** Proved: after `BLK_OK`, the next call to that editor reads memory that was given back. In a
   build without ASan it ended with a signal 11. Colours that go before their editor do the same. Decorations, indentation
   and languages that go too early said nothing at all. `docs/guide/stable.md` says that such a program "stops where it is
   found", and that is only so for some, as an editor before its view.
4. **An app cannot know that the library is old.** Proved for a command and for a flag. `PLAN.md` asks for "not supported", and
   the comment of `BLK_UNSUPPORTED` already says "what a later version brings". It changes point 2 of ADR 0013.
5. **There is no bit left.** Proved: the eight of `flags` are used. The struct is inside of six others, so it cannot grow.
   It goes from 16 to 24 bytes for the app. What the core keeps does not have to.
6. **It is the only place of the whole text with 32 bits.** Files larger than memory would not fit in it.
7. **A third layer, or a fourth kind of echo, would move every field after it.**
8. **A loose parameter cannot be added.** Another function with another name could, so this one hurts less.
9. The same as 8: what is missing can go in a new function.
10. Two names make an app convert one into the other.
11. Proved: six letters in room for two are `BLK_OK` with `*count` 6. An app that forgets to look at it reads after its list.

Three small ones: a `blk_editor_command` of zeros is `BLK_DO_MOVE_TO`, and takes the cursor to the start (proved).
`word_separators` is not copied, and `break_before` is. `blk_lsp_pending` counts bytes with 32 bits, and `blk_lsp_read` with 64.

## A decision: what to promise

Of 340 functions, the four apps call 194, and eight more are only in the guide. **Nobody calls the other 138.** No app has said
yet whether their shape is good. The proposal is that 1.0 promises what three apps have used, and leaves the rest under
`BLK_UNSTABLE`:

| Stays under `BLK_UNSTABLE` | Functions | Apps |
| --- | --- | --- |
| Echoes, diff, suggestions, next edit, given tokens, headings, scan, symbols, labels of hints | 46 | None |
| tree-sitter | 19 | None |
| Arguments of a call, sticky lines, growing | 16 | The window |
| Problems, references, actions | 8 | The terminal or the window |
| Formatting, smaller edits | 11 | The window and the one in Rust |
| LSP | 46, and 14 of them nobody calls | The terminal and the window |

Since that count, the next edit has six functions more, 12 in all, and the window uses ten of them. It is one app, so they stay
under `BLK_UNSTABLE`.

## Ready as it is

Used by three apps or more, and nothing to change but what the table says:

- **Documents**: creating, edits, undo, saving, positions and snapshots. With 3.
- **Languages and the lexer.** With 8.
- **Editors**: commands, selections, settings, and the answer with `text_done`, `is_open` and `missing_bytes`. With 1 and 4.
- **Colours, brackets and indentation** of a document.
- **The view and its frame**: `blk_frame` has a `size`, so new lists can go beside the ones of today. With 1, 5 and 7.
- **Folds, find and decorations.** With 5, 8 and 9.
- **Proposals.** With 1 and 9.

Anchors and searching without a box are in the stable part, but only the guide and the tests use them. With 10.

## What can wait

It only adds, so it breaks nobody after 1.0. It is what the apps wrote again and again:

| What they repeat | Who | What would replace it |
| --- | --- | --- |
| The loop around `blk_editor_do`: what is left after `text_done`, `BLK_DO_SEQUENCE_CONTINUE`, room, colours and widths | The four, each in its own way | **Done.** `blk_editor_command_next` says it, from the command and its answer |
| Making colours, brackets, indentation and folds again after `blk_document_reserve` | Three. The one in Rust does not | **Done.** `blk_document_reserve` that lets them grow. Proved: without it, the lines after the old room have no colours, and `blk_document_colours_run` says that all is done |
| The fold that starts in a line | The four. The web and the window forgot that `end_line` may be the same line | **Done.** `blk_folds_at_line(folds, line, &fold)` |
| `content` before and after a command, to know if the text changed | Three | **Done.** `is_edited` of `blk_editor_answer` |
| Edits of the app through an editor, that keep its cursors | The one in Rust, which pretends to be a formatter | **Done.** `blk_editor_edit` |
| Which limit is full, when `missing_bytes` is zero | Nobody can | **Done.** `limit_full` of `blk_editor_answer` |
| The settings that an object has now | Each app keeps a copy | **Done.** `blk_view_settings_get` and the same for the others |
| The version of the library that is running, and the name of a result | Nobody can: there are only macros | **Done.** `blk_version` and `blk_result_name`, in the stable part |

`BLK_SNAPSHOT_HOLDS_MEMORY` is a result that no app looks at, so a key may be lost while a snapshot lives. Proved:
`missing_bytes` is there too, and after reserving it the same command is `BLK_OK`. So the loop has to look at `missing_bytes`
and not at the result.

### Only the grammars of what is open

**Done on December 24, 2026**, with the approval of the owner: `blk_grammars_of_file` in `blinky_grammars.h`, and nothing in
the core. An app that shows files of any language loaded the 95 grammars when it started, for only then it could ask for the
language of a file. The best of 15 times each, with other programs working:

| Grammars | Time | Memory that stays |
| --- | --- | --- |
| All of them | 53 ms | 7.0 MiB |
| C++ | 0.28 ms | 49 KiB |
| Rust | 0.21 ms | 40 KiB |
| TypeScript | 0.54 ms | 71 KiB |

What an app has to know:

- The numbers of languages and types are of each `blk_languages`, so an app makes the colours of its theme for each one.
- A lexer takes 1.6 MiB and belongs to one `blk_languages`. Both examples had one for each document already.
- Markdown and MDX may have a block of any language, so their list has all the grammars, and they take what they took. An app
  that wants less gives a smaller `grammars_max`, and the blocks of the other languages have no colours.

The other way, that the core loads a language when it is needed, breaks two promises: that nothing is allocated after an
object is created, and that a `blk_languages` never changes and any thread may use it.

## Looked at, and right

- **Results**: after each one of `blk_editor_do` an app can go on, but for the limit without a name.
- **Growth**: an old app with a new library works, and `cmake/grown.cmake` checks it.
- **Units**: places are bytes with 64 bits, but for 6. Lines have 32 bits after `BLK_UNSTABLE`, as the header says.
- **From right to left**: it is done, and nothing had to change. `blk_view_runs` and `blk_view_boxes` are new, and so are some
  fields at the end of `blk_view_options`, `blk_view_settings` and `blk_view_box`.
- **Several people**: `blk_command` has a `size`, flags and a `tag`, so undo of only one's own has where to go.
- **Files larger than memory**: a function with a result can say "wait". `blk_text_end` and the few that give a value cannot,
  and those files would need their own object. It is better than a result in functions that never fail today.
- **Threads**: each object says who may call it. It was read, and not tested again.

# Completion

Phase 5b. The app gives the proposals. The core filters and orders them, says which one is selected, when the list opens,
stays and closes, and does what accepting one does. G5.5 asks for the same order and the same text as Monaco. The core
never asks the network, the clock or a language server: it says what it needs, and the app gives it.

## Parts

Each one only knows the ones before it.

| Part | What it does | In Monaco |
| --- | --- | --- |
| Letters (`fuzzy_text.c`) | The first letters of a text in units of UTF-16, and the same in lower case | `toLowerCase` |
| Fuzzy (`fuzzy.c`) | How well some letters match a word, and where | `filters.ts` |
| Texts (`completion_text.c`) | Compares two texts as JavaScript does | `strings.ts` |
| List (`completion_list.c`) | Keeps the proposals, in their first order | `suggest.ts` |
| Order (`completion_order.c`) | Orders numbers, and keeps the ones that are the same as they were | `Array.sort` |
| Near (`completion_near.c`) | How far the closest use of each word is | `wordDistance.ts` |
| Model (`completion_model.c`) | Which ones match what is written, and in what order | `completionModel.ts` |
| Picks (`completion_picks.c`) | What was accepted before, to select it again. An app has one for all its editors | `suggestMemory.ts` |
| Place (`completion_place.c`) | The line of the cursor: its word, its blanks, and whether suggestions may come on their own | `LineContext` |
| Typed (`completion_typed.c`) | What the user typed over, for `$TM_SELECTED_TEXT` | `suggestOvertypingCapturer.ts` |
| Session (`completion_session.c`) | When it opens, asks again, filters and closes | `suggestModel.ts` |
| Accept (`completion_accept.c`) | What accepting one does to the text | `suggestController.ts`, `suggestAlternatives.ts`, `suggestCommitCharacters.ts` |

## Who owns the texts

**The core copies what it compares**: the label, the filter text, the sort text and the text to insert. So the app may free
its answer, or read it from a server, as soon as it gave it. A text that is the same as the label is kept once, and that
is most of them.

The rest stays in the app, with the number that it gave to the proposal: the documentation, the detail, the letters that
accept it, the other edits and the command. Only the proposal that is accepted needs them, and in LSP they may come later
(`completionItem/resolve`). The app gives them when it accepts, or after it with `blk_completion_late_edits`.

## Memory

**The app gives it once**, with its limits, and the same object serves for every list. Nothing is asked for later.

What the usual limits take (`bk_completion_usual_limits`), with 64 bytes of text for each proposal. `completion_test.c`
checks it.

| Proposals | Memory | What `blk_completion_create` asks for, with the text that one inserts and the one that is typed over |
| --- | --- | --- |
| 1,000 | 0.4 MiB | 0.58 MiB |
| 10,000 | 1.7 MiB | 1.86 MiB |
| 100,000 | 14.4 MiB | 14.56 MiB |

| What | How much |
| --- | --- |
| Each proposal | 64 bytes: where its texts are, its range, its kind, and which letters it has |
| Its order | 20 bytes: its score, and three lists of numbers (the ones that are seen, the ones they come from, and room to order them) |
| Its distance, only with `near_max` | 16 bytes |
| Its texts | What they take, without repeating the label |
| The table of a comparison | 66 KiB, one for all of them |
| The line before the cursor | 4 KiB, twice: now, and when something matched for the last time |
| What was typed over | 64 KiB |
| The text to insert, with its `$` as in a snippet | Twice `insert_bytes_max` |
| The picks, apart, as they serve for every editor | 28 bytes each one, and their texts: 24 KiB for 300 and 16 KiB of texts |

## When something does not fit

**The text of the document never notices.** A list that lacks something says so, and everything else goes on.

| What does not fit | What happens |
| --- | --- |
| A proposal (`items_max`, `text_bytes_max`) | It is left out, and the ones after it that do fit are in. `bk_completion_add_some` answers how many did not fit, and `missing_count` keeps it |
| Proposals for the distance (`near_max`) | There is no bonus for the words that are close |
| What was typed over (`typed_bytes_max`) | It is forgotten, and the variable of the snippet has its default |
| A text to insert that is longer than `insert_bytes_max`, or more than `edits_max` other edits | `BK_LIMIT_REACHED` when it is accepted, and nothing changes: neither the text, nor the other edits |
| A pick (`count_max` and `texts_max` of `bk_completion_picks_create`) | The oldest ones go. One that is larger than everything is not remembered |
| A range that starts more than 4 KiB before the cursor | That proposal does not match |
| The two anchors of a list, in a document that has no room for more (`anchors_max`) | What was typed since then only goes out up to the cursor, and the list closes when another person writes |

## When other people write

The ranges of the proposals are columns of the line as it was when they were asked. So a list keeps two anchors: where the
cursor was then, and the end of what this person typed since, where the old text goes on. What somebody else writes there
goes after the second one. Before each change of another person, the list is told where it is:

| Where they write or delete | What accepting one does |
| --- | --- |
| Before the first anchor | If the anchor is at another column or line after it, the list closes, as it does in Monaco when something else moves the cursor. Also if it is where it was, and some proposal starts before the end of what they changed: accepting it would take that out. Until the answer comes nobody knows where each one starts, so the list closes then |
| Between both, before the cursor | The list closes if they wrote something, which any proposal would take out |
| Between both, after it | Nothing after the cursor goes out, for nobody knows whose each letter is |
| After the second one | What was typed goes out. A range that reaches the first letter that they changed ends at the anchor |

Another proposal may take the place of the one that was accepted: that one is undone first. Undo brings nothing that somebody
else deleted too, and nothing tells it when they do, for the text does not change. So the size of the text before the first one is
kept, 8 bytes, and compared after that undo. If it is another one, the undo is done again and the first proposal stays.

## Units of UTF-16 and bytes of UTF-8

Monaco counts in units of UTF-16, and it is seen: the limit of 128 letters, one point for each letter that is skipped,
the columns of the ranges, and which text goes first. So the columns of a proposal are in units of UTF-16, as the ones
of LSP, and the score is too. The texts are kept in UTF-8:

- A text of ASCII, which is most of them, has the same numbers in both. It is only widened.
- Any other one is turned into units when it is compared, and only its first 130: the fuzzy filter does not look at more.
- Two texts are ordered by units. In UTF-8 the bytes give the order of the code points, which is another one for the
  letters from U+E000 to U+FFFF against the ones after U+FFFF. The first byte that is different says which case it is.
- `toLowerCase` may make a text longer (`İ` becomes two), and the last sigma of a word is another letter. Monaco compares
  the unit `i` of a text with the unit `i` of the other one, although they are no longer the same letter. It is done the
  same way here, from the tables of `letter_case.h`.
- Where a letter matched is given in bytes, and half a letter is the whole letter.

## How it is fast

- Each proposal has 64 bits that say which letters it has. If what is written has another one, it is not compared: most
  proposals end there.
- One letter more filters only the ones that matched, as in Monaco.
- The order is a number of 64 bits for each proposal, and it is ordered by the parts of that number (`radix`), which
  keeps the ones that are the same as they were.
- The first order, by the texts, joins lists that are in order already, as the ones of a language server are.

## For an app

`src/api/completion.c` puts it in `blinky.h`, as `blk_completion`, and `src/api/picks.c` the picks. An editor tells its
proposals what each command did, so an app only looks at their state after it. All the sources answer in one call: a
command cannot come between two of them, and an answer with something wrong changes nothing. What a server says is
checked there: the text is UTF-8, no range ends before it starts, and nobody answers what was not asked.
`proposals_fuzz` is an app whose servers say anything, at any time.

## Time

There is no clock. What Monaco does after a delay (`quickSuggestionsDelay`), here is a flag, `is_quick`: the app calls
`bk_completion_tick` after the delay that it likes. `request.is_waiting` says that somebody has to be asked. Each request has a number, and an answer to an old one does nothing.

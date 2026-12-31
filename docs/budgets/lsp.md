# Language servers

Phase 5c, the module `lsp` (D12). It is a library of its own, `blinky_lsp`, with its header `include/blinky_lsp.h`. It speaks
version 3.18 of the protocol with one server. `parity/lsp.json` has its 95 methods, all of them done, who does each one,
and its test.

It never reads or writes by itself: bytes in, bytes out. The app starts the server and moves the bytes, and it has the
clock: it cancels what takes too long. So it works over a process, over a WebSocket and in a test that repeats itself.

| Part | What it does |
| --- | --- |
| `frame.c` | Cuts what comes into messages, by their `Content-Length` |
| `glance.c` | Reads a message that is too long to keep, only to find its number |
| `json.c` | Reads one message into an array of nodes, which say where their text is |
| `write.c` | Writes messages into the room of what goes out |
| `client.c` | The life of the server, the requests that wait for an answer, on both sides |
| `capabilities.c`, `offers.c` | What the client says that it can do, and what the server does |
| `sync.c`, with `src/base/pieces.c` | Tells the server what changes in each document |
| `question.c` | Writes what each method asks with, from places of the text |
| `answers.c`, `proposals.c` | What a server answers, as what the core takes: edits, proposals, hints, folds, colours |

## Memory

All of it comes once, with the client. These are its limits and what each one takes.

| Part | Bytes |
| --- | --- |
| A message that comes in | The longest one, 16 MiB. A completion of clangd has some hundreds of KB, and one of a large package some MB |
| Its nodes | 16 for each value or key: 1 million of them. Nothing limits how deep they go: nobody calls itself to read them |
| What goes out | 4 MiB, and at least the longest text of a document that is open, with its escapes |
| Requests that wait | 256 on each side, and one more for `shutdown` |
| What a server adds later | 256 registrations, by their `id` and their method: two of them may share one `id`. 4 more bytes each are a table of the names, which every message makes again, so one that has many costs as much as there is |
| Documents | 2.2 KiB for each one of 256: 2 KiB are its address |

## What happens at each limit

| What ends | What happens |
| --- | --- |
| The room of a message | It is skipped as it comes, without keeping it, but all of it is looked at to find its number, which some servers write at the end. Its request ends with an error, and the next message is read as any other |
| Its nodes | The same |
| The room of what goes out | The request is refused, and nothing of it is written. An edit of a document is never lost: the document is marked, all of its text goes when there is room, and until then nobody asks about it. What was sent already leaves its room to what comes, so a message is refused only if it is larger than all that is free. A text that is larger than all the room never goes, and what is asked about it is `BLK_UNSUPPORTED`, not `BLK_LIMIT_REACHED`: there is nothing to wait for. What was counted of it stays after a key, as the least that it takes, so in 4 MB of JSON each key takes 0.001 ms. It took 15 |
| The room of a document that is open | The snapshot of the client holds what a command takes out, so the command may answer `BLK_SNAPSHOT_HOLDS_MEMORY` until the app reserves `missing_bytes`. A test replaces all of a text 3,000 times in one that is almost full: fewer than 8 reserves are enough |
| The room of an answer to the server | The server is given up, with `BLK_LSP_LOST`, and all that waited fails: it asks, and did not read what it was told for as long as it takes to fill all of the room. The answers that the app gives with `blk_lsp_reply` are only refused |
| The table of requests | The request is refused, but for `shutdown`, which has its own place |
| More than 1,024 changes in a command | All of the text goes |
| A header that is wrong | Nobody knows where the next message starts. The client is broken, each request ends with an error, and the app starts the server again |

## What the protocol does not have

The 95 methods of the protocol go by a number, and the client looks at whether the server has each one. What a server has of
its own goes by its name, and nobody looks at it. A name of the protocol is refused there, because the client sends some of
those by itself, and a `didOpen` of the app would leave the texts of both sides different. A name takes no memory: it is
written, and the request keeps only its number and its `tag`.

## How a text and its server stay equal

A document keeps one snapshot: the text that the server has. The app calls `blk_lsp_document_changed` after each command,
undo or redo, with none left out. Each change is sent as a range and a text, from the end to the start, so that no change
moves another one, and the places are the ones of the text before the command. A server that counts in bytes needs nothing
more than the line, so UTF-8 is asked for first. A server that asks for nothing but whole texts gets them.

Some answers are only good with the text of when they were asked: rust-analyzer gives the import of a proposal
(`completionItem/resolve`) only for the version that the proposals had. So the app may hold a document until a request ends
(`blk_lsp_document_hold`). It costs one number for each document. What changes meanwhile is not kept: the version waits, and
when the request is answered, fails or is cancelled, all of the text goes, as when there was no room. A save does not wait,
because the file is written by then. The client has no clock, so how long it may take is of the app. One request holds a
document at a time: the last one that the app said.

A version is always of a text that was sent, or that waits to be. A command that leaves the text as it was, as the one of
how lines end, sends nothing and has none. The document counts its commands: if there was more than one since the last call,
its list of changes is only of the last one, and all of the text goes.

A server takes versions up to 2,147,483,647, and they only go up. After the last one a change of the text, or of the cells
of a notebook, is `BLK_LIMIT_REACHED`, and the server keeps the text that it had, so nobody asks about it. The app closes it
and opens it again, which starts with one. The numbers of the requests end there too, and then the app makes a client.

The texts go always with `\n`. If the file has `\r\n`, the server does not know, and its answers do not need it.

An answer has the number and the version of its document, and says if the text is another one now. As in Monaco, what is old
is of no use, but for the colours, the proposals and the problems: the core moves them or checks them.

## Notebooks

A notebook is an address, a type as `jupyter-notebook`, and a list of cells in
order. Each cell is a document as any other one, with its number, so every question about its text works as it does today.
What a document has besides is its notebook, its place in it, and its kind: text to read or code.

| Part | Bytes |
| --- | --- |
| A notebook | 2.2 KiB for each one of 16: 2 KiB are its address |
| Its cells | Nothing: they are documents, and count as such |
| Which notebooks a server wants | 8 KiB for each one of 4: what it says at the start, and what it registers later |

| What the app does | What the server gets |
| --- | --- |
| Opens a notebook with its cells | `didOpen`, with the texts of all of them |
| Puts, takes out or moves cells | `didChange`, with where, how many, and the texts of the new ones |
| Writes in a cell | `didChange`, with the same ranges as a document |
| Saves, closes | `didSave`, `didClose` |

- **A server chooses** by the type and the address of a notebook, and by the language of a cell. A cell that it does not
  want is not sent, and the places that it gets do not count it.
- **A server that knows nothing of notebooks** gets each cell as a document of its own. If it says later that it wants
  notebooks, those documents are closed, and the notebook is opened with its cells.
- **Without room for a change of a text**, all the text of that cell goes later, as with any document. Without room for a
  change of the cells, the notebook is marked and nobody asks about any of them. Once there is room, it is closed and
  opened again, whole. The server still has the cells that went, so they keep their places until it is told. One that comes
  back to its notebook before that takes its own place again. With a server that ended, nobody has to be told.
- **A choice that does not fit** in its room, of 4 KiB of text or 256 values, is refused if it is registered later. At the
  start, it counts as none.
- **A cell that moves** goes in one change and comes in another. In one alone it would open and close the same address, and
  servers do not agree on what comes first.
- **What is optional is not sent**: `metadata` and `executionSummary`, of the notebook and of its cells.
- The test has a server that keeps its own list of cells and texts from what it is told. After each step, both lists are the
  same. `lsp_notebooks_fuzz` does the same with a server that reads late and changes its mind.

## What was found with real servers

- The length of a message has to be its digits and nothing else. With zeros in front clangd reads another number and never
  answers. With blanks in front, rust-analyzer does not either. So the body is moved back to its header, once written.
- `cmake --build build/check --target lsp_servers` speaks with the clangd, gopls, rust-analyzer and zls of this computer. It asks
  for all that each one offers about a file, writes 300 times in it at random, undoes everything, and asks again: the answers
  are the same ones. This is not in the checks of each change, because what they answer is theirs.

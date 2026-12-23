# Language servers

Phase 5c, the module `lsp` (D12). It is a library of its own, `blinky_lsp`, with its header `include/blinky_lsp.h`. It speaks
version 3.18 of the protocol with one server. `parity/lsp.json` has its 95 methods, and says which ones are done.

**Written so far:** `frame.c`, `json.c` and `write.c`. The rest of this page is what the others will do.

It never reads or writes by itself: bytes in, bytes out. The app starts the server and moves the bytes, and it has the
clock: it cancels what takes too long. So it works over a process, over a WebSocket and in a test that repeats itself.

| Part | What it does |
| --- | --- |
| `frame.c` | Cuts what comes into messages, by their `Content-Length` |
| `json.c` | Reads one message into an array of nodes, which say where their text is |
| `write.c` | Writes messages into the room of what goes out |
| `client.c` | The life of the server, the requests that wait for an answer, and what it can do |
| `sync.c` | Tells the server what changes in each document |
| `answers.c` | What a server answers, as what the core takes: edits, proposals, hints, folds, colours |

## Memory

All of it comes once, with the client. These are its limits and what each one takes.

| Part | Bytes |
| --- | --- |
| A message that comes in | The longest one, 16 MiB. A completion of clangd has some hundreds of KB, and one of a large package some MB |
| Its nodes | 16 for each value or key: 1 million of them |
| What goes out | 4 MiB, and at least the longest text of a document that is open, with its escapes |
| Requests that wait | 48 for each one of 256 |
| Documents | 64 for each one, and the bytes of their addresses |
| What the server can do | One bit for each method, and the bytes of its letters that ask, sort or format |

## What happens at each limit

| What ends | What happens |
| --- | --- |
| The room of a message | It is skipped as it comes, without keeping it. Its first 4 KiB are read to find its number, and its request ends with an error. The next message is read as any other |
| Its nodes, or its depth of 64 | The same |
| The room of what goes out | The request is refused, and nothing of it is written. An edit of a document is never lost: the document is marked, and all of its text goes when there is room |
| The table of requests | The request is refused |
| A header that is wrong | Nobody knows where the next message starts. The client is broken, each request ends with an error, and the app starts the server again |

## How a text and its server stay equal

Each change of a command is sent as a range and a text, in the order in which the server applies them: from the end to the
start, so that no change moves another one. The places are the ones of the text before the command. A server that counts in
bytes needs nothing more than the line. The others need the letters of before, so the app takes a snapshot, as for
`blk_ts_parse`. UTF-8 is asked for first.

An answer is about the text that the server had. Each request remembers the version of its document. If the text changed,
the places of the answer move with the changes in between, or the answer is dropped, and each method says which.
A server that asks for nothing but whole texts gets them.

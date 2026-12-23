# Given tokens: colours that come from outside

Monarch colours the text inside of the core. Two others know more and answer later: tree-sitter, in another thread, and
the semantic tokens of a language server. This keeps what they said, moves it with every edit, and puts it over the
colours of Monarch when a row is painted. It is `SparseTokensStore` of Monaco (D11).

A view has two layers of them at most, one over another. Each one belongs to a document and not to an editor. A piece of
a row says what Monarch and each layer gave, and the app decides which one it paints: in Monaco a semantic token may
change only the colour, or only the font. An edit does not raise the version of the tokens, because the rows that it
moves or touches are made again anyway. An answer does, and so does a line break inside of a token, which cuts what it had
in the next lines.

## Memory

| What | How much | Why |
| --- | --- | --- |
| Each token | 12 bytes | Where it starts in its block, how many bytes it has, and a number of the app |
| A block | 128 tokens, 1.5 KiB | An edit moves the ones of one block, one by one |
| The place of each block | 12 bytes, all together and in order | An edit moves all the blocks after it, and nothing else of them |
| The last edits | 256 × 24 bytes, 6 KiB | To move an answer that comes late |

Two blocks that are together never fit in one, so with `n` tokens there are at most `2 × n / 128 + 1` of them. There are
twice as many blocks as full ones would be, and a few more. With 300,000 tokens that is 7 MiB. What does not fit is left
out, and the answer says how many.

## Why not the marks

`marks.h` also has ranges that follow the text. They take 40 bytes instead of 12, they may be one over another, and an
answer of 300,000 tokens would be 300,000 insertions in a tree. Here tokens are in order, none is over another, and
nobody has a name for one.

## Time

`n` tokens, of which an edit touches or an answer replaces `k`:

| What | Steps |
| --- | --- |
| An edit | log n to find its block, 128 tokens at most, `k`, and one addition for each block after it |
| An answer | One for each token, and one edit for each change that it did not know |
| The tokens of a line | log n, and the ones that it has |

One addition for each block: with a million tokens they are some 16,000, in one array. This is what has to be measured.

## How one moves

An edit is a deletion and then an insertion, as in Monaco:

| Where the token is | What happens |
| --- | --- |
| All of it was deleted | It is gone |
| Part of it was deleted | The rest stays |
| Something is written inside | It grows. If that has a line break, it ends there, unless `keeps_lines` |
| One ASCII letter or digit is written at its end | It grows |
| The same at its start | It grows, unless the one before did |
| Anything else is written at one of its ends | It does not grow |

`keeps_lines` is for the comments and strings of tree-sitter, which go on in the next lines. In Monaco a token is of one
line.

An answer forgets the tokens that touch its part, also the ones that go out of it, as Monaco. With `keeps_lines` it does not:
who answers one part after another says nothing of the letters out of it. A token that goes over an end of the part is cut
there, and it is one again if what comes next to it has the same value. If the store is full and one token has to be two,
the second one is left out, and counted.

## What a language server says

`src/language/server_tokens.c` turns the numbers of the LSP into tokens. It keeps nothing: the app gives the text that the
server was asked about, which is a snapshot, the numbers, and room for one token for each five of them. It goes along each
line once, so it takes the letters of the lines that have tokens and one step for each token. A server may be wrong in any
way, so a token that goes back, has no letters or is over the one before is left out and counted, and the others stay.

## An answer that comes late

The app says which version of the text it asked about. The last 256 changes are kept, so an answer about an older text
goes through the ones that it missed, with the same code as any edit. One that is older than that is refused, and the
app asks again.

What is written at the ends of the part that was asked is inside of that part. So an answer about the whole text is
about all of it, whatever was written meanwhile.

## How it is checked

- **A slow model:** a list of tokens, moved one by one, from random edits and answers. It feeds a fuzzer.
- **A row:** the model of the frame looks for the token of each letter on the screen, with two layers, and compares each
  frame with one made from nothing.
- **Monaco:** `given.mjs` records edits and partial answers, with what Monaco paints after each one.

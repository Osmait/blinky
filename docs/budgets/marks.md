# Marks: ranges that follow the text

Errors, results of a search, folds, hints and links are ranges of the text that move with every edit, undo and redo.
There may be tens of thousands. A mark is the range, what it does when somebody writes at its ends, and one number of
its owner. The look of a decoration is not here: it belongs to the view, which finds it with that number.

An anchor (`anchors.md`) is one place that the app keeps, and there are few. ADR 0009 says why marks have their own tree.

## Memory

| What | How much | Why |
| --- | --- | --- |
| Each mark | 40 bytes | Its two ends, the last end of all below it, what those below still have to move, three links, its age, its number and its flags |
| All of them | `count_max` × 40 bytes | Whoever creates them chooses the limit: 100,000 are 3.8 MiB |

They belong to the object that creates them, as a view, and not to the document. That object follows the document
(`followers.h`), which calls it before and after each change, whoever makes it, and once more when the command ends. A
document has room for 32 followers. The marks of a view, its projection, its scroll and its frames are one of them: the
projection tells the others. So sixteen views over one document leave as much room for the rest.

## The tree

A binary tree by where each mark starts. Each node also has the last end of all below it, so a search skips what ends
before the range (the interval tree of Cormen, as `intervalTree.ts` has).

- **An edit moves many at once.** What starts after it moves the same distance, so the tree keeps that distance in one
  node, and the ones below take it when somebody goes through them. Monaco keeps a delta in each node for the same.
- **The ones that the edit touches go out and come back.** Their new place depends on the rules, and may change their
  order.
- **What keeps it short is a number made from the index of each node**: the one with the larger number goes above. It is
  a treap, and it needs no colours and none of the cases of a red-black tree. The number of a mark is always the same,
  so the same steps give the same tree.

## Time

`n` marks, of which an edit touches or a search finds `k`:

| What | Steps |
| --- | --- |
| Add, remove, or read the place of one | log n |
| An edit | (k + 1) · log n |
| The ones of a range | log n + k, by where they start |

A first look, in one run on a busy machine: writing a letter in 1 MiB, all included, takes 1.0 µs with 100 marks and
1.9 µs with 100,000. The measure that counts is the one of G3.1, with the whole frame.

## How one moves

The two ends move as anchors do, with the rules of `nodeAcceptEdit`. The four kinds of Monaco are two flags:

| `TrackedRangeStickiness` | The start goes after the new text | The end goes after it |
| --- | --- | --- |
| `AlwaysGrowsWhenTypingAtEdges` | No | Yes |
| `NeverGrowsWhenTypingAtEdges` | Yes | No |
| `GrowsOnlyWhenTypingBefore` | No | No |
| `GrowsOnlyWhenTypingAfter` | Yes | Yes |

An empty mark whose start would go after its end stays empty where its start is. `BK_MARK_COLLAPSES` is
`collapseOnReplaceEdit`.

## How it is checked

- Every range of a text of four letters, of each kind, with every edit of up to six letters, ends where Monaco leaves it:
  150 edits of 120 marks (`parity/recorded/marks.jsonl`).
- A list with places in UTF-16, moved one by one, against random edits, undo, redo and searches, in a test and in a
  fuzzer. It also looks at the sums of each node, because a wrong one may only make a search slow.
- 20,000 marks added in order, backwards or all in one place leave a tree of less than 60 levels, also after half of
  them go.

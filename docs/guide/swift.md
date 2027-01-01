# In an app of Swift

`Blinky` is a package for SwiftPM, for macOS, iOS and Linux: a text, an editor over it, and the rows to paint. It paints nothing. It has
no dependencies, and Xcode or `swift build` compiles the C that it has inside.

## From nothing to an editor

```sh
mkdir hello && cd hello
swift package init --type executable
swift package add-dependency https://github.com/Osmait/blinky --branch main
swift package add-target-dependency Blinky hello --package blinky
rm Sources/hello/hello.swift
```

On a Mac, `Package.swift` also needs the line `platforms: [.macOS(.v12)],` after its name. In Xcode, all of it is **File › Add Package
Dependencies** with the same address, and the product `Blinky`. There is no version with the package yet: until there is one, it is the branch
`main`.

This goes in `Sources/hello/main.swift`:

```swift
import Blinky

let document = try Document("func hello() {\n}\n", language: Language("swift")!)
let editor = try Editor(document)

// The end of the first line, and then what a person would type.
try editor.select(Selection(at: 14))
try editor.type("\nprint(\"hi\")")

let view = try View(editor, .cells(columns: 40, rows: 10))
for row in try view.frame().rows {
    print(row.line + 1, row.pieces.map { "\($0.text)<\($0.colour)>" }.joined())
}

try editor.run(.undo)
print("After undo:", document.line(1)!)
```

`swift run` compiles all of it the first time, and prints what is on the screen, with the name of each colour:

```output
1 func<keyword.swift> <white.swift>hello<identifier.swift>(<delimiter.parenthesis.swift>)<delimiter.parenthesis.swift> <white.swift>{<delimiter.curly.swift>
2     <white.swift>print<identifier.swift>(<delimiter.parenthesis.swift>"<string.quote.swift>hi<string.swift>"<string.quote.swift>)<delimiter.parenthesis.swift>
3 }<delimiter.curly.swift>
4 
After undo:     print()
105.0 points
29 bytes
```

`type` is what a person types: Enter indented, and `(` and `"` brought the other one. Undo goes back by words, as in Monaco. The last two lines
are of the code further down. The names of the colours are the ones of Monaco. A
theme looks for the longest start that it knows: `keyword.swift`, and then `keyword`.

## What there is

| Type | What it is |
| --- | --- |
| `Document` | A text with its undo, its language, its marks, and the bytes of its file |
| `Editor` | The cursors over a document. `run` does each command of `Do`, `type` and `paste` write |
| `View` | A screen: `frame()`, the scroll, what is under the mouse, and where a cursor is |
| `Frame` | What is on it: rows, and in each one its pieces with their colour, its selections and its marks |
| `Finder` | The box to find and replace |
| `Snapshot` | A text as it was, for another thread |
| `Settings`, `Look` | How it writes, and how large the screen and the letters are |

Places are bytes of UTF-8, as in the rest of Blinky. `place(_:)` and `position(of:_:)` give the ones of `NSString`, which AppKit and UIKit
speak. A command with something more is a `Command`: `editor.run(Command(.wordRight).words(.end).selecting())`.

An error is a `BlinkyError`. Having nothing to do is not one: `run(.undo)` answers `false`.

## What cannot go wrong

- **Nothing has to be closed**, and nothing goes in the wrong order. A view keeps its editor, and an editor its document.
- **A frame is a value.** It stays as it is after the next key, and another thread may paint it. Only `view.letters(of:)` asks about a row, and
  if its letters are not on the screen any more it throws `.stale`.
- **One actor has a document**, with its editors and its views. They are not `Sendable`, so with Swift 6 the compiler refuses the rest. If an app goes
  around it and two threads are in the same document at once, the program stops and says so. What goes to another thread is a `Snapshot`.
- **An editor has one view and one finder**: a second one throws `.busy`. Another view of the same text is another `Editor`.

## Letters of any width

In a window, the app measures. The function is asked once for each letter, and may not use the document nor its editors:

```swift
// An app asks its fonts here.
func width(of text: String, _ font: Font) -> Double { text == "i" ? 3.5 : 7.5 }

let look = Look.pixels(width: 800, height: 600, rowHeight: 18, letterWidth: 7.5)
let window = try View(Editor(document), look) { text, font in width(of: text, font) }
print(try window.frame().rows[0].width, "points")
```

`setLook` is for another size of the window, and `reveal(editor.selection.range)` goes where the cursor is after each key.

## The rest of Blinky

Everything of `blinky.h` is in the product `CBlinky`, as C: completion, the comparison of two texts, hints, sticky lines, the ruler, snippets.
`withUnsafePointer` of a document, an editor or a view gives the object of C, only until it returns:

```swift
import CBlinky

let bytes = document.withUnsafePointer { blk_text_end(blk_document_text($0)).byte }
print(bytes, "bytes")
```

The modules are products too, and only who asks for one compiles it: `CBlinkyVim`, `CBlinkyLsp`, `CBlinkyTogether` and `CBlinkyLarge`. With the
raw functions the care is the one of C, which [the other pages](README.md) explain. Colours by tree-sitter are not in the package.

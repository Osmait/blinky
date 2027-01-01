// An editor that types, undoes and prints a frame with its colours: `swift run blinky-example`.
import Blinky

/// The colour of a terminal for a name as `keyword.swift`, by its longest start that is here.
func colour(of name: String) -> String {
    let theme = ["keyword": "35", "string": "32", "comment": "90", "number": "33", "type": "36"]
    var parts = name.split(separator: ".")
    while !parts.isEmpty {
        if let colour = theme[parts.joined(separator: ".")] { return colour }
        parts.removeLast()
    }
    return "39"
}

func show(_ title: String, _ view: View) throws {
    print("\(title):")
    for row in try view.frame().rows {
        let number = row.isFirstOfLine ? "\(row.line + 1)" : " "
        let text = row.pieces.map { "\u{1B}[\(colour(of: $0.colour))m\($0.text)" }.joined()
        print(" \(number)  \(text)\u{1B}[0m")
    }
}

let document = try Document("// A greeting.\nfunc hello() {\n}\n", language: Language("swift")!)
let editor = try Editor(document)
let view = try View(editor, .cells(columns: 60, rows: 8))

// The end of the second line, and then what a person would type.
try editor.select(Selection(at: document.lineRange(1)!.upperBound))
try editor.type("\nlet count = 2\nprint(\"hello\", count")
try show("Typed", view)

try editor.run(.undo)
try show("After one undo", view)

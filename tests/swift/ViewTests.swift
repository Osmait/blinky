import Blinky
import Testing

@Suite struct ViewTests {
    @Test func aFrameHasItsColours() throws {
        let (document, editor) = try written("let a = \"b\"\n", Language("swift")!)
        let view = try View(editor, .cells(columns: 20, rows: 4))
        // The colours of the first one may take brackets out of a text, so it may be late.
        _ = try view.frame()
        let frame = try view.frame()
        #expect(frame.rows.map(\.text) == ["let a = \"b\"", ""] && !frame.isLate)
        let row = frame.rows[0]
        #expect(row.pieces.map(\.text).joined() == row.text)
        #expect(row.pieces[0].text == "let" && row.pieces[0].colour.hasPrefix("keyword"))
        #expect(row.pieces.contains { $0.text.contains("b") && $0.colour.hasPrefix("string") })
        #expect(row.line == 0 && row.isFirstOfLine && row.y == 0 && row.height == 1)
        #expect(row.width == 11)
        #expect(frame.cursors.count == 1 && frame.cursors[0].isMain && frame.cursors[0].byte == 0)
        try editor.run(.selectAll)
        let selected = try view.frame().rows[0].selections
        #expect(selected.map(\.range) == [0..<11] && selected[0].goesOn)
        #expect(document.linesCount == 2)
    }

    @Test func brackets() throws {
        let (_, editor) = try written("f(a[0]) }", Language("swift")!)
        let view = try View(editor, .cells(columns: 20, rows: 4))
        while !editor.rest() {}
        try editor.select(Selection(at: 1))
        let row = try view.frame().rows[0]
        let levels = row.pieces.filter { $0.bracketLevel != nil }.map { ($0.text, $0.bracketLevel!) }
        #expect(levels.map(\.0) == ["(", "[", "]", ")"] && levels.map(\.1) == [0, 1, 1, 0])
        #expect(row.pieces.filter(\.isBracketAlone).map(\.text) == ["}"])
        #expect(row.marks.filter { $0.look == Look.bracketMatch }.map(\.range) == [1..<2, 6..<7])
    }

    @Test func marksAreSeen() throws {
        let (document, editor) = try written("one two")
        let view = try View(editor, .cells(columns: 20, rows: 4))
        try document.mark(Mark(0..<3, look: 7))
        try document.mark(Mark(4..<7, look: 8, paintsLetters: true))
        let finder = try Finder(editor)
        try finder.search("two")
        finder.finish()
        let row = try view.frame().rows[0]
        #expect(row.marks.contains { $0.range == 0..<3 && $0.look == 7 })
        #expect(row.marks.contains { $0.range == 4..<7 && $0.look != 8 })
        #expect(row.pieces.first { $0.text == "two" }?.looks == [8])
    }

    @Test func theScreenMoves() throws {
        let lines = (0..<100).map { "line \($0)" }.joined(separator: "\n")
        let (document, editor) = try written(lines)
        let view = try View(editor, .cells(columns: 20, rows: 10))
        try view.scroll(to: 50)
        try #expect(view.frame().rows[0].text == "line 50")
        try view.scroll(by: -10)
        try #expect(view.extent().scrollTop == 40)
        try view.scroll(by: Int.max)
        try view.scroll(by: Int.min)
        try #expect(view.extent().scrollTop == 0)
        try #expect(view.extent().height >= 100 && view.extent().rowsSeen == 10)
        try view.reveal(document.count..<document.count, .center)
        try #expect(view.spot(of: document.count).y >= 0)
        try view.scroll(to: 0)
        let hit = try view.hit(x: 5, y: 3)
        #expect(hit.line == 3 && !hit.isPastRow && !hit.isPastEnd)
        try editor.run(Command(.moveTo).at(hit))
        #expect(editor.selection.cursor == hit.place)
        let spot = try view.spot(of: hit.place)
        #expect(spot.x == 5 && spot.y == 3 && spot.height == 1)
    }

    @Test func theLookChanges() throws {
        let (_, editor) = try written("some long words here")
        let view = try View(editor, .cells(columns: 40, rows: 10))
        try #expect(view.frame().rows.count == 1)
        var look = view.look
        look.width = 10
        look.wrap = .width
        try view.setLook(look)
        let rows = try view.frame().rows
        #expect(rows.count > 1 && !rows[1].isFirstOfLine)
        look.wrap = .column(0)
        #expect(look.wrap == .column(1))
        look.scrollsPastEnd = false
        look.rowsAround = 2
        #expect(!look.scrollsPastEnd && look.rowsAround == 2)
    }

    /// The last column is for the cursor, whichever of the two is said first.
    @Test func aTerminalWrapsAtItsWidth() throws {
        let (_, editor) = try written("123456789\n1234567890")
        var look = Look.cells(columns: 40, rows: 10)
        look.wrap = .width
        look.width = 10
        let view = try View(editor, look)
        try #expect(view.frame().rows.map(\.text) == ["123456789", "123456789", "0"])
        look.wrap = .column(5)
        try view.setLook(look)
        try #expect(view.frame().rows.map(\.text) == ["12345", "6789", "12345", "67890"])
    }

    @Test func lettersFromRightToLeft() throws {
        let (_, editor) = try written("ab \u{5D0}\u{5D1} cd")
        let view = try View(editor, .cells(columns: 40, rows: 4))
        let row = try view.frame().rows[0]
        let letters = try view.letters(of: row)
        #expect(letters.map(\.left) == [0, 1, 2, 4, 3, 5, 6, 7])
        // The second one of the two starts at its right side.
        try #expect(view.left(of: letters[4].range.lowerBound, in: row) == 4)
        try #expect(view.spot(of: letters[4].range.lowerBound).x == 4)
    }

    @Test func theAppMeasures() throws {
        let (_, editor) = try written("im")
        let look = Look.pixels(width: 300, height: 100, rowHeight: 20, letterWidth: 8)
        let view = try View(editor, look) { text, _ in text == "i" ? 3.5 : 12.25 }
        let row = try view.frame().rows[0]
        let letters = try view.letters(of: row)
        #expect(letters.map(\.left) == [0, 3.5] && letters.map(\.right) == [3.5, 15.75])
        #expect(row.width == 15.75 && row.height == 20)
        try #expect(view.left(of: 1, in: row) == 3.5)
        try #expect(view.left(of: 2, in: row) == 15.75)
        #expect(throws: BlinkyError.invalid) { try view.left(of: -1, in: row) }
    }
}

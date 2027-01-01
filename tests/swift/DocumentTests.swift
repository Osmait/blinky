import Blinky
import Testing

@Suite struct DocumentTests {
    @Test func placesAreCounted() throws {
        let document = try Document("one\naé😀b\n")
        #expect(document.count == 13 && document.linesCount == 3)
        #expect(document.line(1) == "aé😀b" && document.lineRange(1) == 4..<12)
        #expect(document.line(3) == nil && document.line(-1) == nil)
        let place = try document.place(11)
        #expect(place.byte == 11 && place.line == 1 && place.scalars == 7 && place.utf16 == 8)
        try #expect(document.position(of: 11) == Position(line: 1, column: 4))
        try #expect(document.position(of: 11, .utf8) == Position(line: 1, column: 7))
        try #expect(document.position(of: 11, .utf32) == Position(line: 1, column: 3))
        try #expect(document.byte(of: Position(line: 1, column: 4)) == 11)
        try #expect(document.byte(of: Position(line: 9, column: 0)) == 13)
        try #expect(document.text(in: 4..<7) == "aé")
        try #expect(document.text(in: 4..<4).isEmpty)
    }

    @Test func whatIsWrongIsAnError() throws {
        let document = try Document("é")
        #expect(throws: BlinkyError.invalid) { try document.place(1) }
        #expect(throws: BlinkyError.invalid) { try document.place(-1) }
        #expect(throws: BlinkyError.invalid) { try document.text(in: 0..<3) }
        #expect(throws: BlinkyError.invalid) { try document.text(in: 1..<2) }
        #expect(throws: BlinkyError.invalid) { try document.edit(0..<9, "") }
        #expect(throws: BlinkyError.invalid) { try document.edit(0..<1, "") }
        #expect(document.text == "é")
        #expect(throws: (any Error).self) { try Document("", limits: Limits(cursors: -1)) }
        #expect(BlinkyError.invalid.description == "a place or a value is not right")
    }

    @Test func aFileIsAsItWas() throws {
        let bytes: [UInt8] = [0xEF, 0xBB, 0xBF] + Array("a\r\nb\r\n".utf8)
        let document = try Document(bytes: bytes)
        #expect(document.text == "a\nb\n" && document.newline == .crlf)
        #expect(!document.replacedInvalid)
        try #expect(document.fileBytes() == bytes)
        try document.setNewline(.lf)
        try #expect(document.fileBytes() == [0xEF, 0xBB, 0xBF] + Array("a\nb\n".utf8))
        #expect(try Document(bytes: [0x61, 0xFF]).replacedInvalid)
        // What has no storage of its own.
        #expect(try Document(bytes: (97...99).lazy.map { UInt8($0) }).text == "abc")
    }

    @Test func editsAreOneStep() throws {
        let document = try Document("one two")
        let saved = document.content
        try document.edit([Edit(0..<3, "1"), Edit(4..<7, "2")])
        #expect(document.text == "1 2" && document.content != saved)
        // The last one of the text is the first one that was made.
        #expect(document.changes.map(\.newEnd.byte) == [5, 1])
        try #expect(document.undo())
        #expect(document.text == "one two" && document.content == saved)
        try #expect(!document.undo())
        try #expect(document.redo())
        #expect(document.text == "1 2")
    }

    @Test func itGrows() throws {
        let document = try Document("")
        let long = String(repeating: "a line of some letters\n", count: 1000)
        for _ in 0..<200 { try document.edit(0..<0, long) }
        #expect(document.count == 200 * 23_000)
    }

    @Test func marksFollowTheirText() throws {
        let document = try Document("one two")
        let mark = try document.mark(Mark(4..<7, look: 5, owner: 1))
        try document.edit(0..<0, "a ")
        #expect(document.range(of: mark) == 6..<9)
        #expect(document.remove(mark) && !document.remove(mark))
        #expect(document.range(of: mark) == nil)
        let other = try document.mark(Mark(0..<1, look: 5, owner: 2))
        document.removeMarks(of: 2)
        #expect(document.range(of: other) == nil)
        #expect(throws: BlinkyError.invalid) { try document.mark(Mark(0..<99, look: 5)) }
    }

    @Test func searches() throws {
        let document = try Document("cat Cat concat")
        try #expect(document.search("cat") == [0..<3, 11..<14])
        try #expect(document.search("cat", .ignoringCase) == [0..<3, 4..<7, 11..<14])
        try #expect(document.search("cat", [.ignoringCase, .wholeWords]) == [0..<3, 4..<7])
    }

    @Test func languages() throws {
        #expect(Language("C++")?.name == "cpp" && Language("no such") == nil)
        #expect(Language(file: "a/b.go")?.name == "go")
        #expect(Language(file: "run", text: "#!/bin/sh\n")?.name == "shell")
        #expect(Language(file: "nobody.knows") == nil)
        #expect(Language.plain.name == "plaintext")
        let document = try Document("let a = 1", language: Language("swift")!)
        #expect(document.language == Language("swift"))
        try document.setLanguage(.plain)
        #expect(document.language == .plain)
    }

    @Test func aSnapshotGoesToAnotherThread() async throws {
        let document = try Document("before\nand after")
        let snapshot = try document.snapshot()
        async let read = Task.detached {
            var bytes: [UInt8] = []
            snapshot.forEachChunk { bytes.append(contentsOf: $0) }
            return String(decoding: bytes, as: UTF8.self)
        }.value
        try document.edit(0..<document.count, "something else")
        #expect(await read == "before\nand after")
        #expect(snapshot.text == "before\nand after" && snapshot.linesCount == 2)
        #expect(snapshot.lineRange(1) == 7..<16 && snapshot.count == 16)
        try #expect(snapshot.search("and") == [7..<10])
    }
}

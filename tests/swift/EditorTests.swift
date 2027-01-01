import Blinky
import Testing

func written(_ text: String, _ language: Language = .plain) throws -> (Document, Editor) {
    let document = try Document(text, language: language)
    return (document, try Editor(document))
}

@Suite struct EditorTests {
    @Test func typesAndUndoes() throws {
        let (document, editor) = try written("one\n")
        try #expect(!editor.run(.undo))
        try editor.type("a")
        #expect(document.text == "aone\n")
        #expect(document.canUndo && !document.canRedo)
        try #expect(editor.run(.undo))
        #expect(document.text == "one\n")
        try #expect(editor.run(.redo))
        #expect(document.text == "aone\n")
        #expect(editor.selection == Selection(at: 1))
        #expect(editor.selections == [Selection(at: 1)])
    }

    @Test func bracketsBringTheOther() throws {
        let (document, editor) = try written("", Language("swift")!)
        try editor.type("f(")
        #expect(document.text == "f()")
        var settings = editor.settings
        #expect(settings.closesPairs && settings.insertsSpaces && settings.tabSize == 4)
        settings.closesPairs = false
        settings.isReadOnly = true
        try editor.setSettings(settings)
        #expect(!editor.settings.closesPairs && editor.settings.isReadOnly)
        try #expect(!editor.type("x"))
    }

    @Test func settingsAreTheOnesOfTheText() throws {
        let document = try Document("a\n\tb\n\t\tc\n")
        #expect(!Settings(of: document).insertsSpaces)
        #expect(!(try Editor(document)).settings.insertsSpaces)
    }

    @Test func commandsHaveWhatTheyNeed() throws {
        let (document, editor) = try written("some words here")
        try editor.run(Command(.wordRight).words(.end).selecting())
        #expect(editor.selection == Selection(anchor: 0, cursor: 4))
        try editor.run(Command(.case).case(.upper))
        #expect(document.text == "SOME words here")
        try editor.select(Selection(at: 3))
        try editor.run(Command(.right).count(3))
        #expect(editor.selection == Selection(at: 6))
        #expect(editor.word(at: 6) == 5..<10)
        #expect(editor.word(at: -1) == nil)
    }

    @Test func eachCursorPastesItsText() throws {
        let (document, editor) = try written("a\nb")
        try editor.select([Selection(at: 0), Selection(at: 2)])
        try editor.run(Command(.paste).text("1\n2").texts(["1", "2"]))
        #expect(document.text == "1a\n2b")
        try editor.select([Selection(anchor: 0, cursor: 2)])
        #expect(editor.copied.map(\.text) == ["1a"] && !editor.copied[0].isLine)
        try editor.select([Selection(at: 0)])
        #expect(editor.copied.map(\.text) == ["1a\n"] && editor.copied[0].isLine)
    }

    @Test func editsInAnyOrder() throws {
        let (document, editor) = try written("one two")
        try editor.edit([Edit(4..<7, "2"), Edit(0..<3, "1")])
        #expect(document.text == "1 2")
        try editor.run(.undo)
        #expect(document.text == "one two")
    }

    @Test func folds() throws {
        let (_, editor) = try written("func f() {\n    a()\n    b()\n}\n", Language("swift")!)
        while !editor.rest() {}
        #expect(editor.isFolded(0) == false)
        #expect(editor.isFolded(1) == nil)
        try #expect(editor.toggleFold(0))
        #expect(editor.isFolded(0) == true)
        try editor.unfoldAll()
        #expect(editor.isFolded(0) == false)
        try editor.foldAll()
        #expect(editor.isFolded(0) == true)
        #expect(throws: BlinkyError.invalid) { try editor.toggleFold(-1) }
    }

    @Test func findsAndReplaces() throws {
        let (document, editor) = try written("a cat, a Cat, a dog")
        let finder = try Finder(editor)
        try finder.search("cat", instead: "cow")
        finder.finish()
        #expect(finder.count == 2 && !finder.isSearching && !finder.isPatternWrong)
        #expect(finder.match(1) == 9..<12)
        #expect(finder.match(2) == nil && finder.match(-1) == nil)
        try finder.next()
        #expect(editor.selection.range == 2..<5)
        #expect(finder.current == 0)
        try finder.replaceAll()
        #expect(document.text == "a cow, a cow, a dog")
        try editor.run(.undo)
        #expect(document.text == "a cat, a Cat, a dog")
        try finder.search("(", .regex)
        #expect(finder.isPatternWrong)
        try finder.search("Cat", .matchingCase)
        finder.finish()
        #expect(finder.count == 1)
    }
}

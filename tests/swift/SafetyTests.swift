import Blinky
import CBlinky
import Foundation
import Testing

/// Something of an app that Swift lets go to another thread, because the app said that it is safe.
struct Smuggled<Value>: @unchecked Sendable {
    let value: Value
}

/// What the compiler refuses is in `samples/`, which `cmake/swift.cmake` checks.
@Suite struct SafetyTests {
    @Test func aFrameIsReadAfterTheNextOne() throws {
        let (_, editor) = try written("one\n")
        let view = try View(editor, .cells(columns: 20, rows: 4))
        let first = try view.frame()
        // The memory of a frame is not always the one of the frame before.
        for _ in 0..<4 {
            try editor.type(String(repeating: "many letters ", count: 1000))
            _ = try view.frame()
        }
        #expect(first.rows[0].text == "one" && first.rows[0].pieces.map(\.text) == ["one"])
        #expect(throws: BlinkyError.stale) { try view.letters(of: first.rows[0]) }
        #expect(throws: BlinkyError.stale) { try view.left(of: 0, in: first.rows[0]) }
    }

    @Test func aRowIsOfOneView() throws {
        let (document, editor) = try written("one")
        let view = try View(editor, .cells(columns: 20, rows: 4))
        let other = try View(Editor(document), .cells(columns: 20, rows: 4))
        let row = try view.frame().rows[0]
        _ = try other.frame()
        #expect(throws: BlinkyError.stale) { try other.letters(of: row) }
        try editor.type("a")
        #expect(throws: BlinkyError.stale) { try view.letters(of: row) }
    }

    @Test func whatIsUsedStays() throws {
        var view: View? = try View(
            Editor(Document("a text that nobody else has")), .cells(columns: 40, rows: 4))
        let frame = try #require(try view?.frame())
        let finder = try Finder(#require(view?.editor))
        view = nil
        #expect(frame.rows[0].text == "a text that nobody else has")
        try finder.search("nobody")
        finder.finish()
        #expect(finder.count == 1)
    }

    @Test func aSnapshotOutlivesItsDocument() throws {
        var document: Document? = try Document("a text")
        let snapshot = try #require(try document?.snapshot())
        document = nil
        #expect(snapshot.text == "a text")
    }

    @Test func anEditorHasOneView() throws {
        let (_, editor) = try written("one")
        do {
            let view = try View(editor, .cells(columns: 20, rows: 4))
            #expect(throws: BlinkyError.busy) { try View(editor, .cells(columns: 20, rows: 4)) }
            _ = try view.frame()
            let finder = try Finder(editor)
            #expect(throws: BlinkyError.busy) { try Finder(editor) }
            finder.finish()
        }
        // Both are free again, without closing anything.
        _ = try View(editor, .cells(columns: 20, rows: 4))
        _ = try Finder(editor)
    }

    @Test func manyAreForgotten() throws {
        for _ in 0..<200 {
            let (document, editor) = try written("one")
            _ = try View(editor, .cells(columns: 20, rows: 4)).frame()
            _ = try document.snapshot()
        }
    }

    #if os(macOS) || os(Linux)
    @Test func whoMeasuresMayNotUseTheEditor() async {
        await #expect(processExitsWith: .failure) {
            let (_, editor) = try written("one")
            let view = try View(editor, .cells(columns: 20, rows: 4)) { _, _ in
                Double(editor.selection.cursor + 1)
            }
            _ = try view.frame()
        }
    }

    @Test func twoThreadsAtOnceStopTheProgram() async {
        await #expect(processExitsWith: .failure) {
            let document = Smuggled(value: try Document("one"))
            await withTaskGroup { group in
                for _ in 0..<2 {
                    group.addTask {
                        document.value.withUnsafePointer { _ in
                            for _ in 0..<1_000_000_000 { _ = document.value }
                        }
                        for _ in 0..<1_000_000 { _ = document.value.count }
                    }
                }
            }
        }
    }

    @Test func aFailureIsToldFirst() async {
        let result = await #expect(processExitsWith: .failure, observing: [\.standardErrorContent]) {
            onFailure { FileHandle.standardError.write(Data("told: \($0.condition)\n".utf8)) }
            // No document at all, which the core never gets from this module.
            _ = blk_document_changes(nil, nil, 0)
        }
        let told = String(decoding: result?.standardErrorContent ?? [], as: UTF8.self)
        #expect(told.contains("told: "))
    }
    #endif
}

import Blinky
import CBlinky
import CBlinkyVim
import Foundation
import Testing

/// What has no class is there in C, over the objects of `Blinky`.
@Suite struct RawTests {
    /// The compiler reads the header, and the library says how it was compiled.
    @Test func theLayoutIsTheOneOfTheLibrary() throws {
        var bytes = [CChar](repeating: 0, count: Int(blk_layout_json(nil, 0)) + 1)
        _ = blk_layout_json(&bytes, UInt64(bytes.count))
        let layout = try #require(try JSONSerialization.jsonObject(
            with: Data(bytes.dropLast().map { UInt8(bitPattern: $0) })) as? [String: Any])
        let structs = try #require(layout["structs"] as? [String: [String: Any]])
        let sizes = [
            "blk_editor_command": MemoryLayout<blk_editor_command>.size,
            "blk_editor_settings": MemoryLayout<blk_editor_settings>.size,
            "blk_view_settings": MemoryLayout<blk_view_settings>.size,
            "blk_decoration_options": MemoryLayout<blk_decoration_options>.size,
            "blk_document_info": MemoryLayout<blk_document_info>.size,
            "blk_frame": MemoryLayout<blk_frame>.size,
            "blk_frame_row": MemoryLayout<blk_frame_row>.size,
        ]
        for (name, size) in sizes { #expect(structs[name]?["size"] as? Int == size, "\(name)") }
    }

    @Test func eachCommandIsOneOfTheHeader() {
        #expect(Do.allCases.map { Int($0.rawValue) } == Array(0..<Do.allCases.count))
        #expect(Do.moveTo.rawValue == BLK_DO_MOVE_TO && Do.case.rawValue == BLK_DO_CASE)
    }

    @Test func theCoreIsReached() throws {
        let document = try Document("one\ntwo")
        let lines = document.withUnsafePointer { blk_text_end(blk_document_text($0)).line + 1 }
        #expect(lines == 2)
    }

    /// A module goes over the objects of `Blinky`, and ends before them.
    @Test func vimWorksOverAnEditor() throws {
        let (document, editor) = try written("one two three")
        let editorRaw = editor.withUnsafePointer { $0 }
        try document.withUnsafePointer { documentRaw in
            var options = blk_vim_options()
            options.size = UInt32(MemoryLayout<blk_vim_options>.size)
            options.allocator = blk_bridge_allocator
            var vim: OpaquePointer?
            try #require(blk_vim_create(&options, &vim) == BLK_OK)
            defer { blk_vim_destroy(vim) }
            var window: UInt32 = 0
            try #require(blk_vim_window_open(vim, documentRaw, editorRaw, nil, &window) == BLK_OK)
            let keys = Array("wdw".utf8)
            let result = keys.withUnsafeBufferPointer {
                blk_vim_keys(vim, window, blk_piece(text: $0.baseAddress, text_bytes: UInt64($0.count)),
                    0, 0)
            }
            #expect(result == BLK_OK)
            #expect(blk_vim_window_close(vim, window) == BLK_OK)
        }
        #expect(document.text == "one three")
    }
}

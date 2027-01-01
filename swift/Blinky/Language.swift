internal import CBlinky

/// One of the 95 languages that there are, or none of them.
public struct Language: Equatable, Hashable, Sendable {
    let index: UInt32

    /// A text without a language: no colours, and no bracket that brings the other one.
    public static let plain = Language(index: BLK_LANGUAGE_UNKNOWN)

    init(index: UInt32) { self.index = index }

    /// By its id, as `cpp`, one of its other names, as `C++`, or its type, as `text/css`. `nil` if
    /// there is none.
    public init?(_ name: String) {
        _ = Program.writesFailures
        var name = name
        index = name.withUTF8 { blk_bridge_language_find(blk_piece($0)) }
        if index == BLK_LANGUAGE_UNKNOWN { return nil }
    }

    /// The language of a file, by its name, and then by its first line, as `#!/bin/sh`. `nil` if
    /// nobody knows.
    public init?(file path: String, text: String = "") {
        var path = path
        var line = String(text.prefix { !$0.isNewline })
        _ = Program.writesFailures
        index = path.withUTF8 { path in
            line.withUTF8 { blk_bridge_language_of_file(blk_piece(path), blk_piece($0)) }
        }
        if index == BLK_LANGUAGE_UNKNOWN { return nil }
    }

    /// Its id, as `swift`, or `plaintext` if there is none.
    public var name: String { String(blk_bridge_language_name(index)) }
}

extension Language: CustomStringConvertible {
    public var description: String { name }
}

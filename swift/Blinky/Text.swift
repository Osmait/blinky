internal import CBlinky

/// A place, counted in every way.
public struct Place: Equatable, Hashable, Sendable {
    public var byte: Int
    /// From zero.
    public var line: Int
    /// Characters of Unicode before it, each one a `Unicode.Scalar`.
    public var scalars: Int
    /// Units of UTF-16 before it, as `NSRange` and `NSString` count.
    public var utf16: Int

    init(_ place: blk_place) {
        byte = Int(place.byte)
        line = Int(place.line)
        scalars = Int(place.point)
        utf16 = Int(place.unit)
    }
}

/// What a column counts.
public enum Encoding: Sendable {
    case utf8
    /// The one of `NSString` and of Monaco, and the usual one of a language server.
    case utf16
    case utf32

    var number: UInt32 {
        switch self {
        case .utf8: BLK_ENCODING_UTF8
        case .utf16: BLK_ENCODING_UTF16
        case .utf32: BLK_ENCODING_UTF32
        }
    }
}

/// A line and a column, both from zero.
public struct Position: Equatable, Hashable, Sendable {
    public var line: Int
    public var column: Int

    public init(line: Int, column: Int) {
        self.line = line
        self.column = column
    }
}

/// What a search does with letters and words.
public struct SearchOptions: OptionSet, Sendable {
    public let rawValue: UInt32
    public init(rawValue: UInt32) { self.rawValue = rawValue }

    public static let ignoringCase = SearchOptions(rawValue: BLK_BRIDGE_SEARCH_IGNORES_CASE)
    public static let wholeWords = SearchOptions(rawValue: BLK_BRIDGE_SEARCH_WHOLE_WORDS)
}

/// A text of the core, while nobody changes it. It does not leave the function that has it.
struct Reading {
    let whole: blk_bridge_text
    var raw: OpaquePointer { whole.text }

    init(_ whole: blk_bridge_text) { self.whole = whole }

    var end: Place { Place(blk_text_end(raw)) }

    func place(_ byte: Int) throws(BlinkyError) -> Place {
        var place = blk_place()
        try check(blk_text_place(raw, number(byte), &place))
        return Place(place)
    }

    func line(_ line: Int) -> Range<Int>? {
        var (start, end): (UInt64, UInt64) = (0, 0)
        guard let line = UInt64(exactly: line), blk_text_line(raw, line, &start, &end) == BLK_OK
        else { return nil }
        return Int(start)..<Int(end)
    }

    func string(_ range: Range<Int>) throws(BlinkyError) -> String {
        let start: UInt64 = try number(range.lowerBound)
        let end: UInt64 = try number(range.upperBound)
        // Nothing is reserved for a range that is not there.
        _ = try place(range.lowerBound)
        _ = try place(range.upperBound)
        return String(unsafeUninitializedCapacity: range.count) { room in
            guard let to = room.baseAddress, range.count > 0 else { return 0 }
            withUnsafePointer(to: whole) { blk_bridge_text_copy($0, blk_range(start: start, end: end), to) }
            return range.count
        }
    }

    func position(_ byte: Int, _ encoding: Encoding) throws(BlinkyError) -> Position {
        var position = blk_position()
        try check(blk_text_position_of(raw, number(byte), encoding.number, &position))
        return Position(line: Int(position.line), column: Int(position.column))
    }

    func byte(_ position: Position, _ encoding: Encoding) throws(BlinkyError) -> Int {
        let wanted = blk_position(line: try number(position.line), column: try number(position.column))
        var byte: UInt64 = 0
        try check(blk_text_position_find(raw, wanted, encoding.number, &byte))
        return Int(byte)
    }

    func search(_ pattern: String, _ options: SearchOptions) throws(BlinkyError) -> [Range<Int>] {
        var pattern = pattern
        var whole = whole
        let found: [blk_range] = try collected { found in
            pattern.withUTF8 { blk_bridge_text_search(&whole, blk_piece($0), options.rawValue, found) }
        }
        return found.map(Range.init)
    }

    func file(newline: UInt32, hasMark: Bool) throws(BlinkyError) -> [UInt8] {
        var whole = whole
        return try collected { blk_bridge_text_save(&whole, newline, hasMark, $0) }
    }
}

extension blk_piece {
    /// It is only valid while the letters are.
    init(_ letters: UnsafeBufferPointer<UInt8>) {
        self.init(text: letters.baseAddress, text_bytes: UInt64(letters.count))
    }
}

extension String {
    init(_ piece: blk_piece) {
        self.init(decoding: UnsafeBufferPointer(start: piece.text, count: Int(piece.text_bytes)),
            as: UTF8.self)
    }
}

extension Range<Int> {
    init(_ range: blk_range) { self = Int(range.start)..<Int(range.end) }
}

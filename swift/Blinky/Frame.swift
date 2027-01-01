internal import CBlinky

/// What the core gave, copied: it only lives there until the next frame.
final class FrameStorage: Sendable {
    let rows: [blk_frame_row]
    let text: [UInt8]
    let pieces: [blk_row_piece]
    let pieceNames: [Int]
    let names: [String]
    let looks: [UInt32]
    let marks: [blk_row_decoration]
    let selections: [blk_frame_selection]
    let cursors: [blk_frame_cursor]
    let stamps: [UInt64]
    let scrollTop: Int
    let scrollLeft: Int
    let isLate: Bool
    let units: Double

    /// Of the last frame of a view, and the colours of its document.
    init(_ raw: blk_frame, of view: OpaquePointer, in document: OpaquePointer, units: Double) {
        func copy<One>(_ first: UnsafePointer<One>?, _ count: UInt32) -> [One] {
            Array(UnsafeBufferPointer(start: count == 0 ? nil : first, count: Int(count)))
        }
        rows = copy(raw.rows, raw.rows_count)
        text = copy(raw.text, raw.text_bytes)
        pieces = copy(raw.pieces, raw.pieces_count)
        looks = copy(raw.looks, raw.looks_count)
        marks = copy(raw.decorations, raw.decorations_count)
        selections = copy(raw.selections, raw.selections_count)
        cursors = copy(raw.cursors, raw.cursors_count)
        stamps = (0..<Int(raw.rows_count)).map { blk_bridge_row_stamp(view, raw.rows + $0) }
        // Most of the pieces have one of a few colours, and each name is made once.
        var (known, names): ([UInt32: Int], [String]) = ([:], [])
        pieceNames = pieces.map { piece in
            if let name = known[piece.token] { return name }
            let name = blk_bridge_document_colour(document, piece.token)
            known[piece.token] = names.count
            names.append(String(name))
            return names.count - 1
        }
        self.names = names
        scrollTop = Int(raw.scroll_top)
        scrollLeft = Int(raw.scroll_left)
        isLate = raw.is_late != 0
        self.units = units
    }
}

/// What is on the screen, row by row. It is a value that any thread may paint.
public struct Frame: Sendable {
    let storage: FrameStorage

    init(_ storage: FrameStorage) { self.storage = storage }

    /// From the top of the screen to the bottom.
    public var rows: [Row] { storage.rows.indices.map { Row(storage: storage, index: $0) } }

    /// Some colours are not the right ones yet. The next frames go on with them.
    public var isLate: Bool { storage.isLate }

    /// How far the screen is to the right.
    public var scrollLeft: Int { storage.scrollLeft }

    /// Where the cursors that are on the screen are. The main one is not always the first one.
    public var cursors: [Cursor] {
        storage.cursors.map {
            Cursor(row: Row(storage: storage, index: Int($0.row)), byte: Int($0.at),
                isMain: $0.selection == 0)
        }
    }
}

/// A cursor in a row of a frame.
public struct Cursor: Sendable {
    public let row: Row
    /// Of the text of the row, before which it is.
    public let byte: Int
    public let isMain: Bool
}

/// Some letters of a row that are painted in one way.
public struct Piece: Equatable, Sendable {
    public let text: String
    /// Where they are, in bytes of the text of the row.
    public let range: Range<Int>
    /// What they are, as `keyword.swift`, or an empty text. A theme looks for the longest start of it
    /// that it knows: `keyword.swift`, and then `keyword`.
    public let colour: String
    /// The ones of each ``Mark`` that paints letters.
    public let looks: [UInt32]
    /// If it is a bracket, how many pairs are around it, from zero, and then again after
    /// ``Look/bracketLevels``.
    public let bracketLevel: Int?
    /// It is a bracket without the other one.
    public let isBracketAlone: Bool
}

/// A letter as a person sees it, with all that is joined to it.
public struct Letter: Equatable, Sendable {
    public let range: Range<Int>
    /// From the start of the text of the row.
    public let left: Double
    public let right: Double
}

/// What goes behind some letters of a row.
public struct RowMark: Equatable, Sendable {
    public let range: Range<Int>
    /// The one of a ``Mark``, ``Look/bracketMatch``, ``Look/found`` or ``Look/foundCurrent``.
    public let look: UInt32
}

/// What is selected in a row.
public struct RowSelection: Equatable, Sendable {
    public let range: Range<Int>
    /// It goes on in the next row, so an app paints the line break too.
    public let goesOn: Bool
}

/// A row of a frame. Its places are bytes of its own ``text``.
public struct Row: Sendable {
    let storage: FrameStorage
    let index: Int

    private var raw: blk_frame_row { storage.rows[index] }

    /// The part of a list that is of this row.
    private func part<One>(_ all: [One], _ first: UInt32, _ count: UInt32) -> ArraySlice<One> {
        all[Int(first)..<Int(first) + Int(count)]
    }

    private func letters(_ range: Range<Int>) -> String {
        let start = Int(raw.text)
        return String(decoding: storage.text[start + range.lowerBound..<start + range.upperBound],
            as: UTF8.self)
    }

    /// Its letters.
    public var text: String { letters(0..<count) }

    /// Bytes of its text.
    public var count: Int { Int(raw.bytes) }

    /// The line where it is, from zero.
    public var line: Int { Int(raw.line) }

    /// It is where its line starts, which is where its number goes.
    public var isFirstOfLine: Bool { raw.row_in_line == 0 }

    /// From the top of the screen. The first one may start above it.
    public var y: Int { Int(raw.top) - storage.scrollTop }

    public var height: Int { Int(raw.height) }

    /// Of its letters.
    public var width: Double { Double(raw.width) / storage.units }

    /// The same number is a row that is painted as before, so an app keeps what it painted. No other
    /// view has it.
    public var stamp: UInt64 { storage.stamps[index] }

    /// All its letters, from the first one to the last one.
    public var pieces: [Piece] {
        let first = Int(raw.pieces)
        return (first..<first + Int(raw.pieces_count)).map { at in
            let piece = storage.pieces[at]
            let looks = part(storage.looks, piece.looks, piece.looks_count)
            let levels = BLK_BRIDGE_LOOK_BRACKET_FIRST
                ..< BLK_BRIDGE_LOOK_BRACKET_FIRST + BLK_BRIDGE_LOOK_BRACKETS
            let level = looks.first { levels.contains($0) }
            let range = Range(piece.range)
            return Piece(text: letters(range), range: range,
                colour: storage.names[storage.pieceNames[at]],
                looks: looks.filter { $0 < BLK_BRIDGE_LOOK_BRACKET_MATCH },
                bracketLevel: level.map { Int($0 - levels.lowerBound) },
                isBracketAlone: looks.contains(BLK_BRIDGE_LOOK_BRACKET_ALONE))
        }
    }

    /// What goes behind its letters. The first ones are painted first.
    public var marks: [RowMark] {
        part(storage.marks, raw.decorations, raw.decorations_count).compactMap { mark in
            let isSeen = mark.row_flags & BLK_ROW_IS_HIDDEN == 0
                && mark.decoration.paint & ~BLK_PAINT_TEXT != 0
            return isSeen ? RowMark(range: Range(mark.range), look: mark.decoration.look) : nil
        }
    }

    public var selections: [RowSelection] {
        storage.selections.compactMap { one in
            Int(one.row) != index ? nil
                : RowSelection(range: Range(one.range), goesOn: one.row_flags & BLK_ROW_ENDS == 0)
        }
    }
}

extension Range<Int> {
    init(_ range: blk_row_range) { self = Int(range.start)..<Int(range.end) }
}

internal import CBlinky

/// Where ``View/reveal(_:_:)`` leaves what it shows.
public enum Reveal: Sendable {
    /// The screen moves as little as it can.
    case nearest
    case center
    /// In the middle, if it was not on the screen.
    case centerIfOutside
    case top
    case bottom
}

/// What is under a point of the screen, for the commands of the mouse (``Command/at(_:)``).
public struct Hit: Equatable, Sendable {
    /// The closest byte of the text.
    public let place: Int
    public let line: Int
    /// It is after the last letter of its row.
    public let isPastRow: Bool
    /// It is below the last row.
    public let isPastEnd: Bool
    let aside: UInt32
    let visible: UInt32
}

/// A place of the text in the screen, from its top left corner. It may be outside of it.
public struct Spot: Equatable, Sendable {
    public let x: Int
    public let y: Int
    public let height: Int
}

/// How much there is, and what part of it is on the screen.
public struct Extent: Equatable, Sendable {
    public let width: Int
    /// Until ``Editor/rest()`` ends, it is a guess for the lines that nobody saw.
    public let height: Int
    public let scrollLeft: Int
    public let scrollTop: Int
    /// Whole rows that fit in the screen.
    public let rowsSeen: Int
}

/// What the core is given to measure letters. The view keeps it.
private final class Measure {
    let width: (String, Font) -> Double
    var units: UInt32

    init(_ width: @escaping (String, Font) -> Double, _ units: UInt32) {
        self.width = width
        self.units = units
    }

    func measure(_ letters: UnsafeMutableBufferPointer<blk_letter_width>) {
        for at in letters.indices {
            let bytes = min(Int(letters[at].text_bytes), MemoryLayout.size(ofValue: letters[at].text))
            let text = withUnsafeBytes(of: letters[at].text) {
                // A longer one has only its first bytes, which may end inside of a `Unicode.Scalar`.
                String(decoding: $0.prefix(bytes), as: UTF8.self)
            }
            letters[at].width = Look.units(width(text, Font(letters[at].font)), units)
        }
    }
}

/// The rows of an editor that are on the screen. It draws nothing: ``frame()`` says what goes in each
/// one.
///
/// It keeps its editor, and an editor has one at most.
public final class View {
    private let raw: OpaquePointer
    /// The one that it shows.
    public let editor: Editor
    /// How large the screen and the letters are.
    public private(set) var look: Look
    private let measure: Measure?

    /// Where all the letters are as wide as each other, or twice, as in a terminal.
    /// ``BlinkyError/busy`` if the editor has a view.
    public convenience init(_ editor: Editor, _ look: Look) throws(BlinkyError) {
        try self.init(editor, look, measure: nil)
    }

    /// With the width of each letter, for any font. `measure` is asked once for each one, which may be
    /// several `Character` that are painted as one, and answers how wide it is as ``Look`` counts.
    ///
    /// It may not use the document, the editor nor the view, which stops the program. The view keeps
    /// it, so it does not keep the view.
    public convenience init(
        _ editor: Editor, _ look: Look, measure: @escaping (String, Font) -> Double
    ) throws(BlinkyError) {
        try self.init(editor, look, measure: Measure(measure, look.raw.units))
    }

    private init(_ editor: Editor, _ look: Look, measure: Measure?) throws(BlinkyError) {
        let context = measure.map { Unmanaged.passRetained($0) }
        var options = blk_bridge_view_options()
        if let context {
            options.context = context.toOpaque()
            options.measure = { context, letters, count in
                guard let context else { return false }
                Unmanaged<Measure>.fromOpaque(context).takeUnretainedValue()
                    .measure(UnsafeMutableBufferPointer(start: letters, count: Int(count)))
                return true
            }
            options.forget = { context in
                if let context { Unmanaged<Measure>.fromOpaque(context).release() }
            }
        }
        var view: OpaquePointer?
        let result = editor.use { owner in
            Swift.withUnsafePointer(to: look.settings) { settings in
                options.settings = settings
                return blk_bridge_view_open(owner, &options, &view)
            }
        }
        guard result == BLK_OK, let view else {
            context?.release()
            throw BlinkyError(result)
        }
        raw = view
        self.editor = editor
        self.look = look
        self.measure = measure
    }

    deinit { blk_bridge_view_leave(raw) }

    private func use<Answer, Failure: Error>(
        _ body: (OpaquePointer) throws(Failure) -> Answer
    ) throws(Failure) -> Answer {
        defer { withExtendedLifetime(self) {} }
        return try editor.use { _ throws(Failure) in try body(raw) }
    }

    // Frames --------------------------------------------------------------------------------------

    /// What is on the screen now. It is a value, and stays as it is whatever comes later.
    public func frame() throws(BlinkyError) -> Frame {
        try use { raw throws(BlinkyError) in
            var frame: UnsafePointer<blk_frame>?
            try check(blk_bridge_view_frame(raw, &frame))
            guard let frame else { throw .outOfMemory }
            return Frame(FrameStorage(frame.pointee, of: raw, in: editor.document.raw,
                units: Double(look.raw.units)))
        }
    }

    /// Where each letter of a row is, for what is painted by hand or in a terminal: a tab is as wide as
    /// it has to be. The row is of a frame of this view, and its letters are still on the screen: if
    /// not, it is ``BlinkyError/stale``.
    public func letters(of row: Row) throws(BlinkyError) -> [Letter] {
        let units = Double(look.raw.units)
        let letters: [blk_row_letter] = try use { raw throws(BlinkyError) in
            try collected { blk_bridge_row_letters(raw, row.stamp, $0) }
        }
        return letters.map {
            Letter(range: Range($0.range), left: Double($0.left) / units,
                right: Double($0.right) / units)
        }
    }

    /// How far from the left of a row a cursor goes before one of its bytes, as the one of a
    /// ``Cursor``. The row, as in ``letters(of:)``.
    public func left(of byte: Int, in row: Row) throws(BlinkyError) -> Double {
        let wanted: UInt32 = try number(byte)
        let left = try use { raw throws(BlinkyError) in
            var left: UInt64 = 0
            try check(blk_bridge_row_left(raw, row.stamp, wanted, &left))
            return left
        }
        return Double(left) / Double(look.raw.units)
    }

    // The screen ----------------------------------------------------------------------------------

    /// Another size of the screen, or other letters.
    public func setLook(_ look: Look) throws(BlinkyError) {
        let isTheSameFont = look.isTheSameFont(as: self.look)
        try use { raw throws(BlinkyError) in
            var settings = look.settings
            measure?.units = look.raw.units
            if !isTheSameFont { blk_bridge_view_font_changed(raw) }
            let result = blk_bridge_view_settings_set(raw, &settings)
            if result != BLK_OK { measure?.units = self.look.raw.units }
            try check(result)
        }
        self.look = look
    }

    /// Asks for the width of each letter again.
    public func fontChanged() { use { raw in blk_bridge_view_font_changed(raw) } }

    public func extent() throws(BlinkyError) -> Extent {
        try use { raw throws(BlinkyError) in
            var info = blk_view_info()
            try check(blk_bridge_view_info(raw, &info))
            return Extent(width: Int(info.width), height: Int(info.height),
                scrollLeft: Int(info.scroll_left), scrollTop: Int(info.scroll_top),
                rowsSeen: Int(info.rows_seen))
        }
    }

    /// Moves the screen. Past the end is the end.
    public func scroll(to top: Int, left: Int = 0) throws(BlinkyError) {
        try use { raw throws(BlinkyError) in
            try check(blk_bridge_view_scroll(raw, UInt64(clamping: top), UInt64(clamping: left)))
        }
    }

    /// Moves it down so many pixels, or rows in a terminal, as the wheel of a mouse.
    public func scroll(by down: Int) throws(BlinkyError) {
        let extent = try extent()
        let last = max(0, extent.height - look.height)
        let (top, isTooFar) = extent.scrollTop.addingReportingOverflow(down)
        try scroll(to: isTooFar ? last : min(max(0, top), last), left: extent.scrollLeft)
    }

    /// Moves the screen until a part of the text is seen.
    public func reveal(_ range: Range<Int>, _ how: Reveal = .nearest) throws(BlinkyError) {
        let kind = switch how {
        case .nearest: BLK_REVEAL_NEAREST
        case .center: BLK_REVEAL_CENTER
        case .centerIfOutside: BLK_REVEAL_CENTER_OUTSIDE
        case .top: BLK_REVEAL_TOP
        case .bottom: BLK_REVEAL_BOTTOM
        }
        let (start, end): (UInt64, UInt64) =
            (try number(range.lowerBound), try number(range.upperBound))
        try use { raw throws(BlinkyError) in
            try check(blk_bridge_view_reveal(raw, start, end, kind))
        }
    }

    /// What is under a point, from the top left corner of the text on the screen.
    public func hit(x: Int, y: Int) throws(BlinkyError) -> Hit {
        try use { raw throws(BlinkyError) in
            var hit = blk_view_hit()
            try check(blk_bridge_view_hit(raw, Int32(clamping: x), Int32(clamping: y), &hit))
            return Hit(place: Int(hit.place), line: Int(hit.line), isPastRow: hit.is_past_row != 0,
                isPastEnd: hit.is_past_end != 0, aside: hit.aside, visible: hit.visible)
        }
    }

    /// Where a byte of the text is.
    public func spot(of byte: Int) throws(BlinkyError) -> Spot {
        let wanted: UInt64 = try number(byte)
        let extent = try extent()
        return try use { raw throws(BlinkyError) in
            var box = blk_view_box()
            try check(blk_bridge_view_box(raw, wanted, &box))
            return Spot(x: Int(box.left) - extent.scrollLeft, y: Int(box.top) - extent.scrollTop,
                height: Int(box.height))
        }
    }

    /// The `blk_view` of `CBlinky`, as ``Document/withUnsafePointer(_:)``.
    public func withUnsafePointer<Answer, Failure: Error>(
        _ body: (OpaquePointer) throws(Failure) -> Answer
    ) throws(Failure) -> Answer {
        try use { raw throws(Failure) in try body(blk_bridge_view_raw(raw)) }
    }
}

@available(*, unavailable)
extension View: Sendable {}

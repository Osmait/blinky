internal import CBlinky

/// The kind of letters that something is painted with.
public enum Font: Sendable {
    case normal
    case bold
    case italic
    case boldItalic

    init(_ number: UInt32) {
        switch number {
        case BLK_FONT_BOLD: self = .bold
        case BLK_FONT_ITALIC: self = .italic
        case BLK_FONT_BOLD_ITALIC: self = .boldItalic
        default: self = .normal
        }
    }
}

/// Where a line that does not fit goes on.
public enum Wrap: Equatable, Sendable {
    /// In the same row: the screen moves sideways.
    case off
    /// In the next one.
    case width
    /// The same, at a column, or before it if it does not fit.
    case column(Int)
}

/// How large the screen and the letters are.
public struct Look: Sendable {
    /// It never has a pointer of the app: nothing here sets one.
    nonisolated(unsafe) var raw: blk_view_settings

    /// A terminal: a letter takes one cell, or two if it is wide, and all is counted in cells.
    public static func cells(columns: Int, rows: Int) -> Look {
        Look(blk_bridge_look(1, 0), width: columns, height: rows)
    }

    /// A window: points or pixels, and the width of a letter of a font where all have the same one.
    /// With another font, ``View`` also takes what measures each letter.
    public static func pixels(width: Int, height: Int, rowHeight: Int, letterWidth: Double) -> Look {
        // Nothing is as wide as nothing: zero would be the cells of a terminal.
        let letterWidth = letterWidth > 0 ? letterWidth : .leastNormalMagnitude
        return Look(blk_bridge_look(UInt32(clamping: rowHeight), letterWidth), width: width,
            height: height)
    }

    private init(_ raw: blk_view_settings, width: Int, height: Int) {
        self.raw = raw
        self.width = width
        self.height = height
    }

    /// What the core is told. Where a line goes on depends on the size of the screen.
    var settings: blk_view_settings {
        var settings = raw
        switch wrap {
        case .off: settings.wrap = BLK_WRAP_OFF
        case .width: blk_bridge_look_wrap(&settings, 0)
        case .column(let column): blk_bridge_look_wrap(&settings, UInt32(clamping: column))
        }
        return settings
    }

    /// What is not a number is nothing.
    static func units(_ width: Double, _ units: UInt32) -> UInt32 {
        // `rounded` would need the library of numbers of C, which a program of Linux may not have.
        let wanted = width * Double(units) + 0.5
        return wanted > 0 ? UInt32(min(wanted, 1e9)) : 0
    }

    /// Of the screen.
    public var width: Int {
        get { Int(raw.width) }
        set { raw.width = min(max(1, UInt32(clamping: newValue)), 65_535) }
    }

    public var height: Int {
        get { Int(raw.height) }
        set { raw.height = max(1, UInt32(clamping: newValue)) }
    }

    public var wrap = Wrap.off {
        didSet { if case .column(let column) = wrap, column < 1 { wrap = .column(1) } }
    }

    /// Rows that are kept between the cursor and the ends of the screen.
    public var rowsAround: Int {
        get { Int(raw.rows_around) }
        set { raw.rows_around = UInt32(clamping: newValue) }
    }

    /// Whether the last line can go up to the top of the screen, as in Monaco. Without it, the screen
    /// ends where the text does.
    public var scrollsPastEnd: Bool {
        get { raw.flags & BLK_VIEW_PAST_LAST_LINE != 0 }
        set {
            let others = raw.flags & ~BLK_VIEW_PAST_LAST_LINE
            raw.flags = newValue ? others | BLK_VIEW_PAST_LAST_LINE : others
        }
    }

    /// The look of the two brackets of the pair of the cursor, in ``Row/marks``. The ones of the app are
    /// below it.
    public static let bracketMatch: UInt32 = BLK_BRIDGE_LOOK_BRACKET_MATCH
    /// The look of what a ``Finder`` found.
    public static let found: UInt32 = BLK_BRIDGE_LOOK_FOUND
    /// And of the one where the cursor is.
    public static let foundCurrent: UInt32 = BLK_BRIDGE_LOOK_FOUND_CURRENT
    /// How many levels of brackets have a colour of their own. After them it starts again.
    public static let bracketLevels = Int(BLK_BRIDGE_LOOK_BRACKETS)

    func isTheSameFont(as other: Look) -> Bool {
        raw.units == other.raw.units && raw.narrow == other.raw.narrow && raw.wide == other.raw.wide
    }
}

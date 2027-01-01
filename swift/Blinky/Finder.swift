internal import CBlinky

/// How a ``Finder`` looks for a text.
public struct FinderOptions: OptionSet, Sendable {
    public let rawValue: UInt32
    public init(rawValue: UInt32) { self.rawValue = rawValue }

    /// The text is a pattern of JavaScript.
    public static let regex = FinderOptions(rawValue: BLK_FINDING_REGEX)
    public static let wholeWords = FinderOptions(rawValue: BLK_FINDING_WHOLE_WORD)
    public static let matchingCase = FinderOptions(rawValue: BLK_FINDING_MATCHING_CASE)
    /// What is written has the case of what it replaces.
    public static let keepingCase = FinderOptions(rawValue: BLK_FINDING_KEEPING_CASE)
    /// Of each search, the cursor goes to the first match.
    public static let moving = FinderOptions(rawValue: BLK_FINDING_MOVING)
}

/// Finds and replaces in an editor, as the box of Monaco. It goes on with what somebody writes, and its
/// matches are in the frames of the view with ``Look/found`` and ``Look/foundCurrent``.
///
/// An editor has one at most, and the matches go away with it.
public final class Finder {
    /// The one that it searches in.
    public let editor: Editor

    /// ``BlinkyError/busy`` if the editor has one.
    public init(_ editor: Editor) throws(BlinkyError) {
        if editor.isFinding { throw .busy }
        editor.isFinding = true
        self.editor = editor
    }

    deinit {
        editor.use { raw in blk_bridge_find_end(raw) }
        editor.isFinding = false
    }

    private func use<Answer, Failure: Error>(
        _ body: (OpaquePointer) throws(Failure) -> Answer
    ) throws(Failure) -> Answer {
        defer { withExtendedLifetime(self) {} }
        return try editor.use(body)
    }

    /// Looks for another text, and `instead` is what ``replace()`` writes. ``Editor/rest()`` goes on
    /// with it, and so does ``finish()``. After the last match comes the first one.
    public func search(
        _ text: String, instead: String = "", _ options: FinderOptions = []
    ) throws(BlinkyError) {
        let flags = options.rawValue | BLK_FINDING_LOOPING
        var (text, instead) = (text, instead)
        let result = use { raw in
            text.withUTF8 { text in
                instead.withUTF8 { blk_bridge_find_ask(raw, flags, blk_piece(text), blk_piece($0)) }
            }
        }
        try check(result)
    }

    /// Searches until the end.
    public func finish() {
        use { raw in
            var state = blk_finding_state.sized
            _ = blk_bridge_find_state(raw, &state)
        }
    }

    private var state: blk_finding_state {
        use { raw in
            // All zeros until something is searched.
            var state = blk_finding_state.sized
            _ = blk_bridge_find_now(raw, &state)
            return state
        }
    }

    /// The matches that there are, as far as it searched.
    public var count: Int { Int(state.count) }

    /// Which one the cursor is in, from zero, or the last one before it.
    public var current: Int? { state.at == 0 ? nil : Int(state.at) - 1 }

    /// There is more to search.
    public var isSearching: Bool { state.flags & BLK_FINDING_IS_BUSY != 0 }

    /// The pattern of a ``FinderOptions/regex`` is not right, as most of the time while somebody
    /// writes it.
    public var isPatternWrong: Bool { state.pattern != BLK_PATTERN_GOOD }

    /// Where a match is now, by its number from zero.
    public func match(_ index: Int) -> Range<Int>? {
        guard let index = UInt32(exactly: index) else { return nil }
        return use { raw in
            var match = blk_range()
            return blk_bridge_find_match(raw, index, &match) == BLK_OK ? Range(match) : nil
        }
    }

    /// Each one ends the search first, and is done when it returns.
    private func run(_ command: UInt32, _ index: UInt32 = 0) throws(BlinkyError) -> Bool {
        try use { raw throws(BlinkyError) in try done(blk_bridge_find_do(raw, command, index)) }
    }

    @discardableResult
    public func next() throws(BlinkyError) -> Bool { try run(BLK_FINDING_NEXT) }

    @discardableResult
    public func previous() throws(BlinkyError) -> Bool { try run(BLK_FINDING_PREVIOUS) }

    @discardableResult
    public func go(to index: Int) throws(BlinkyError) -> Bool {
        try run(BLK_FINDING_GO, number(index))
    }

    /// Replaces the match of the cursor and goes to the next one, or only goes if it is in none.
    @discardableResult
    public func replace() throws(BlinkyError) -> Bool { try run(BLK_FINDING_REPLACE) }

    /// All of them, in one step of undo. If it fails, none was.
    @discardableResult
    public func replaceAll() throws(BlinkyError) -> Bool { try run(BLK_FINDING_REPLACE_ALL) }

    /// Leaves a cursor in each match.
    @discardableResult
    public func selectAll() throws(BlinkyError) -> Bool { try run(BLK_FINDING_SELECT_ALL) }
}

@available(*, unavailable)
extension Finder: Sendable {}

extension blk_finding_state {
    fileprivate static var sized: blk_finding_state {
        var state = blk_finding_state()
        state.size = UInt32(MemoryLayout<blk_finding_state>.size)
        return state
    }
}

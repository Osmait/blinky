internal import CBlinky

/// How much a document may have. All of it is reserved when it is made, and only what is used takes
/// memory of the computer. Zero is the usual one.
public struct Limits: Sendable {
    /// The cursors that an editor may have, up to 100,000: 10,000. Each one takes some 2 KiB.
    public var cursors = 0
    /// The ``Mark``s that there may be, of 56 bytes: 10,000.
    public var marks = 0
    /// The lines that one command may change, if they will be many more than there are now.
    public var lines = 0
    /// The bytes that can be written, with their undo, before it asks for more memory: a quarter of
    /// the text, or 1 MiB. It grows by itself.
    public var room = 0

    public init(cursors: Int = 0, marks: Int = 0, lines: Int = 0, room: Int = 0) {
        self.cursors = cursors
        self.marks = marks
        self.lines = lines
        self.room = room
    }
}

/// How lines end when the text is saved. Inside there is only `\n`.
public enum Newline: Sendable {
    case lf
    case crlf
}

/// One change: these bytes, for this text.
public struct Edit: Equatable, Sendable {
    public var range: Range<Int>
    public var text: String

    public init(_ range: Range<Int>, _ text: String) {
        self.range = range
        self.text = text
    }
}

/// What the last command changed, to tell it to somebody who has the text too, as a language server.
/// The places of each one are the ones of its own moment.
public struct Change: Equatable, Sendable {
    public let start: Place
    public let oldEnd: Place
    public let newEnd: Place
}

/// Something that is painted over a part of the text and follows it: an error, a match, a breakpoint.
public struct Mark: Equatable, Sendable {
    public var range: Range<Int>
    /// A number of the app, which says how it looks. It is below ``Look/bracketMatch``.
    public var look: UInt32
    /// It paints the letters, and comes in ``Piece/looks``. Without it, it goes behind them, and comes
    /// in ``Row/marks``.
    public var paintsLetters = false
    /// From one side to the other of each of its lines.
    public var takesWholeLines = false
    /// What is written at its ends goes inside.
    public var grows = false
    /// To remove them together, with ``Document/removeMarks(of:)``.
    public var owner: UInt32 = 0

    public init(_ range: Range<Int>, look: UInt32, paintsLetters: Bool = false,
        takesWholeLines: Bool = false, grows: Bool = false, owner: UInt32 = 0) {
        self.range = range
        self.look = look
        self.paintsLetters = paintsLetters
        self.takesWholeLines = takesWholeLines
        self.grows = grows
        self.owner = owner
    }

    /// Which one it is, of the document that gave it.
    public struct ID: Equatable, Hashable, Sendable {
        let index: UInt32
        let age: UInt32
    }
}

/// A text and its undo, with its colours, its brackets and its marks. All its places are bytes of
/// UTF-8, and ``place(_:)`` gives the ones of `NSString`.
///
/// Its memory goes with the last thing that uses it, so there is nothing to close. It is not
/// `Sendable`: what is made of a document stays with it in one actor, and a ``Snapshot`` goes to the
/// others.
public final class Document {
    let raw: OpaquePointer
    /// The bytes of its file were not UTF-8. What was not became U+FFFD, and is lost if it is saved.
    public let replacedInvalid: Bool

    /// A text, without a language if nobody says one.
    public convenience init(
        _ text: String, language: Language = .plain, limits: Limits = Limits()
    ) throws(BlinkyError) {
        var text = text
        var result: Result<OpaquePointer, BlinkyError> = .failure(.invalid)
        text.withUTF8 { result = Document.open($0, language, limits) }
        try self.init(result)
    }

    /// The bytes of a file, as the ones of `Data`. Its byte order mark and its line endings are kept
    /// for ``fileBytes()``.
    public convenience init(
        bytes: some Sequence<UInt8>, language: Language = .plain, limits: Limits = Limits()
    ) throws(BlinkyError) {
        // Without copying them, if they are together.
        let there = bytes.withContiguousStorageIfAvailable { Document.open($0, language, limits) }
        let result = there
            ?? Array(bytes).withUnsafeBufferPointer { Document.open($0, language, limits) }
        try self.init(result)
    }

    private init(_ opened: Result<OpaquePointer, BlinkyError>) throws(BlinkyError) {
        raw = try opened.get()
        replacedInvalid = blk_bridge_document_replaced_invalid(raw)
    }

    private static func open(
        _ bytes: UnsafeBufferPointer<UInt8>, _ language: Language, _ limits: Limits
    ) -> Result<OpaquePointer, BlinkyError> {
        _ = Program.writesFailures
        var wanted = blk_bridge_document_options()
        var document: OpaquePointer?
        do throws(BlinkyError) {
            wanted.text = blk_piece(text: bytes.baseAddress, text_bytes: UInt64(bytes.count))
            wanted.language = language.index
            wanted.counts = BLK_BRIDGE_COUNTS_BYTES
            // An actor goes from one thread to another.
            wanted.callers = BLK_BRIDGE_CALLERS_ONE_AT_A_TIME
            wanted.cursors_max = min(try number(limits.cursors), 100_000)
            wanted.marks_max = try number(limits.marks)
            wanted.lines_max = try number(limits.lines)
            wanted.room_bytes = try number(limits.room)
            try check(blk_bridge_document_open(&wanted, &document))
        } catch {
            return .failure(error)
        }
        guard let document else { return .failure(.outOfMemory) }
        return .success(document)
    }

    deinit { blk_bridge_document_leave(raw) }

    // One at a time -------------------------------------------------------------------------------

    /// It stops the program when two threads are in the same document, which only an app without the
    /// checks of Swift 6 can write, or when what measures letters uses the editor that asks it.
    private func enter() {
        if blk_bridge_enter(raw) != BLK_OK {
            fatalError("Blinky: a document is used while something else uses it: another thread, or "
                + "what measures its letters")
        }
    }

    /// All that is done with a document goes through here, also what an editor or a view does.
    func use<Answer, Failure: Error>(
        _ body: (OpaquePointer) throws(Failure) -> Answer
    ) throws(Failure) -> Answer {
        enter()
        defer { blk_bridge_exit(raw) }
        return try body(raw)
    }

    private func read<Answer, Failure: Error>(
        _ body: (Reading) throws(Failure) -> Answer
    ) throws(Failure) -> Answer {
        try use { raw throws(Failure) in
            try body(Reading(blk_bridge_document_text(raw)))
        }
    }

    private var info: blk_document_info {
        use { raw in blk_bridge_document_info(raw) }
    }

    // Reading -------------------------------------------------------------------------------------

    /// All of it, copied. For a long one, or for another thread, there is ``snapshot()``.
    public var text: String {
        read { text in (try? text.string(0..<text.end.byte)) ?? "" }
    }

    /// A part of it, copied.
    public func text(in range: Range<Int>) throws(BlinkyError) -> String {
        try read { text throws(BlinkyError) in try text.string(range) }
    }

    /// A line without its line break, copied. `nil` if there is no such line.
    public func line(_ line: Int) -> String? {
        read { text in text.line(line).flatMap { try? text.string($0) } }
    }

    /// The bytes of a line, without its line break.
    public func lineRange(_ line: Int) -> Range<Int>? {
        read { text in text.line(line) }
    }

    /// Bytes.
    public var count: Int { read { text in text.end.byte } }

    /// One at least.
    public var linesCount: Int { read { text in text.end.line + 1 } }

    public func place(_ byte: Int) throws(BlinkyError) -> Place {
        try read { text throws(BlinkyError) in try text.place(byte) }
    }

    public func position(of byte: Int, _ encoding: Encoding = .utf16) throws(BlinkyError) -> Position {
        try read { text throws(BlinkyError) in try text.position(byte, encoding) }
    }

    /// It always gives a place: the end of the line if the column is too long, and the end of the text
    /// if there is no such line.
    public func byte(of position: Position, _ encoding: Encoding = .utf16) throws(BlinkyError) -> Int {
        try read { text throws(BlinkyError) in try text.byte(position, encoding) }
    }

    /// Where a text is, from the start to the end.
    public func search(
        _ pattern: String, _ options: SearchOptions = []
    ) throws(BlinkyError) -> [Range<Int>] {
        try read { text throws(BlinkyError) in try text.search(pattern, options) }
    }

    /// The text as it is now, for another thread or for later.
    public func snapshot() throws(BlinkyError) -> Snapshot {
        try use { raw throws(BlinkyError) in
            var snapshot: OpaquePointer?
            try check(blk_bridge_snapshot_take(raw, &snapshot))
            guard let snapshot else { throw .outOfMemory }
            return Snapshot(snapshot)
        }
    }

    /// The bytes of its file, with the line endings and the byte order mark that it had.
    public func fileBytes() throws(BlinkyError) -> [UInt8] {
        let info = info
        return try read { text throws(BlinkyError) in
            try text.file(newline: info.newline, hasMark: info.has_mark != 0)
        }
    }

    /// It goes up with each change.
    public var version: UInt64 { info.version }

    /// The same number is the same text, also after undo. An app keeps the one of the file, to know if
    /// there is something to save.
    public var content: UInt32 { info.content }

    public var canUndo: Bool { info.can_undo != 0 }
    public var canRedo: Bool { info.can_redo != 0 }

    /// What the last command, undo or redo changed.
    public var changes: [Change] {
        use { raw in
            let changes: [blk_change]? = try? collected { blk_bridge_document_changes(raw, $0) }
            return (changes ?? []).map {
                Change(start: Place($0.start), oldEnd: Place($0.end_old), newEnd: Place($0.end_new))
            }
        }
    }

    // Changing ------------------------------------------------------------------------------------

    /// Another text for some bytes. Undo does not bring the cursors back: ``Editor/edit(_:)`` does.
    @discardableResult
    public func edit(_ range: Range<Int>, _ text: String) throws(BlinkyError) -> Bool {
        try edit([Edit(range, text)])
    }

    /// Several at once, in order and without two over the same bytes. All the places are the ones of
    /// before, and all of it is one step of undo.
    @discardableResult
    public func edit(_ edits: [Edit]) throws(BlinkyError) -> Bool {
        try Edit.given(edits) { edits, count throws(BlinkyError) in
            try use { raw throws(BlinkyError) in
                try done(blk_bridge_document_edit(raw, edits, count))
            }
        }
    }

    /// `false` if there is nothing to undo. ``Do/undo`` of an editor also brings its cursors back.
    @discardableResult
    public func undo() throws(BlinkyError) -> Bool {
        try use { raw throws(BlinkyError) in try done(blk_bridge_document_undo(raw, false)) }
    }

    @discardableResult
    public func redo() throws(BlinkyError) -> Bool {
        try use { raw throws(BlinkyError) in try done(blk_bridge_document_undo(raw, true)) }
    }

    /// How its lines end when it is saved. Another one can be undone.
    public var newline: Newline { info.newline == BLK_NEWLINE_CRLF ? .crlf : .lf }

    public func setNewline(_ newline: Newline) throws(BlinkyError) {
        let wanted = newline == .crlf ? BLK_NEWLINE_CRLF : BLK_NEWLINE_LF
        try use { raw throws(BlinkyError) in
            try check(blk_bridge_document_newline_set(raw, wanted))
        }
    }

    public var language: Language {
        use { raw in Language(index: blk_bridge_document_language(raw)) }
    }

    /// For the document and for all its editors.
    public func setLanguage(_ language: Language) throws(BlinkyError) {
        try use { raw throws(BlinkyError) in
            try check(blk_bridge_document_language_set(raw, language.index))
        }
    }

    // Marks ---------------------------------------------------------------------------------------

    /// Puts a mark, which the views of the document paint.
    @discardableResult
    public func mark(_ mark: Mark) throws(BlinkyError) -> Mark.ID {
        var options = blk_decoration_options()
        options.size = UInt32(MemoryLayout<blk_decoration_options>.size)
        options.marks = mark.grows ? BLK_MARK_END_AFTER : BLK_MARK_START_AFTER
        options.start = try number(mark.range.lowerBound)
        options.end = try number(mark.range.upperBound)
        options.decoration.look = mark.look
        options.decoration.owner = mark.owner
        options.decoration.paint = mark.paintsLetters ? BLK_PAINT_TEXT : BLK_PAINT_BACK
        options.decoration.flags = mark.takesWholeLines ? BLK_DECORATION_WHOLE_LINE : 0
        let wanted = options
        return try use { raw throws(BlinkyError) in
            var (options, added) = (wanted, blk_mark())
            try check(blk_bridge_mark_add(raw, &options, &added))
            return Mark.ID(index: added.index, age: added.age)
        }
    }

    /// Where it is now, or `nil` if it was removed.
    public func range(of mark: Mark.ID) -> Range<Int>? {
        use { raw in
            var found = blk_range()
            return blk_bridge_mark_get(raw, mark.raw, &found) == BLK_OK ? Range(found) : nil
        }
    }

    /// `false` if it was not there.
    @discardableResult
    public func remove(_ mark: Mark.ID) -> Bool {
        use { raw in blk_bridge_mark_remove(raw, mark.raw) == BLK_OK }
    }

    public func removeMarks(of owner: UInt32) {
        use { raw in blk_bridge_marks_clear(raw, owner) }
    }

    /// The `blk_document` of `CBlinky`, for what this class does not have. Whoever uses it does not
    /// destroy it, nor leaves in it something that lives longer, and does nothing else with the
    /// document meanwhile.
    public func withUnsafePointer<Answer, Failure: Error>(
        _ body: (OpaquePointer) throws(Failure) -> Answer
    ) throws(Failure) -> Answer {
        try use { raw throws(Failure) in try body(blk_bridge_document_raw(raw)) }
    }
}

@available(*, unavailable)
extension Document: Sendable {}

extension Mark.ID {
    var raw: blk_mark { blk_mark(index: index, age: age) }
}

extension Edit {
    /// All of them for the core, which has their letters until `body` returns.
    static func given<Answer>(
        _ edits: [Edit],
        _ body: (UnsafeMutablePointer<blk_edit>?, UInt32) throws(BlinkyError) -> Answer
    ) throws(BlinkyError) -> Answer {
        let count: UInt32 = try number(edits.count)
        var letters: [UInt8] = []
        var given: [blk_edit] = []
        for edit in edits {
            let bytes = letters.count
            letters.append(contentsOf: edit.text.utf8)
            var one = blk_edit()
            one.start = try number(edit.range.lowerBound)
            one.end = try number(edit.range.upperBound)
            one.text_bytes = UInt64(letters.count - bytes)
            given.append(one)
        }
        return try letters.withUnsafeBufferPointer { letters throws(BlinkyError) in
            var used = 0
            for at in given.indices {
                given[at].text = letters.baseAddress.map { $0 + used }
                used += Int(given[at].text_bytes)
            }
            return try given.withUnsafeMutableBufferPointer { given throws(BlinkyError) in
                try body(given.baseAddress, count)
            }
        }
    }
}

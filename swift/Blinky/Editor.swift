internal import CBlinky

/// What a cursor selects, from the place where it started to the one of the cursor. Both are the same
/// if there is nothing selected.
public struct Selection: Equatable, Hashable, Sendable {
    public var anchor: Int
    public var cursor: Int

    public init(anchor: Int, cursor: Int) {
        self.anchor = anchor
        self.cursor = cursor
    }

    /// Only a cursor.
    public init(at byte: Int) { self.init(anchor: byte, cursor: byte) }

    public var range: Range<Int> { min(anchor, cursor)..<max(anchor, cursor) }
    public var isEmpty: Bool { anchor == cursor }

    init(_ selection: blk_selection) {
        self.init(anchor: Int(selection.anchor), cursor: Int(selection.cursor))
    }
}

/// How an editor writes. What nobody says is as in Monaco.
public struct Settings: Sendable {
    /// It never has a pointer of the app: nothing here sets one.
    nonisolated(unsafe) var raw: blk_editor_settings

    /// Four spaces.
    public init() {
        raw = blk_editor_settings()
        raw.size = UInt32(MemoryLayout<blk_editor_settings>.size)
        raw.tab_size = 4
    }

    /// What the text already has, with four spaces if it has no indentation. A `Makefile` and a file of
    /// Go start with tabs.
    public init(of document: Document) {
        raw = document.use { blk_bridge_settings_of($0) }
    }

    private func has(_ flag: UInt32) -> Bool { raw.flags & flag != 0 }

    private mutating func set(_ flag: UInt32, _ isOn: Bool) {
        raw.flags = isOn ? raw.flags | flag : raw.flags & ~flag
    }

    /// The columns of a tab, which are also the ones of a level. All the editors of a document have the
    /// same one: the last that was given.
    public var tabSize: Int {
        get { Int(raw.tab_size) }
        set { raw.tab_size = max(1, UInt32(clamping: newValue)) }
    }

    /// Spaces or tabs, for the indentation.
    public var insertsSpaces: Bool {
        get { !has(BLK_SETTING_TABS) }
        set { set(BLK_SETTING_TABS, !newValue) }
    }

    /// The commands that edit do nothing.
    public var isReadOnly: Bool {
        get { has(BLK_SETTING_READ_ONLY) }
        set { set(BLK_SETTING_READ_ONLY, newValue) }
    }

    /// What is typed goes over what is there.
    public var overtypes: Bool {
        get { has(BLK_SETTING_OVERTYPE) }
        set { set(BLK_SETTING_OVERTYPE, newValue) }
    }

    /// A bracket or a quote brings the other one.
    public var closesPairs: Bool {
        get { raw.close_brackets != BLK_CLOSE_NEVER }
        set {
            let how = newValue ? BLK_CLOSE_BY_LANGUAGE : BLK_CLOSE_NEVER
            raw.close_brackets = how
            raw.close_quotes = how
            raw.close_comments = how
        }
    }

    /// Enter indents as the language says.
    public var indents: Bool {
        get { raw.auto_indent != BLK_INDENT_NONE }
        set { raw.auto_indent = newValue ? BLK_INDENT_FULL : BLK_INDENT_NONE }
    }
}

/// A part of what the cursors copy.
public struct Copied: Equatable, Sendable {
    /// What goes to the clipboard.
    public let text: String
    /// There was nothing selected, so it is a whole line. A paste of it says
    /// `BLK_HOW_WHOLE_LINE_TEXT` in ``Command/how(_:)``.
    public let isLine: Bool
}

/// The cursors over a document, and the commands that move them and write. They do what Monaco does.
///
/// It keeps its document. Several editors may be over the same one.
public final class Editor {
    let raw: OpaquePointer
    /// The one that it writes in.
    public let document: Document
    /// A ``Finder`` has its box.
    var isFinding = false

    /// Without `settings`, with the indentation that the text already has.
    public init(_ document: Document, settings: Settings? = nil) throws(BlinkyError) {
        var settings = (settings ?? Settings(of: document)).raw
        self.document = document
        raw = try document.use { owner throws(BlinkyError) in
            var editor: OpaquePointer?
            try check(blk_bridge_editor_open(owner, &settings, &editor))
            guard let editor else { throw .outOfMemory }
            return editor
        }
    }

    deinit { blk_bridge_editor_leave(raw) }

    /// Whatever is done with it. The document is alive for as long as the editor is.
    func use<Answer, Failure: Error>(
        _ body: (OpaquePointer) throws(Failure) -> Answer
    ) throws(Failure) -> Answer {
        defer { withExtendedLifetime(self) {} }
        return try document.use { _ throws(Failure) in try body(raw) }
    }

    // Commands ------------------------------------------------------------------------------------

    /// Does something. `false` if there was nothing to do, as undo at the start.
    @discardableResult
    public func run(_ what: Do) throws(BlinkyError) -> Bool { try run(Command(what)) }

    /// Does something with all that it needs, as `Command(.wordRight).words(.end).selecting()`.
    ///
    /// What the core asks for in the middle is given here: colours, widths and memory. Only when
    /// ``Do/type`` fails with ``Command/fromKeyboard()`` may some of its letters be written already,
    /// because each one is a command.
    @discardableResult
    public func run(_ command: Command) throws(BlinkyError) -> Bool {
        var wanted = command.raw
        var letters = Array(command.text.utf8)
        wanted.text_bytes = UInt64(letters.count)
        wanted.texts_count = try number(command.texts.count)
        var parts: [Int] = []
        for text in command.texts {
            parts.append(letters.count)
            letters.append(contentsOf: text.utf8)
        }
        parts.append(letters.count)
        return try letters.withUnsafeBufferPointer { letters throws(BlinkyError) in
            wanted.text = letters.baseAddress
            let texts = zip(parts, parts.dropFirst()).map { start, end in
                blk_piece(text: letters.baseAddress.map { $0 + start }, text_bytes: UInt64(end - start))
            }
            return try texts.withUnsafeBufferPointer { texts throws(BlinkyError) in
                wanted.texts = texts.baseAddress
                return try use { raw throws(BlinkyError) in
                    try done(blk_bridge_editor_run(raw, &wanted))
                }
            }
        }
    }

    /// What a person types. Enter is `\n`, which indents, and a bracket brings the other one.
    @discardableResult
    public func type(_ text: String) throws(BlinkyError) -> Bool {
        try run(Command(.type).fromKeyboard().text(text))
    }

    /// What comes from the clipboard. If it is what ``copied`` gave of several cursors,
    /// ``Command/texts(_:)`` gives each one its own.
    @discardableResult
    public func paste(_ text: String) throws(BlinkyError) -> Bool {
        try run(Command(.paste).fromKeyboard().text(text))
    }

    /// Changes of the app, as a rename, in any order and with the places of before. They are one step
    /// of undo, and the cursors go with their text. `false` also if the editor is read-only:
    /// ``Document/edit(_:)`` is for that.
    @discardableResult
    public func edit(_ edits: [Edit]) throws(BlinkyError) -> Bool {
        try Edit.given(edits) { edits, count throws(BlinkyError) in
            try use { raw throws(BlinkyError) in
                try done(blk_bridge_editor_edit(raw, edits, count))
            }
        }
    }

    /// The parts that the cursors copy, in the order of the text. The clipboard has them with a line
    /// break between each two. ``Do/cut`` takes them out.
    public var copied: [Copied] {
        use { raw in
            let text = Reading(blk_bridge_document_text(document.raw))
            let parts: [blk_copied]? = try? collected { blk_bridge_editor_copied(raw, $0) }
            return (parts ?? []).map { part in
                let letters = (try? text.string(Int(part.start)..<Int(part.end))) ?? ""
                let isLine = part.is_line != 0
                return Copied(text: isLine ? letters + "\n" : letters, isLine: isLine)
            }
        }
    }

    // Cursors -------------------------------------------------------------------------------------

    /// All of them, the main one first.
    public var selections: [Selection] {
        use { raw in
            let all: [blk_selection]? = try? collected { blk_bridge_editor_selections(raw, $0) }
            return (all ?? []).map(Selection.init)
        }
    }

    /// The main one.
    public var selection: Selection {
        use { raw in
            var main = blk_selection()
            _ = blk_editor_selections(blk_bridge_editor_raw(raw), &main, 1)
            return Selection(main)
        }
    }

    /// Puts the cursors in other places. The screen stays where it is: ``View/reveal(_:_:)`` goes
    /// there.
    public func select(_ selections: [Selection]) throws(BlinkyError) {
        var wanted: [blk_selection] = []
        for one in selections {
            wanted.append(
                blk_selection(anchor: try number(one.anchor), cursor: try number(one.cursor)))
        }
        if wanted.isEmpty { throw .invalid }
        let count: UInt32 = try number(wanted.count)
        try use { raw throws(BlinkyError) in
            try check(blk_bridge_editor_select(raw, &wanted, count))
        }
    }

    public func select(_ selection: Selection) throws(BlinkyError) { try select([selection]) }

    /// The word at a place, or that ends there.
    public func word(at byte: Int) -> Range<Int>? {
        guard let byte = UInt64(exactly: byte) else { return nil }
        return use { raw in
            var word = blk_range()
            let result = blk_bridge_editor_word(raw, byte, &word)
            return result == BLK_OK ? Range(word) : nil
        }
    }

    // Settings ------------------------------------------------------------------------------------

    public var settings: Settings {
        var settings = Settings()
        settings.raw = use { raw in blk_bridge_editor_settings(raw) }
        return settings
    }

    public func setSettings(_ settings: Settings) throws(BlinkyError) {
        try use { raw throws(BlinkyError) in
            var wanted = settings.raw
            try check(blk_bridge_editor_settings_set(raw, &wanted))
        }
    }

    /// Whether it has the keyboard. Undo brings back the cursors of an editor that has it, and only
    /// then is the pair of a bracket marked. It starts with it, so an app with several editors says it
    /// of each one.
    public func setFocus(_ hasFocus: Bool) {
        use { raw in blk_bridge_editor_focus_set(raw, hasFocus) }
    }

    // Folds ---------------------------------------------------------------------------------------

    /// Whether what starts in a line is folded, or `nil` if nothing that can be folded starts there.
    public func isFolded(_ line: Int) -> Bool? {
        guard let line = UInt32(exactly: line) else { return nil }
        let state = use { raw in blk_bridge_editor_fold_at(raw, line) }
        return state == BLK_BRIDGE_FOLD_NONE ? nil : state == BLK_BRIDGE_FOLD_CLOSED
    }

    /// Folds what starts in a line, or opens it. `false` if nothing does.
    @discardableResult
    public func toggleFold(_ line: Int) throws(BlinkyError) -> Bool {
        var line: UInt32 = try number(line)
        return try fold(BLK_FOLDS_DO_TOGGLE, &line)
    }

    @discardableResult
    public func foldAll() throws(BlinkyError) -> Bool {
        try fold(BLK_FOLDS_DO_FOLD_ALL, nil)
    }

    @discardableResult
    public func unfoldAll() throws(BlinkyError) -> Bool {
        try fold(BLK_FOLDS_DO_UNFOLD_ALL, nil)
    }

    private func fold(
        _ kind: UInt32, _ line: UnsafePointer<UInt32>?
    ) throws(BlinkyError) -> Bool {
        try use { raw throws(BlinkyError) in try done(blk_bridge_editor_fold(raw, kind, line)) }
    }

    // Later ---------------------------------------------------------------------------------------

    /// Some of what is left for when the app has nothing to do: colours, pairs, what can be folded, a
    /// search, and how high the text is. It takes some milliseconds at most. `true` when there is no
    /// more, until something changes.
    @discardableResult
    public func rest() -> Bool { use { raw in blk_bridge_editor_rest(raw) } }

    /// The `blk_editor` of `CBlinky`, as ``Document/withUnsafePointer(_:)``.
    public func withUnsafePointer<Answer, Failure: Error>(
        _ body: (OpaquePointer) throws(Failure) -> Answer
    ) throws(Failure) -> Answer {
        try use { raw throws(Failure) in try body(blk_bridge_editor_raw(raw)) }
    }
}

@available(*, unavailable)
extension Editor: Sendable {}

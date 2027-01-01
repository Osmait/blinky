internal import CBlinky

/// What words are, for ``Do/wordLeft`` and the ones beside it.
public enum Words: Sendable {
    case start
    case startFast
    case end
    case accessible
    /// Each part of `aWordAsThis`.
    case part
}

/// What ``Do/case`` writes.
public enum Case: Sendable {
    case upper
    case lower
    case title
    case snake
    case camel
    case pascal
    case kebab
}

/// What ``Do/lineComment`` does.
public enum Comment: Sendable {
    case toggle
    case add
    case remove
}

/// A command with how it goes: `Command(.right).selecting().count(3)`.
public struct Command: Sendable {
    /// Its texts go apart, so it never has a pointer.
    nonisolated(unsafe) var raw: blk_editor_command
    var text = ""
    var texts: [String] = []

    public init(_ what: Do) {
        raw = blk_editor_command()
        raw.size = UInt32(MemoryLayout<blk_editor_command>.size)
        raw.kind = what.rawValue
    }

    private func with(_ change: (inout Command) -> Void) -> Command {
        var command = self
        change(&command)
        return command
    }

    /// Some of the `BLK_HOW_...` of `CBlinky`, for the ones that have no name here.
    public func how(_ flags: UInt32) -> Command { with { $0.raw.flags |= flags } }

    /// It selects as it moves, as with Shift.
    public func selecting() -> Command { how(BLK_HOW_SELECTING) }

    /// It comes from the keyboard, so Enter, brackets and quotes do more.
    public func fromKeyboard() -> Command { how(BLK_HOW_KEYBOARD) }

    /// Up and down go by pages.
    public func byPages() -> Command { how(BLK_HOW_PAGED) }

    /// Lines go down, or are sorted from the last one to the first one.
    public func down() -> Command { how(BLK_HOW_DOWN) }

    /// How many letters or lines. One, if nobody says it.
    public func count(_ count: Int) -> Command {
        with { $0.raw.count = UInt32(clamping: count) }
    }

    /// What is written, for ``Do/type`` and ``Do/paste``.
    public func text(_ text: String) -> Command { with { $0.text = text } }

    /// The text of each cursor, for ``Do/paste``. They are used if there is one for each, and if not
    /// ``text(_:)`` is, which has all of them.
    public func texts(_ texts: [String]) -> Command { with { $0.texts = texts } }

    /// A place of the text, for the commands of the mouse.
    public func place(_ byte: Int) -> Command { with { $0.raw.place = UInt64(clamping: byte) } }

    /// What is under the mouse, for the same commands.
    public func at(_ hit: Hit) -> Command {
        with {
            $0.raw.place = UInt64(clamping: hit.place)
            $0.raw.aside = hit.aside
            $0.raw.visible = hit.visible
        }
    }

    public func words(_ words: Words) -> Command {
        with {
            $0.raw.way = switch words {
            case .start: BLK_WORD_START
            case .startFast: BLK_WORD_START_FAST
            case .end: BLK_WORD_END
            case .accessible: BLK_WORD_ACCESSIBLE
            case .part: BLK_WORD_PART
            }
        }
    }

    public func `case`(_ letters: Case) -> Command {
        with {
            $0.raw.way = switch letters {
            case .upper: BLK_CASE_UPPER
            case .lower: BLK_CASE_LOWER
            case .title: BLK_CASE_TITLE
            case .snake: BLK_CASE_SNAKE
            case .camel: BLK_CASE_CAMEL
            case .pascal: BLK_CASE_PASCAL
            case .kebab: BLK_CASE_KEBAB
            }
        }
    }

    public func comment(_ comment: Comment) -> Command {
        with {
            $0.raw.way = switch comment {
            case .toggle: BLK_COMMENT_TOGGLE
            case .add: BLK_COMMENT_ADD
            case .remove: BLK_COMMENT_REMOVE
            }
        }
    }
}

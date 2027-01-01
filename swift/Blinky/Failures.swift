internal import CBlinky

/// Why something was not done. Unless a function says something else, nothing changed.
public enum BlinkyError: Error, Equatable, Hashable, Sendable {
    /// A limit that was given when the object was made is full, as the one of the cursors.
    case limitReached
    /// A place outside of the text or inside of a letter, or something else that is a mistake of the
    /// app.
    case invalid
    /// There would be room without the oldest ``Snapshot``.
    case snapshotHoldsMemory
    /// The system gave no memory.
    case outOfMemory
    /// Something has the place already: an editor has one ``View`` and one ``Finder`` at most.
    case busy
    /// What measures the letters answered a width that is not one.
    case needsWidths
    /// This version does not have it.
    case unsupported
    /// It was asked of a ``Row`` whose letters are not on the screen any more, or are of another
    /// view.
    case stale
    /// Another result of the core, by its number.
    case other(Int32)

    init(_ result: blk_result) {
        switch result {
        case BLK_LIMIT_REACHED: self = .limitReached
        case BLK_INVALID: self = .invalid
        case BLK_SNAPSHOT_HOLDS_MEMORY: self = .snapshotHoldsMemory
        case BLK_OUT_OF_MEMORY: self = .outOfMemory
        case BLK_BUSY: self = .busy
        case BLK_NEEDS_WIDTHS: self = .needsWidths
        case BLK_UNSUPPORTED: self = .unsupported
        case BLK_BRIDGE_STALE: self = .stale
        default: self = .other(result)
        }
    }
}

extension BlinkyError: CustomStringConvertible {
    public var description: String {
        switch self {
        case .limitReached: "a limit is full"
        case .invalid: "a place or a value is not right"
        case .snapshotHoldsMemory: "a snapshot holds the memory that it needs"
        case .outOfMemory: "there is no memory"
        case .busy: "something else has its place"
        case .needsWidths: "a letter has no width"
        case .unsupported: "this version does not have it"
        case .stale: "the row is not on the screen any more"
        case .other(let number): "\(String(cString: blk_result_name(number))) (\(number))"
        }
    }
}

func check(_ result: blk_result) throws(BlinkyError) {
    if result != BLK_OK { throw BlinkyError(result) }
}

/// `false` if there was nothing to do, which is not an error.
func done(_ result: blk_result) throws(BlinkyError) -> Bool {
    if result == BLK_NOTHING_TO_DO { return false }
    try check(result)
    return true
}

/// A place or a number for the core. What is below zero is not one.
func number<Number: FixedWidthInteger>(_ value: Int) throws(BlinkyError) -> Number {
    guard let number = Number(exactly: value) else { throw .invalid }
    return number
}

/// What the bridge adds to a list, copied.
func collected<One>(
    _ fill: (UnsafeMutablePointer<blk_bridge_bytes>) -> blk_result
) throws(BlinkyError) -> [One] {
    var bytes = blk_bridge_bytes()
    defer { blk_bridge_bytes_free(&bytes) }
    try check(fill(&bytes))
    return Array(UnsafeRawBufferPointer(start: bytes.items, count: Int(bytes.used))
        .bindMemory(to: One.self))
}

/// What is told before the program stops, because the core found that it is wrong itself or that it
/// is used wrong. With this module it would be an error of ours.
public struct Failure: Sendable {
    /// What was not true.
    public let condition: String
    public let file: String
    public let line: Int
}

private final class Handler: Sendable {
    let tell: @Sendable (Failure) -> Void
    init(_ tell: @escaping @Sendable (Failure) -> Void) { self.tell = tell }
}

enum Program {
    static let writesFailures: Void = blk_bridge_failures_written()
}

/// Who is told, for the whole program, before it stops. An app writes it in its log, and calls this
/// before anything else. If nobody does, the reason goes to the standard error.
public func onFailure(_ tell: @escaping @Sendable (Failure) -> Void) {
    _ = Program.writesFailures
    // It is there until the end, as a thread may be failing now.
    let handler = Unmanaged.passRetained(Handler(tell))
    blk_failure_handler_set({ context, condition, file, line in
        guard let context, let condition, let file else { return }
        let handler = Unmanaged<Handler>.fromOpaque(context).takeUnretainedValue()
        handler.tell(Failure(condition: String(cString: condition), file: String(cString: file),
            line: Int(line)))
    }, handler.toOpaque())
}

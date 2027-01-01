internal import CBlinky

/// The text of a document as it was in one moment. Taking one costs the same for any size, because
/// nothing is copied, and any thread reads it while somebody types.
///
/// A document has 16 of them at most. While one is alive, what it has cannot be used again, so it is
/// not something to keep.
// Its text never changes, and the core says that any thread reads it and releases it.
public final class Snapshot: @unchecked Sendable {
    private let raw: OpaquePointer

    init(_ raw: OpaquePointer) { self.raw = raw }

    deinit { blk_bridge_snapshot_leave(raw) }

    private func read<Answer, Failure: Error>(
        _ body: (Reading) throws(Failure) -> Answer
    ) throws(Failure) -> Answer {
        // Or it could go after its last use, which is before the end of `body`.
        defer { withExtendedLifetime(self) {} }
        return try body(Reading(blk_bridge_snapshot_text(raw)))
    }

    /// All of it, copied.
    public var text: String {
        read { text in (try? text.string(0..<text.end.byte)) ?? "" }
    }

    /// A part of it, copied.
    public func text(in range: Range<Int>) throws(BlinkyError) -> String {
        try read { text throws(BlinkyError) in try text.string(range) }
    }

    /// The text where it is, without copying it, in parts of any size. One may end inside of a letter.
    /// Each one is only valid until `body` returns.
    public func forEachChunk<Failure: Error>(
        _ body: (UnsafeRawBufferPointer) throws(Failure) -> Void
    ) throws(Failure) {
        try read { text throws(Failure) in
            var byte: UInt64 = 0
            while true {
                var letters: UnsafePointer<UInt8>?
                var bytes: UInt64 = 0
                if blk_text_chunk(text.raw, byte, &letters, &bytes) != BLK_OK || bytes == 0 { return }
                try body(UnsafeRawBufferPointer(start: letters, count: Int(bytes)))
                byte += bytes
            }
        }
    }

    /// Bytes.
    public var count: Int { read { text in text.end.byte } }

    public var linesCount: Int { read { text in text.end.line + 1 } }

    /// The bytes of a line, without its line break.
    public func lineRange(_ line: Int) -> Range<Int>? { read { text in text.line(line) } }

    public func place(_ byte: Int) throws(BlinkyError) -> Place {
        try read { text throws(BlinkyError) in try text.place(byte) }
    }

    public func position(of byte: Int, _ encoding: Encoding = .utf16) throws(BlinkyError) -> Position {
        try read { text throws(BlinkyError) in try text.position(byte, encoding) }
    }

    /// As ``Document/byte(of:_:)``.
    public func byte(of position: Position, _ encoding: Encoding = .utf16) throws(BlinkyError) -> Int {
        try read { text throws(BlinkyError) in try text.byte(position, encoding) }
    }

    public func search(
        _ pattern: String, _ options: SearchOptions = []
    ) throws(BlinkyError) -> [Range<Int>] {
        try read { text throws(BlinkyError) in try text.search(pattern, options) }
    }
}

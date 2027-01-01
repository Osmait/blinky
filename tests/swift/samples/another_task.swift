// A document in two tasks at once. The compiler has to refuse it.
import Blinky

func typeTwice() async throws {
    let document = try Document("one")
    let editor = try Editor(document)
    let other = Task.detached { try document.edit(0..<0, "two") }
    try editor.type("three")
    _ = try await other.value
}

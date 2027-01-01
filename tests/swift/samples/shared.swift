// A view that any thread reaches. The compiler has to refuse it.
import Blinky

struct Screen: Sendable {
    let view: View
}

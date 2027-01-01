package io.github.osmait.blinky

/**
 * Why something was not done. Unless a function says something else, nothing changed.
 *
 * A place that is not in the text is an [IllegalArgumentException], and no memory an [OutOfMemoryError].
 */
public open class BlinkyException internal constructor(message: String) : RuntimeException(message)

/** A limit of [Limits] is full, as `cursors`, or there are too many objects alive. */
public class LimitReachedException internal constructor(message: String) : BlinkyException(message)

/** There would be room without the oldest [Snapshot]. */
public class SnapshotHoldsMemoryException internal constructor(message: String) : BlinkyException(message)

/**
 * Something else is alive, or in the middle.
 *
 * A document cannot be closed before its editors and snapshots, nor an editor before its view. An editor has one
 * view. And nothing asks a document for more in the middle of a call.
 */
public class BusyException internal constructor(message: String) : BlinkyException(message)

/** The object was closed. */
public class ClosedException internal constructor(message: String) : BlinkyException(message)

/**
 * A document, its editors and their views are of the thread that opened it.
 *
 * [Document.adopt] changes it, and a [Snapshot] is for any thread.
 */
public class WrongThreadException internal constructor(message: String) : BlinkyException(message)

/** That row is not on the screen any more. Ask for another frame. */
public class StaleException internal constructor(message: String) : BlinkyException(message)

/** This version, or how it was built, does not have it. */
public class UnsupportedException internal constructor(message: String) : BlinkyException(message)

/** What the C throws: `native_check` of `kotlin/native/` calls it. */
internal object Errors {
    // Of `bridge/bridge.h` and `kotlin/native/native.h`. The tests make each one happen.
    private const val OTHER_THREAD = -100
    private const val STALE = -101
    private const val HALF_LETTER = -200
    private const val BAD_WIDTH = -201

    @JvmStatic
    fun raise(result: Int): Unit = throw when (result) {
        Raw.BLK_OUT_OF_MEMORY -> OutOfMemoryError("blinky has no more memory")
        Raw.BLK_INVALID -> IllegalArgumentException(
            "a place that is not in the text, two parts that overlap, or a number that is not known",
        )
        HALF_LETTER -> IllegalArgumentException("the text has half of a letter: one of its two chars, alone")
        BAD_WIDTH -> IllegalArgumentException("the width of a letter is some pixels")
        Raw.BLK_LIMIT_REACHED -> LimitReachedException("it is over a limit")
        Raw.BLK_SNAPSHOT_HOLDS_MEMORY ->
            SnapshotHoldsMemoryException("there is no more room while a snapshot is alive")
        Raw.BLK_BUSY -> BusyException("something is alive, or in the middle")
        Raw.BLK_UNSUPPORTED -> UnsupportedException("the core does not do that, or was built without it")
        OTHER_THREAD -> WrongThreadException("the document is of another thread: `adopt` brings it here")
        STALE -> StaleException("that row is not on the screen any more: ask for another frame")
        else -> BlinkyException("blinky answered $result")
    }
}

package io.github.osmait.blinky

import java.lang.ref.PhantomReference
import java.lang.ref.ReferenceQueue
import java.util.concurrent.atomic.AtomicBoolean

/**
 * Who may be in a document, its editors and their views: one thread, and one call at a time.
 *
 * It is here and not in C because an address may be freed by another thread between looking and calling. This object cannot
 * be, so it is asked first. ADR 0026 says more.
 */
internal class Guard {
    @Volatile private var owner: Thread = Thread.currentThread()
    private val isInside = AtomicBoolean()

    fun enter() {
        Left.takeOut()
        if (owner !== Thread.currentThread()) otherThread()
        if (!isInside.compareAndSet(false, true)) busy()
        // Another thread may have adopted it just now.
        if (owner !== Thread.currentThread()) {
            isInside.set(false)
            otherThread()
        }
    }

    fun exit() = isInside.set(false)

    /** It is of this thread from now on. */
    fun adopt() {
        if (!isInside.compareAndSet(false, true)) busy()
        owner = Thread.currentThread()
        isInside.set(false)
    }

    private fun otherThread(): Nothing =
        throw WrongThreadException("the document is of another thread: `adopt` brings it here")

    private fun busy(): Nothing = throw BusyException("the document is in the middle of another call")
}

/** What an address is. `kotlin/native/module.c` has the same ones. */
internal enum class Kind { DOCUMENT, EDITOR, VIEW, SNAPSHOT }

/**
 * An object of C. What is `external` takes this object too, so nobody collects it in the middle.
 *
 * `guard` is the one of its document. A snapshot has its own way.
 */
internal class Handle(private val kind: Kind, val guard: Guard) {
    @Volatile private var address = 0L
    private val left = Left(this, kind.ordinal)

    /** Of an editor, the one that it has. */
    @JvmField var view: Handle? = null

    /** Of a view. */
    @JvmField var measurer: Measure? = null

    val isClosed: Boolean get() = address == 0L

    /** `open` makes the object of C, in its document. All that could fail here was done before. */
    fun start(open: () -> Long): Handle {
        left.start()
        try {
            val made = open()
            left.address = made
            address = made
        } finally {
            if (address == 0L) left.end()
        }
        return this
    }

    /** Does something with the address, inside of the document. */
    inline fun <T> use(call: Handle.(Long) -> T): T {
        if (isClosed) closed()
        guard.enter()
        try {
            // Whoever has it here is the only one that closes.
            val now = addressNow()
            if (now == 0L) closed()
            return call(now)
        } finally {
            guard.exit()
        }
    }

    /** Twice is nothing. If `call` throws, it is not closed. */
    inline fun close(call: Handle.(Long) -> Unit) {
        if (isClosed) return
        use {
            call(it)
            ended()
        }
    }

    fun addressNow(): Long = address

    fun ended() {
        address = 0L
        left.end()
    }

    fun closed(): Nothing = throw ClosedException("it was closed")

    /** The C asks it for the width of a letter, in the middle of a call to a view or to its editor. */
    fun measure(letter: String, font: Int): Float = checkNotNull((view ?: this).measurer).widthOf(letter, font)

    external fun textSize(address: Long, isSnapshot: Boolean): IntArray

    external fun textRead(address: Long, isSnapshot: Boolean, start: Int, end: Int): String

    external fun textLine(address: Long, isSnapshot: Boolean, line: Int): IntArray

    external fun textPlace(address: Long, isSnapshot: Boolean, line: Int, column: Int, encoding: Int): Int

    external fun textPosition(address: Long, isSnapshot: Boolean, place: Int, encoding: Int): IntArray

    external fun textByteOf(address: Long, isSnapshot: Boolean, place: Int): Long

    external fun textPlaceOfByte(address: Long, isSnapshot: Boolean, byte: Long): Int

    external fun textSearch(address: Long, isSnapshot: Boolean, pattern: String, flags: Int): IntArray

    external fun textSave(address: Long, isSnapshot: Boolean, newline: Int, hasMark: Boolean): ByteArray

    external fun documentChanges(address: Long): IntArray

    external fun documentClose(address: Long)

    external fun documentEdit(address: Long, places: IntArray, texts: Array<String>): Boolean

    external fun documentInfo(address: Long): LongArray

    external fun documentLanguageSet(address: Long, language: Int)

    external fun documentMarkAdd(address: Long, numbers: IntArray): Long

    external fun documentMarkGet(address: Long, mark: Long): IntArray?

    external fun documentMarkRemove(address: Long, mark: Long): Boolean

    external fun documentMarksClear(address: Long, owner: Int)

    external fun documentNewlineSet(address: Long, newline: Int)

    external fun documentRaw(address: Long): Long

    external fun documentSnapshot(address: Long): Long

    external fun documentUndo(address: Long, isRedo: Boolean): Boolean

    external fun editorClose(address: Long)

    external fun editorCopied(address: Long): Array<Any>

    external fun editorEdit(address: Long, places: IntArray, texts: Array<String>): Boolean

    external fun editorFind(address: Long, flags: Int, text: String, replacement: String)

    external fun editorFindDo(address: Long, command: Int, index: Int): Boolean

    external fun editorFindEnd(address: Long)

    external fun editorFindMatches(address: Long): IntArray

    external fun editorFindState(address: Long): IntArray?

    external fun editorFocus(address: Long, hasFocus: Boolean)

    external fun editorFold(address: Long, kind: Int, line: Int): Boolean

    external fun editorFoldAt(address: Long, line: Int): Int

    external fun editorOpen(address: Long): Long

    external fun editorRaw(address: Long): Long

    external fun editorRest(address: Long): Boolean

    external fun editorRun(address: Long, numbers: IntArray, text: String, texts: Array<String>): Boolean

    external fun editorSelect(address: Long, places: IntArray)

    external fun editorSelections(address: Long): IntArray

    external fun editorSettings(address: Long): IntArray

    external fun editorSettingsSet(address: Long, numbers: IntArray)

    external fun editorWord(address: Long, place: Int): IntArray?

    external fun viewBox(address: Long, place: Int): IntArray

    external fun viewClose(address: Long)

    external fun viewFontChanged(address: Long)

    external fun viewFrame(address: Long): Array<Any>

    external fun viewHit(address: Long, x: Int, y: Int): IntArray

    external fun viewInfo(address: Long): LongArray

    external fun viewLeftOf(address: Long, stamp: Long, text: String, at: Int): Float

    external fun viewLetters(address: Long, stamp: Long, text: String): IntArray

    external fun viewLookSet(address: Long, numbers: IntArray, letterWidth: Float)

    external fun viewOpen(address: Long, numbers: IntArray, letterWidth: Float, isMeasured: Boolean): Long

    external fun viewRaw(address: Long): Long

    external fun viewReveal(address: Long, start: Int, end: Int, kind: Int)

    external fun viewScroll(address: Long, top: Long, left: Int)
}

/**
 * Knows when nobody has a [Handle] any more, and then its object of C is left. The next call of any document does it: there is
 * no thread for it. The bridge takes any thread and any order.
 */
internal class Left(handle: Handle, private val kind: Int) : PhantomReference<Handle>(handle, queue) {
    @Volatile var address = 0L

    fun start() {
        synchronized(alive) { alive.add(this) }
    }

    fun end() {
        synchronized(alive) { alive.remove(this) }
        clear()
    }

    companion object {
        private val queue = ReferenceQueue<Handle>()

        // The collector forgets a reference that nobody has.
        private val alive = HashSet<Left>()

        fun takeOut() {
            while (true) {
                val one = queue.poll() as Left? ?: return
                synchronized(alive) { alive.remove(one) }
                if (one.address != 0L) Library.leave(one.kind, one.address)
            }
        }
    }
}

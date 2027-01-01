package io.github.osmait.blinky

import java.util.concurrent.atomic.AtomicInteger

/** `text` in place of what is from `start` to `end`. */
public data class Edit(
    val start: Int,
    val end: Int,
    val text: String,
)

/** What a command changed: from `start` to `endOld`, before, is from `start` to `endNew` now. */
public data class Change(
    val start: Int,
    val endOld: Int,
    val endNew: Int,
)

/**
 * For something that is not usual. Zero is the usual one of each: 10,000 of `cursors` and of `marks`.
 *
 * `lines` is how many one command changes, if they will be many more than now. `room` is the bytes that are written before it asks the
 * system for more memory.
 */
public class Limits @JvmOverloads constructor(
    internal val cursors: Int = 0,
    internal val marks: Int = 0,
    internal val lines: Int = 0,
    internal val room: Long = 0,
) {
    init {
        require(cursors >= 0 && marks >= 0 && lines >= 0 && room >= 0) { "a limit is not negative" }
    }

    public companion object {
        @JvmField public val USUAL: Limits = Limits()
    }
}

/** How a [Mark] is painted. */
public class MarkStyle @JvmOverloads constructor(
    /** A number of the app, which comes back in [RowMark.look], or in [Piece.looks] if it paints [Paint.TEXT]. */
    public val look: Int,
    public val paint: Set<Paint> = setOf(Paint.BACK),
    public val flags: Set<Decoration> = emptySet(),
    /** Whose it is, for [Document.clearMarks]. */
    public val owner: Int = 0,
    /** The largest one is painted the last. */
    public val order: Int = 0,
    /** It takes in what is written at its ends. */
    public val grows: Boolean = false,
)

/** Something painted over a part of a text, which moves with it. [Document.mark] makes them. */
public class Mark internal constructor(private val document: Document, private val number: Long) {
    /** Where it is now, or `null` if it was removed. */
    public val range: Range? get() = document.handle.use { documentMarkGet(it, number) }?.let(::rangeOf)

    /** `false` if it was not there any more. */
    public fun remove(): Boolean = document.handle.use { documentMarkRemove(it, number) }
}

/**
 * A text that is edited, in the thread that opened it.
 *
 * `language` is one of [Languages.all], and [Languages.ofFile] finds the one of a file.
 */
public class Document private constructor(
    language: Int,
    limits: Limits,
    open: (Int, IntArray, Long) -> Long,
) : Text(isSnapshot = false) {
    internal val handle: Handle

    init {
        Library.load()
        Left.takeOut()
        val numbers = intArrayOf(limits.cursors, limits.marks, limits.lines)
        handle = Handle(Kind.DOCUMENT, Guard()).start { open(language, numbers, limits.room) }
    }

    @JvmOverloads
    public constructor(text: String = "", language: String? = null, limits: Limits = Limits.USUAL) :
        this(Languages.numberOf(language), limits, { number, all, room -> Library.openText(text, number, all, room) })

    /** The bytes of a file. What is not UTF-8 becomes `U+FFFD`, and [replacedInvalid] says it. */
    @JvmOverloads
    public constructor(file: ByteArray, language: String? = null, limits: Limits = Limits.USUAL) :
        this(Languages.numberOf(language), limits, { number, all, room -> Library.openBytes(file, number, all, room) })

    override fun <T> read(call: Handle.(Long) -> T): T = handle.use(call)

    override fun toString(): String = if (isClosed) "Document(closed)" else "Document(${language ?: "plaintext"})"

    override val isClosed: Boolean get() = handle.isClosed

    /** [BusyException] if one of its editors or snapshots is not closed. */
    override fun close(): Unit = handle.close { documentClose(it) }

    /** From now on it is of this thread, with its editors and their views. */
    public fun adopt() {
        if (isClosed) handle.closed()
        handle.guard.adopt()
    }

    /** The text as it is now, for another thread. It copies nothing. */
    public fun snapshot(): Snapshot = handle.use { address ->
        val info = documentInfo(address)
        Snapshot(info[NEWLINE].toInt(), info[HAS_MARK] != 0L) { documentSnapshot(address) }
    }

    // What it is -----------------------------------------------------------------------------------

    private fun info(field: Int): Long = handle.use { documentInfo(it)[field] }

    /** Another number after each change, also after undo. */
    public val version: Long get() = info(0)

    /** The same number when undo comes back to the same text, so it says if a file is saved. */
    public val content: Long get() = info(1)

    /** The line break of its file: `"\n"` or `"\r\n"`. In [text] it is always `"\n"`. */
    public var newline: String
        get() = NEWLINES[info(NEWLINE).toInt()]
        set(newline) {
            val number = NEWLINES.indexOf(newline)
            require(number >= 0) { "a line break is \"\\n\" or \"\\r\\n\"" }
            handle.use { documentNewlineSet(it, number) }
        }

    public val canUndo: Boolean get() = info(4) != 0L

    public val canRedo: Boolean get() = info(5) != 0L

    /** Its bytes were not UTF-8, so saving it writes other ones. */
    public val replacedInvalid: Boolean get() = info(6) != 0L

    /** `null` is a text without colours. */
    public var language: String?
        get() = Languages.nameOf(info(7).toInt())
        set(language) {
            val number = Languages.numberOf(language)
            handle.use { documentLanguageSet(it, number) }
        }

    override fun toByteArray(): ByteArray = handle.use {
        val info = documentInfo(it)
        textSave(it, false, info[NEWLINE].toInt(), info[HAS_MARK] != 0L)
    }

    // Changes -------------------------------------------------------------------------------------

    /** Writes `text` in place of a part. `false` if there was nothing to do. */
    public fun edit(start: Int, end: Int, text: String): Boolean =
        handle.use { documentEdit(it, intArrayOf(start, end), arrayOf(text)) }

    /** Several, with the places of before all of them, in one step of undo. */
    public fun edit(edits: Collection<Edit>): Boolean {
        val sorted = sortedEdits(edits)
        return handle.use { documentEdit(it, placesOf(sorted), textsOf(sorted)) }
    }

    /** `false` if there is nothing to undo. [Editor.undo] also moves the cursors. */
    public fun undo(): Boolean = handle.use { documentUndo(it, false) }

    public fun redo(): Boolean = handle.use { documentUndo(it, true) }

    /** What the last command changed, as a language server wants to know. */
    public fun changes(): List<Change> {
        val all = handle.use { documentChanges(it) }
        return List(all.size / 3) { Change(all[it * 3], all[it * 3 + 1], all[it * 3 + 2]) }
    }

    // Marks ---------------------------------------------------------------------------------------

    /** Paints a part of the text, as an error or the line of a debugger. */
    public fun mark(start: Int, end: Int, style: MarkStyle): Mark {
        val numbers = intArrayOf(
            start, end, style.look, style.owner, style.order,
            flagsOf(style.paint) { it.number }, flagsOf(style.flags) { it.number },
            if (style.grows) Raw.BLK_MARK_END_AFTER else 0,
        )
        return Mark(this, handle.use { documentMarkAdd(it, numbers) })
    }

    /** With a number of the app, in the back of the letters. */
    public fun mark(start: Int, end: Int, look: Int): Mark = mark(start, end, MarkStyle(look))

    /** Removes the ones of an owner, as the errors before the new ones. */
    @JvmOverloads
    public fun clearMarks(owner: Int = 0): Unit = handle.use { documentMarksClear(it, owner) }

    /** The `blk_document *`, for [Raw]. It is good until this object is closed. */
    public val raw: Long get() = handle.use { documentRaw(it) }

    private companion object {
        val NEWLINES = listOf("\n", "\r\n")
        const val NEWLINE = 2
        const val HAS_MARK = 3
    }
}

/** A text as it was in some moment, for any thread. Close it: it keeps memory that others need. */
public class Snapshot internal constructor(
    private val newline: Int,
    private val hasMark: Boolean,
    open: () -> Long,
) : Text(isSnapshot = true) {
    private val handle = Handle(Kind.SNAPSHOT, Guard()).start(open)

    // How many threads read it. CLOSED when it ends.
    private val readers = AtomicInteger()

    override fun <T> read(call: Handle.(Long) -> T): T {
        while (true) {
            val now = readers.get()
            if (now == CLOSED) handle.closed()
            if (readers.compareAndSet(now, now + 1)) break
        }
        try {
            return handle.call(handle.addressNow())
        } finally {
            readers.decrementAndGet()
        }
    }

    override fun toByteArray(): ByteArray = read { textSave(it, true, newline, hasMark) }

    override val isClosed: Boolean get() = readers.get() == CLOSED

    /** [BusyException] if another thread is reading it. */
    override fun close() {
        if (isClosed) return
        if (readers.compareAndSet(0, CLOSED)) {
            val address = handle.addressNow()
            handle.ended()
            Library.leave(Kind.SNAPSHOT.ordinal, address)
        } else if (!isClosed) {
            throw BusyException("another thread is reading it")
        }
    }

    private companion object {
        const val CLOSED = -1
    }
}

/** In their order in the text. Two in the same place stay as they came. */
internal fun sortedEdits(edits: Collection<Edit>): List<Edit> = edits.sortedWith(compareBy({ it.start }, { it.end }))

internal fun placesOf(edits: List<Edit>): IntArray =
    IntArray(edits.size * 2) { if (it % 2 == 0) edits[it / 2].start else edits[it / 2].end }

internal fun textsOf(edits: List<Edit>): Array<String> = Array(edits.size) { edits[it].text }

internal inline fun <T> flagsOf(all: Set<T>, number: (T) -> Int): Int = all.fold(0) { flags, one -> flags or number(one) }

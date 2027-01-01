package io.github.osmait.blinky

/** From a place to another one, which is out of it. `text.substring(start, end)` is what it has. */
public data class Range(val start: Int, val end: Int) {
    /** How many places it has. */
    public val length: Int get() = end - start
}

/** A line and a column, from zero. */
public data class Position(val line: Int, val column: Int)

/**
 * A text to read: a [Document], or a [Snapshot] of one.
 *
 * A place is an index of a [String], as the ones of [text]. One that is not in the text, or that is in the middle of an emoji, is
 * an [IllegalArgumentException].
 */
public abstract class Text internal constructor(internal val isSnapshot: Boolean) : AutoCloseable {
    internal abstract fun <T> read(call: Handle.(Long) -> T): T

    /** All of it, with `\n` in each line break. */
    public val text: String get() = read { textRead(it, isSnapshot, 0, textSize(it, isSnapshot)[0]) }

    /** The same as `text.substring(start, end)`, without a copy of the rest. */
    public fun textIn(start: Int, end: Int): String = read { textRead(it, isSnapshot, start, end) }

    /** The place of its end: how many `Char` it has. */
    public val length: Int get() = read { textSize(it, isSnapshot)[0] }

    /** How many there are. An empty text has one. */
    public val lineCount: Int get() = read { textSize(it, isSnapshot)[1] }

    /** The text of a line, from zero and without its line break. */
    public fun line(line: Int): String = read {
        val (start, end) = textLine(it, isSnapshot, line)
        textRead(it, isSnapshot, start, end)
    }

    /** Where a line is, without its line break. */
    public fun lineRange(line: Int): Range = read { rangeOf(textLine(it, isSnapshot, line)) }

    /** Where a place is. The columns of a language server are the same ones, of `Encoding.UTF16`. */
    @JvmOverloads
    public fun position(place: Int, encoding: Encoding = Encoding.UTF16): Position = read {
        val (line, column) = textPosition(it, isSnapshot, place, encoding.number)
        Position(line, column)
    }

    /** The place of a line and a column. A column after the end of its line is an [IllegalArgumentException]. */
    @JvmOverloads
    public fun place(line: Int, column: Int, encoding: Encoding = Encoding.UTF16): Int =
        read { textPlace(it, isSnapshot, line, column, encoding.number) }

    /** How many bytes of UTF-8 are before a place. */
    public fun byteOf(place: Int): Long = read { textByteOf(it, isSnapshot, place) }

    /** The place after so many bytes. One in the middle of a letter is an [IllegalArgumentException]. */
    public fun placeOfByte(byte: Long): Int = read { textPlaceOfByte(it, isSnapshot, byte) }

    /** Where a text is, all the times. [Editor.find] is for a person, and has expressions. */
    @JvmOverloads
    public fun search(pattern: String, ignoreCase: Boolean = false, wholeWords: Boolean = false): List<Range> {
        val flags = (if (ignoreCase) IGNORES_CASE else 0) or (if (wholeWords) WHOLE_WORDS else 0)
        return rangesOf(read { textSearch(it, isSnapshot, pattern, flags) })
    }

    /** What goes in the file, in UTF-8: with the line breaks, and the mark at the start, that it had. */
    public abstract fun toByteArray(): ByteArray

    public abstract val isClosed: Boolean

    private companion object {
        // Of `bridge/bridge.h`.
        const val IGNORES_CASE = 1
        const val WHOLE_WORDS = 2
    }
}

internal fun rangeOf(places: IntArray): Range = Range(places[0], places[1])

internal fun rangesOf(places: IntArray): List<Range> = List(places.size / 2) { Range(places[it * 2], places[it * 2 + 1]) }

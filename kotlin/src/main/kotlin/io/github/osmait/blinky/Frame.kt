package io.github.osmait.blinky

/** What is on the screen. It is a copy: good for ever, and in any thread. */
public class Frame internal constructor(
    /** The ones on the screen, from the top. */
    public val rows: List<Row>,
    /** The ones on the screen, in the order of the text. */
    public val cursors: List<Cursor>,
    /** Some colours are not the right ones yet: the next frames go on. */
    public val isLate: Boolean,
    /** Where the screen starts. */
    public val scrollTop: Long,
    /** What is hidden at its left. */
    public val scrollLeft: Int,
)

/** A row of the screen. */
public class Row internal constructor(
    /** Its letters. */
    public val text: String,
    /** The number of its line, from zero. */
    public val line: Int,
    /** It is the first row of its line: the one that shows the number. */
    public val isFirst: Boolean,
    /** Where it goes on the screen. The first one may start above it. */
    public val y: Int,
    /** How tall it is. */
    public val height: Int,
    /** The blanks before it, if its line goes on from the row before. */
    public val left: Float,
    /** Where its text ends. */
    public val width: Float,
    /** Its letters again, cut where the way to paint them changes. */
    public val pieces: List<Piece>,
    /** What is painted behind its letters, the first one first. */
    public val marks: List<RowMark>,
    /** What is selected in it. */
    public val selections: List<RowSelection>,
    /** Another number only if something that is painted in it changed. */
    public val stamp: Long,
) {
    override fun toString(): String = text
}

/** Letters that are painted in one way. */
public class Piece internal constructor(
    /** Its letters. */
    public val text: String,
    /** Where it starts in the text of its row. */
    public val start: Int,
    /** What it is, as `keyword.kotlin`, or nothing. A theme looks for its longest start. */
    public val colour: String,
    /** The ones of the marks that change its letters. */
    public val looks: List<Int>,
    /** How many pairs are around it, up to 5 and then again, or -1 if it is not a bracket with its pair. */
    public val level: Int,
    /** It is a bracket without its pair. */
    public val isAlone: Boolean,
) {
    override fun toString(): String = text
}

/** The part of a mark that is in a row. */
public class RowMark internal constructor(
    /** Where it starts in the text of the row. */
    public val start: Int,
    /** Where it ends. */
    public val end: Int,
    /** The number of the app, or one of the ones below. */
    public val look: Int,
    /** It is as wide as the screen. */
    public val isWholeLine: Boolean,
    /** It starts in this row, and not in one before. */
    public val starts: Boolean,
    /** It ends in this row. */
    public val ends: Boolean,
) {
    public companion object {
        // Of `bridge/bridge.h`. The tests see each one.

        /** The two brackets of the cursor. */
        public const val BRACKET_MATCH: Int = -0x100

        /** What [Editor.find] found. */
        public const val FOUND: Int = -0xF8

        /** The one of them that is selected. */
        public const val FOUND_CURRENT: Int = -0xF7
    }
}

/** The part of a selection that is in a row. */
public class RowSelection internal constructor(
    /** Where it starts in the text of the row. */
    public val start: Int,
    /** Where it ends. */
    public val end: Int,
    /** It is the one of the main cursor. */
    public val isMain: Boolean,
    /** It goes on in the next row, so the line break is selected too. */
    public val goesOn: Boolean,
)

/** A cursor on the screen. */
public class Cursor internal constructor(
    /** Its place in the rows of the frame. */
    public val row: Int,
    /** Its place in the text of that row. */
    public val at: Int,
    /** It is the main one. */
    public val isMain: Boolean,
)

/** Reads what `kotlin/native/frame.c` packed, in the order that it says. */
internal class FrameReader(packed: Array<Any>) {
    private val numbers = packed[0] as IntArray
    private val letters = packed[1] as String
    private val colours = packed[2] as Array<*>
    private var at = 0
    private var used = 0 // Of the letters.

    private fun next(): Int = numbers[at++]

    private fun nextFlag(): Boolean = next() != 0

    private fun nextFloat(): Float = Float.fromBits(next())

    private fun nextLong(): Long = (next().toLong() and 0xFFFFFFFF) or (next().toLong() shl 32)

    fun read(): Frame {
        val scrollTop = nextLong()
        val scrollLeft = next()
        val isLate = nextFlag()
        val rowsCount = next()
        val cursorsCount = next()
        val rows = List(rowsCount) { row() }
        val cursors = List(cursorsCount) { Cursor(next(), next(), nextFlag()) }
        return Frame(rows.immutable(), cursors.immutable(), isLate, scrollTop, scrollLeft)
    }

    private fun row(): Row {
        val length = next()
        val text = letters.substring(used, used + length)
        used += length
        val line = next()
        val isFirst = nextFlag()
        val y = next()
        val height = next()
        val left = nextFloat()
        val width = nextFloat()
        val stamp = nextLong()
        val piecesCount = next()
        val marksCount = next()
        val selectionsCount = next()
        val pieces = List(piecesCount) { piece(text) }
        val marks = List(marksCount) { RowMark(next(), next(), next(), nextFlag(), nextFlag(), nextFlag()) }
        val selections = List(selectionsCount) { RowSelection(next(), next(), nextFlag(), nextFlag()) }
        return Row(
            text, line, isFirst, y, height, left, width, pieces.immutable(), marks.immutable(), selections.immutable(), stamp,
        )
    }

    private fun piece(text: String): Piece {
        val start = next()
        val end = next()
        val colour = colours[next()] as String
        val level = next()
        val isAlone = nextFlag()
        val looks = List(next()) { next() }
        return Piece(text.substring(start, end), start, colour, looks.immutable(), level, isAlone)
    }

    // From Java a list of Kotlin has `add`.
    private fun <T> List<T>.immutable(): List<T> = java.util.Collections.unmodifiableList(this)
}

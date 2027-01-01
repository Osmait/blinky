package io.github.osmait.blinky

/** The width in pixels of a letter, which may have several `Char`, with the font of a mark. */
public fun interface Measure {
    public fun widthOf(letter: String, font: Int): Float
}

/** How large the screen and the letters are. [cells] and [pixels] make one. */
public data class Look(
    val width: Int,
    val height: Int,
    val rowHeight: Int,
    /** Zero is a terminal: a letter takes one cell, or two if it is wide. */
    val letterWidth: Float,
    /** Where a long line goes on in another row: [NO_WRAP], [WRAP_AT_WIDTH], or a column if it comes before the width. */
    val wrap: Int = NO_WRAP,
    val wrapIndent: WrapIndent = WrapIndent.SAME,
    /** How many stay between the cursor and the ends of the screen. */
    val rowsAround: Int = 0,
    val flags: Set<ViewFlag> = setOf(ViewFlag.PAST_LAST_LINE),
) {
    init {
        require(width in SIZES && height in SIZES && rowHeight in SIZES) { "a size is from 1 to 65,535" }
        require(letterWidth >= 0) { "a letter has some width" }
        require(wrap == NO_WRAP || wrap == WRAP_AT_WIDTH || wrap in SIZES) { "a column is from 1 to 65,535" }
        require(rowsAround >= 0) { "a count is not negative" }
    }

    /** The same one, with the long lines in several rows, at the width of the screen or at a column before it. */
    @JvmOverloads
    public fun wrapped(column: Int = WRAP_AT_WIDTH): Look = copy(wrap = column)

    /** The same one, for a screen of another size. */
    public fun resized(width: Int, height: Int): Look = copy(width = width, height = height)

    internal val isTerminal: Boolean get() = letterWidth == 0f

    internal fun numbers(isMeasured: Boolean): IntArray {
        val measures = if (isMeasured) ViewFlag.MEASURES_LETTERS.number else 0
        return intArrayOf(
            width, height, rowHeight, if (wrap == NO_WRAP) 0 else 1, maxOf(wrap, 0), wrapIndent.number, rowsAround,
            flagsOf(flags) { it.number } or measures,
        )
    }

    public companion object {
        public const val NO_WRAP: Int = -1
        public const val WRAP_AT_WIDTH: Int = 0
        private val SIZES = 1..65_535

        /** A terminal: all is counted in cells. */
        @JvmStatic
        public fun cells(columns: Int, rows: Int): Look = Look(columns, rows, 1, 0f)

        /** A window. `letterWidth` is the one of a letter of a font where all have the same one. */
        @JvmStatic
        public fun pixels(width: Int, height: Int, rowHeight: Int, letterWidth: Float): Look {
            require(letterWidth > 0) { "a letter has some width" }
            return Look(width, height, rowHeight, letterWidth)
        }
    }
}

/** What is under the mouse. A [Command] takes `place`, `visible` and `aside`. */
public data class Hit(
    val place: Int,
    val line: Int,
    /** The column on the screen, which may be after the end of the line. */
    val visible: Int,
    val aside: Int,
    /** After the last letter of its row. */
    val isPastRow: Boolean,
    /** Under the last line. */
    val isPastEnd: Boolean,
)

/** Where a place is: from the left of the text, and from the top of the screen. */
public data class Spot(val left: Int, val y: Int, val height: Int)

/** How large everything is, for the bars. */
public data class Extent(
    val scrollTop: Long,
    val scrollLeft: Int,
    val height: Long,
    val width: Int,
    val rows: Int,
    /** The rows of a page. */
    val page: Int,
    val rowsSeen: Int,
)

/** One letter of a row, as a person sees it, and where it goes. */
public data class Letter(val text: String, val left: Float, val right: Float)

/**
 * What is seen of an editor. Each editor has one: close it before making another one.
 *
 * `measure` is for a font where letters have several widths: it is called once for each letter, until [fontChanged].
 */
public class View @JvmOverloads constructor(
    /** The one that it shows. */
    public val editor: Editor,
    look: Look,
    measure: Measure? = null,
) : AutoCloseable {
    private val isMeasured = measure != null
    private val handle: Handle = Handle(Kind.VIEW, editor.handle.guard)

    init {
        require(!isMeasured || !look.isTerminal) { "a terminal does not measure: its letters have cells" }
        handle.measurer = measure
        val numbers = look.numbers(isMeasured)
        editor.handle.use { address ->
            this@View.handle.start { viewOpen(address, numbers, look.letterWidth, isMeasured) }
            view = this@View.handle
        }
    }

    override fun toString(): String = "View($editor)"

    /** What has to be painted now. */
    public fun frame(): Frame = FrameReader(handle.use { viewFrame(it) }).read()

    public var look: Look = look
        set(look) {
            require(look.isTerminal == field.isTerminal) { "a view of cells does not become one of pixels: make another one" }
            val numbers = look.numbers(isMeasured)
            handle.use { viewLookSet(it, numbers, look.letterWidth) }
            field = look
        }

    /** Forgets every width that `measure` gave. */
    public fun fontChanged(): Unit = handle.use { viewFontChanged(it) }

    // Moving --------------------------------------------------------------------------------------

    public val extent: Extent
        get() {
            val all = handle.use { viewInfo(it) }
            return Extent(
                all[0], all[1].toInt(), all[2], all[3].toInt(), all[4].toInt(), all[5].toInt(), all[6].toInt(),
            )
        }

    /** Pixels, or rows and columns of a terminal. More than there is goes to the end. */
    @JvmOverloads
    public fun scrollTo(top: Long, left: Int = 0): Unit = handle.use { viewScroll(it, top, left) }

    @JvmOverloads
    public fun scrollBy(down: Int, right: Int = 0) {
        val now = extent
        scrollTo(now.scrollTop + down, now.scrollLeft + right)
    }

    /** Moves until a part of the text, or a place, is seen. */
    @JvmOverloads
    public fun reveal(start: Int, end: Int = start, where: Reveal = Reveal.NEAREST): Unit =
        handle.use { viewReveal(it, start, end, where.number) }

    // Places --------------------------------------------------------------------------------------

    /** What is at a point of the screen. Outside of it, the nearest. */
    public fun hit(x: Int, y: Int): Hit {
        val all = handle.use { viewHit(it, x, y) }
        return Hit(all[0], all[1], all[2], all[3], all[4] != 0, all[5] != 0)
    }

    /** Where a place of the text is, as for a list next to the cursor. It may be out of the screen. */
    public fun spot(place: Int): Spot {
        val (left, y, height) = handle.use { viewBox(it, place) }
        return Spot(left, y, height)
    }

    /** Where each letter of a row goes. [StaleException] if the row is not on the screen now. */
    public fun letters(row: Row): List<Letter> {
        val all = handle.use { viewLetters(it, row.stamp, row.text) }
        return List(all.size / 4) {
            val text = row.text.substring(all[it * 4], all[it * 4 + 1])
            Letter(text, Float.fromBits(all[it * 4 + 2]), Float.fromBits(all[it * 4 + 3]))
        }
    }

    /** Where a place of the text of a row is, as [Cursor.at]. [StaleException] as [letters]. */
    public fun leftOf(row: Row, at: Int): Float = handle.use { viewLeftOf(it, row.stamp, row.text, at) }

    // Its end -------------------------------------------------------------------------------------

    public val isClosed: Boolean get() = handle.isClosed

    override fun close(): Unit = handle.close {
        viewClose(it)
        editor.handle.view = null
    }

    /** The `blk_view *`, for [Raw]. It is good until this object is closed. */
    public val raw: Long get() = handle.use { viewRaw(it) }
}

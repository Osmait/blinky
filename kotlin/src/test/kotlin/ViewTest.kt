import io.github.osmait.blinky.*
import kotlin.test.*

/** What is painted, with cells and with a font that measures. */
class ViewTest {
    private fun viewOf(text: String, look: Look, language: String? = null, measure: Measure? = null) =
        View(Editor(Document(text, language)), look, measure)

    private val cells = Look.cells(20, 5)
    private val pixels = Look.pixels(200, 100, 20, 8f)

    @Test
    fun rows() {
        val view = viewOf("é = [漢]\nb", cells, "python")
        while (!view.editor.rest()) {} // The pairs of brackets are for later.
        val frame = view.frame()
        assertEquals(listOf("é = [漢]", "b"), frame.rows.map { it.text })
        val first = frame.rows[0]
        assertEquals(first.text, first.pieces.joinToString("") { it.text })
        for (piece in first.pieces) {
            assertEquals(piece.text, first.text.substring(piece.start, piece.start + piece.text.length))
        }
        val bracket = first.pieces.first { it.text == "[" }
        assertEquals(Triple(4, 0, false), Triple(bracket.start, bracket.level, bracket.isAlone))
        assertTrue(bracket.colour.startsWith("delimiter"))
        assertEquals(8f, first.width)
        assertEquals(Triple(1, 1, true), Triple(frame.rows[1].y, frame.rows[1].line, frame.rows[1].isFirst))
        assertEquals(7f, view.leftOf(first, 6))
        assertEquals(first.text.map { it.toString() }, view.letters(first).map { it.text })
        assertEquals(Letter("漢", 5f, 7f), view.letters(first)[5])
    }

    @Test
    fun anEmojiAndAZero() {
        val view = viewOf("a😀b\u0000c", cells)
        val row = view.frame().rows[0]
        assertEquals("a😀b\u0000c", row.text)
        assertEquals(listOf("a", "😀", "b", "\u0000", "c"), view.letters(row).map { it.text })
        assertEquals(3f, view.leftOf(row, 3))
        for (place in listOf(-1, 2, 7)) assertFailsWith<IllegalArgumentException> { view.leftOf(row, place) }
    }

    @Test
    fun whatIsOverTheText() {
        val view = viewOf("(é)\n(b)\nc", cells, "python")
        val editor = view.editor
        editor.document.mark(1, 6, 7)
        editor.document.mark(1, 2, MarkStyle(9, setOf(Paint.TEXT)))
        editor.selections = listOf(Selection(0, 5), Selection(8))
        val frame = view.frame()
        val (first, second) = frame.rows
        val mark = first.marks.single()
        assertEquals(Triple(1, 3, 7), Triple(mark.start, mark.end, mark.look))
        assertTrue(mark.starts && !mark.ends)
        assertEquals(listOf(9), first.pieces.single { it.text == "é" }.looks)
        fun numbers(row: Row) = row.selections.map { listOf(it.start, it.end, it.isMain, it.goesOn) }
        assertEquals(listOf(listOf(0, 3, true, true)), numbers(first))
        assertEquals(listOf(listOf(0, 1, true, false)), numbers(second))
        assertEquals(
            listOf(Triple(1, 1, true), Triple(2, 0, false)),
            frame.cursors.map { Triple(it.row, it.at, it.isMain) },
        )
        editor.moveTo(0)
        while (!editor.rest()) {}
        assertEquals(2, view.frame().rows[0].marks.count { it.look == RowMark.BRACKET_MATCH })
        assertFailsWith<UnsupportedOperationException> { (frame.rows as MutableList<Row>).clear() }
    }

    @Test
    fun findIsPainted() {
        val view = viewOf("one one", cells)
        view.editor.find("one").next()
        val looks = view.frame().rows[0].marks.map { it.look }.toSet()
        assertEquals(setOf(RowMark.FOUND, RowMark.FOUND_CURRENT), looks)
    }

    @Test
    fun aFrameIsGoodForEver() {
        val view = viewOf("one\ntwo", cells)
        val frame = view.frame()
        val (first, second) = frame.rows
        view.editor.type("x")
        // The row that changed is another one, and the other one is the same.
        assertEquals(second.stamp, view.frame().rows[1].stamp)
        assertEquals(1f, view.leftOf(second, 1))
        assertFailsWith<StaleException> { view.letters(first) }
        view.close()
        assertEquals(listOf("one", "two"), frame.rows.map { it.text })
    }

    @Test
    fun aRowOfAnotherView() {
        val document = Document("one")
        val (one, two) = List(2) { View(Editor(document), cells) }
        val rows = listOf(one, two).map { it.frame().rows[0] }
        assertEquals(1f, one.leftOf(rows[0], 1))
        assertFailsWith<StaleException> { one.leftOf(rows[1], 1) }
    }

    @Test
    fun moving() {
        val view = viewOf((0 until 100).joinToString("\n"), Look.cells(10, 5))
        view.scrollTo(50)
        assertEquals("50", view.frame().rows[0].text)
        view.scrollBy(-10)
        assertEquals(40, view.frame().scrollTop)
        view.scrollTo(-5)
        assertEquals(0, view.extent.scrollTop)
        view.scrollTo(Long.MAX_VALUE)
        assertEquals("99", view.frame().rows[0].text)
        val place = view.editor.document.place(30, 0)
        view.reveal(place, where = Reveal.CENTER)
        assertEquals(2, view.spot(place).y)
        val hit = view.hit(1, 2)
        assertEquals(Triple(place + 1, 30, false), Triple(hit.place, hit.line, hit.isPastEnd))
        assertFailsWith<IllegalArgumentException> { view.spot(9999) }
    }

    @Test
    fun looks() {
        val view = viewOf("one two three", Look.cells(6, 5).wrapped())
        assertEquals(listOf("one ", "two ", "three"), view.frame().rows.map { it.text })
        assertEquals(listOf(true, false, false), view.frame().rows.map { it.isFirst })
        val narrow = viewOf("one two three", Look.cells(80, 5).wrapped(4))
        assertEquals(listOf("one ", "two ", "thre", "e"), narrow.frame().rows.map { it.text })
        view.look = Look.cells(80, 5)
        assertEquals(1, view.frame().rows.size)
        assertEquals(80, view.look.width)
        assertFailsWith<IllegalArgumentException> { view.look = pixels }
        val wrong = listOf<() -> Look>(
            { Look.cells(0, 1) }, { Look.cells(1, 70_000) }, { Look.pixels(1, 1, 0, 1f) }, { Look.pixels(1, 1, 1, 0f) },
            { Look.pixels(1, 1, 1, Float.NaN) }, { cells.wrapped(-7) },
        )
        for (one in wrong) assertFailsWith<IllegalArgumentException> { one() }
    }

    @Test
    fun measuring() {
        val asked = mutableListOf<String>()
        val view = viewOf("ié👩‍👩‍👧i", pixels) { letter, _ ->
            asked += letter
            mapOf("i" to 3.5f, "é" to 7.25f, "👩‍👩‍👧" to 20f)[letter] ?: 8f
        }
        val row = view.frame().rows[0]
        assertEquals(listOf(0f, 3.5f, 10.75f, 30.75f), view.letters(row).map { it.left })
        assertEquals(34.25f, row.width)
        assertEquals(1, asked.count { it == "i" })
        view.fontChanged()
        view.frame()
        assertEquals(2, asked.count { it == "i" })
        assertEquals(2, view.hit(11, 5).place)
    }

    @Test
    fun whatMeasuresMayFail() {
        class Mine : Exception()
        // An editor too: if lines wrap, its commands go up and down over what is measured.
        val broken = viewOf("é\né", pixels.wrapped()) { _, _ -> throw Mine() }
        assertFailsWith<Mine> { broken.frame() }
        broken.editor.moveTo(1)
        assertFailsWith<Mine> { broken.editor.run(Do.DOWN) }
        for (width in listOf(-1f, Float.NaN, Float.POSITIVE_INFINITY, 1e9f)) {
            assertFailsWith<IllegalArgumentException>("$width") { viewOf("é", pixels) { _, _ -> width }.frame() }
        }
        assertFailsWith<IllegalArgumentException> { viewOf("é", cells) { _, _ -> 1f } }
    }
}

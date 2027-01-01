import io.github.osmait.blinky.*
import kotlin.random.Random
import kotlin.test.*

// What takes one, two, three and four bytes, what is painted together, and a zero, which JNI gives
// in another way.
internal val LETTERS =
    listOf("a", "b", " ", "\n", "é", "漢", "😀", "👩‍👩‍👧", "e\u0301", "\u0000", "\t", "ﷺ", "\u2028")

internal fun Random.text(letters: Int): String = List(nextInt(letters + 1)) { LETTERS.random(this) }.joinToString("")

/** The text: places against a `String`, edits, undo, marks and files. */
class DocumentTest {
    private fun compare(document: Document, text: String) {
        assertEquals(text, document.text)
        assertEquals(text.length, document.length)
        val lines = text.split("\n")
        assertEquals(lines, List(document.lineCount, document::line))
    }

    private fun isPlace(text: String, place: Int) =
        place == 0 || place == text.length || !(text[place - 1].isHighSurrogate() && text[place].isLowSurrogate())

    private fun comparePlaces(document: Document, text: String) {
        for (place in 0..text.length) {
            if (!isPlace(text, place)) {
                assertFailsWith<IllegalArgumentException> { document.position(place) }
                continue
            }
            val before = text.substring(0, place)
            val start = before.lastIndexOf('\n') + 1
            val position = Position(before.count { it == '\n' }, place - start)
            assertEquals(position, document.position(place))
            assertEquals(place, document.place(position.line, position.column))
            val bytes = before.substring(start).toByteArray().size
            assertEquals(Position(position.line, bytes), document.position(place, Encoding.UTF8))
            assertEquals(place, document.place(position.line, bytes, Encoding.UTF8))
            val all = before.toByteArray().size.toLong()
            assertEquals(all, document.byteOf(place))
            assertEquals(place, document.placeOfByte(all))
        }
    }

    @Test
    fun placesAreTheOnesOfAString() {
        for (seed in 0 until 30) {
            val chance = Random(seed)
            var text = chance.text(60)
            val document = Document(text)
            val undone = mutableListOf(text)
            fun place(): Int = generateSequence { chance.nextInt(text.length + 1) }.first { isPlace(text, it) }
            repeat(20) {
                val (start, end) = listOf(place(), place()).sorted()
                val written = chance.text(6)
                assertEquals(text.substring(start, end), document.textIn(start, end))
                if (document.edit(start, end, written)) {
                    text = text.replaceRange(start, end, written)
                    undone += text
                }
                compare(document, text)
            }
            comparePlaces(document, text)
            while (document.undo()) assertContains(undone, document.text)
            assertEquals(undone[0], document.text)
            while (document.redo()) {}
            assertEquals(text, document.text)
        }
    }

    @Test
    fun searching() {
        val text = "é aé 😀é AÉ é"
        val document = Document(text)
        val found = document.search("é")
        assertEquals(text.indices.filter { text[it] == 'é' }, found.map { it.start })
        assertTrue(found.all { text.substring(it.start, it.end) == "é" && it.length == 1 })
        assertEquals(2, document.search("é", wholeWords = true).size) // As Monaco: 😀é is a word.
        assertEquals(2, document.search("aé", ignoreCase = true).size)
    }

    @Test
    fun whatIsNotAPlaceIsLoud() {
        val document = Document("a😀b")
        for (place in listOf(-1, 2, 5, Int.MAX_VALUE, Int.MIN_VALUE)) {
            assertFailsWith<IllegalArgumentException>("$place") { document.position(place) }
        }
        for ((start, end) in listOf(-1 to 0, 0 to 5, 1 to 0, 0 to 2)) {
            assertFailsWith<IllegalArgumentException> { document.textIn(start, end) }
            assertFailsWith<IllegalArgumentException> { document.edit(start, end, "x") }
        }
        assertFailsWith<IllegalArgumentException> { document.placeOfByte(3) }
        assertFailsWith<IllegalArgumentException> { document.placeOfByte(-1) }
        assertFailsWith<IllegalArgumentException> { document.place(0, 5) }
        assertFailsWith<IllegalArgumentException> { document.line(1) }
        assertFailsWith<IllegalArgumentException> { document.line(-1) }
        // Half of an emoji is not a text, in any place where one goes.
        for (half in listOf("\uD83D", "\uDE00", "\uDE00\uD83D", "a\uD83Db")) {
            assertFailsWith<IllegalArgumentException> { Document(half) }
            assertFailsWith<IllegalArgumentException> { document.edit(0, 0, half) }
            assertFailsWith<IllegalArgumentException> { document.search(half) }
            assertFailsWith<IllegalArgumentException> { Editor(document).use { it.type(half) } }
        }
        assertEquals("a😀b", document.text)
    }

    @Test
    fun files() {
        val file = "\uFEFFone\r\ntwo\r\n".toByteArray()
        val document = Document(file)
        assertEquals("one\ntwo\n", document.text)
        assertEquals("\r\n", document.newline)
        assertContentEquals(file, document.toByteArray())
        document.newline = "\n"
        assertContentEquals("\uFEFFone\ntwo\n".toByteArray(), document.toByteArray())
        assertFailsWith<IllegalArgumentException> { document.newline = "\r" }
        assertFalse(document.replacedInvalid)
        val invalid = Document(byteArrayOf(97, -1, 0, 98))
        assertTrue(invalid.replacedInvalid)
        assertEquals("a\uFFFD\u0000b", invalid.text)
        assertEquals("", Document(ByteArray(0)).text)
    }

    @Test
    fun languages() {
        assertContains(Languages.all(), "kotlin")
        assertEquals("rust", Languages.ofFile("a/main.rs"))
        assertEquals("python", Languages.ofFile("run", "#!/usr/bin/env python3\nx"))
        assertNull(Languages.ofFile("a.nothing"))
        assertNull(Languages.ofFile("a.nothing", "x".repeat(5000)))
        val document = Document("x", "json")
        assertEquals("json", document.language)
        document.language = null
        assertNull(document.language)
        assertContains(assertFailsWith<IllegalArgumentException> { document.language = "kotln" }.message!!, "kotln")
        assertFailsWith<IllegalArgumentException> { Document("", "kotln") }
    }

    @Test
    fun editsGoTogether() {
        val document = Document("one two one")
        assertTrue(document.edit(listOf(Edit(8, 11, "1"), Edit(0, 3, "1"), Edit(3, 3, "a"), Edit(3, 3, "b"))))
        assertEquals("1ab two 1", document.text)
        assertTrue(document.undo())
        assertEquals("one two one", document.text)
        assertFailsWith<IllegalArgumentException> { document.edit(listOf(Edit(0, 3, ""), Edit(2, 4, ""))) }
        assertFalse(document.edit(emptyList()))
        assertEquals("one two one", document.text)
    }

    @Test
    fun versions() {
        val document = Document("é")
        val (version, content) = document.version to document.content
        assertFalse(document.canUndo)
        document.edit(1, 1, "😀")
        assertEquals(listOf(Change(1, 1, 3)), document.changes())
        assertTrue(document.canUndo)
        assertNotEquals(content, document.content)
        document.undo()
        assertEquals(content, document.content)
        assertNotEquals(version, document.version)
        assertTrue(document.canRedo)
        assertFalse(document.undo())
    }

    @Test
    fun marks() {
        val document = Document("😀 one two")
        val mark = document.mark(3, 6, 7)
        val style = MarkStyle(8, setOf(Paint.TEXT), setOf(Decoration.WHOLE_LINE), owner = 3, grows = true)
        val grows = document.mark(3, 6, style)
        document.edit(6, 6, "s")
        document.edit(0, 0, "漢")
        assertEquals(Range(4, 7), mark.range)
        assertEquals(Range(4, 8), grows.range)
        document.clearMarks(3)
        assertNull(grows.range)
        assertFalse(grows.remove())
        assertTrue(mark.remove())
        assertNull(mark.range)
        assertFailsWith<IllegalArgumentException> { document.mark(0, 1, RowMark.FOUND) }
    }

    @Test
    fun aSnapshotDoesNotChange() {
        Document("one\r\ntwoé".toByteArray()).use { document ->
            document.snapshot().use { snapshot ->
                document.edit(0, 3, "1")
                assertEquals("one\ntwoé", snapshot.text)
                assertContentEquals("one\r\ntwoé".toByteArray(), snapshot.toByteArray())
                assertEquals("twoé", snapshot.line(1))
                assertEquals(Range(4, 8), snapshot.lineRange(1))
                assertEquals(listOf(Range(7, 8)), snapshot.search("é"))
                assertEquals(2, snapshot.lineCount)
            }
            assertEquals("1\ntwoé", document.text)
        }
    }

    @Test
    fun itGrows() {
        val document = Document("", limits = Limits(room = 1))
        val part = "0123456789é\n".repeat(1000)
        repeat(60) { document.edit(document.length, document.length, part) }
        assertEquals(part.repeat(60), document.text)
        assertTrue(document.undo())
        assertFailsWith<IllegalArgumentException> { Limits(cursors = -1) }
    }
}

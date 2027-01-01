import io.github.osmait.blinky.*
import kotlin.test.*

/** Commands, cursors, settings, folds and find. */
class EditorTest {
    private fun editorOf(text: String, language: String? = null, limits: Limits = Limits.USUAL) =
        Editor(Document(text, language, limits))

    private val Editor.text get() = document.text

    @Test
    fun typing() {
        val editor = editorOf("fun f() {\n    pass", "kotlin")
        editor.moveTo(9)
        assertTrue(editor.type("\nif x["))
        assertEquals("fun f() {\n    if x[]\n    pass", editor.text)
        while (editor.undo()) {}
        assertEquals("fun f() {\n    pass", editor.text)
        assertTrue(editor.redo())
        val other = editorOf("")
        other.type("a😀漢")
        assertEquals(Selection(4), other.selection)
        other.run(Do.LEFT, 1, select = true)
        assertEquals(Selection(4, 3), other.selection)
        assertEquals(Range(3, 4), other.selection.range)
        other.run(Do.DELETE_LEFT)
        other.run(Do.DELETE_LEFT)
        assertEquals("a", other.text)
    }

    @Test
    fun severalCursors() {
        val editor = editorOf("one\ntwo\nthree")
        editor.selections = listOf(Selection(0), Selection(4), Selection(13, 8))
        assertEquals(listOf(Selection(0), Selection(4), Selection(13, 8)), editor.selections)
        editor.type("é")
        assertEquals("éone\nétwo\né", editor.text)
        assertFailsWith<IllegalArgumentException> { editor.selections = emptyList() }
        assertFailsWith<IllegalArgumentException> { editor.selection = Selection(99) }
        assertEquals(3, editor.selections.size)
        val few = editorOf("a\nb\nc", limits = Limits(cursors = 2))
        assertFailsWith<LimitReachedException> { few.selections = listOf(Selection(0), Selection(2), Selection(4)) }
    }

    @Test
    fun clipboard() {
        val editor = editorOf("é one\ntwo")
        assertEquals("é one\n", editor.copied().text)
        assertTrue(editor.copied().isWholeLine)
        val line = editor.cut()
        assertEquals("two", editor.text)
        editor.paste(line)
        assertEquals("é one\ntwo", editor.text)
        editor.selections = listOf(Selection(0, 1), Selection(6, 9))
        val copied = editor.copied()
        assertEquals("é\ntwo", copied.text)
        assertEquals(listOf("é", "two"), copied.texts)
        val other = editorOf("\n")
        other.selections = listOf(Selection(0), Selection(1))
        other.paste(copied)
        assertEquals("é\ntwo", other.text)
        other.paste("x")
        assertEquals("éx\ntwox", other.text)
    }

    @Test
    fun wordsAndWays() {
        val editor = editorOf("one two")
        editor.run(Command(Do.WORD_RIGHT).apply { word = Word.END; select = true })
        assertEquals(Selection(0, 3), editor.selection)
        assertEquals(Range(4, 7), editor.wordAt(5))
        assertNull(editorOf("  ").wordAt(1))
        editor.run(Command(Do.MOVE_TO).apply { place = 5 })
        assertEquals(Selection(5), editor.selection)
        assertFailsWith<IllegalArgumentException> { editor.run(Do.DOWN, -1) }
    }

    @Test
    fun anInputMethod() {
        val editor = editorOf("")
        editor.run(Do.COMPOSE_START)
        editor.compose("に")
        editor.compose("日本", before = 1)
        editor.run(Do.COMPOSE_END)
        assertEquals("日本", editor.text)
    }

    @Test
    fun editsOfTheApp() {
        val editor = editorOf("a b a")
        editor.moveTo(5)
        assertTrue(editor.edit(listOf(Edit(4, 5, "long"), Edit(0, 1, "long"))))
        assertEquals("long b long", editor.text)
        assertEquals(Selection(11), editor.selection)
        editor.undo()
        assertEquals("a b a", editor.text)
        assertEquals(Selection(5), editor.selection)
    }

    @Test
    fun settings() {
        val editor = editorOf("\tone\n\ttwo\n")
        assertTrue(editor.settings.tabs)
        val before = editor.settings
        editor.configure {
            tabSize = 2
            tabs = false
            closeBrackets = Close.NEVER
        }
        assertEquals(before.copy(tabSize = 2, tabs = false, closeBrackets = Close.NEVER), editor.settings)
        editor.moveTo(0)
        editor.type("(")
        assertEquals("(\tone", editor.document.line(0))
        editor.settings = before
        assertEquals(before, editor.settings)
        editor.configure { readOnly = true }
        assertFalse(editor.type("x"))
        assertFalse(editor.edit(listOf(Edit(0, 1, ""))))
        assertFailsWith<IllegalArgumentException> { editor.configure { tabSize = 99_999 } }
        // Every one goes to the core and comes back.
        editor.settings = before
        for (all in Setting.entries.filter { it !in listOf(Setting.TABS, Setting.READ_ONLY, Setting.OVERTYPE) }) {
            val one = before.copy(others = setOf(all))
            editor.settings = one
            assertEquals(one, editor.settings)
        }
    }

    @Test
    fun folds() {
        val editor = editorOf("a = [\n    1,\n]\nb = 1\n", "python")
        while (!editor.rest()) {}
        assertEquals(FoldState.OPEN, editor.foldAt(0))
        assertEquals(FoldState.NONE, editor.foldAt(3))
        assertTrue(editor.toggleFold(0))
        assertEquals(FoldState.CLOSED, editor.foldAt(0))
        assertTrue(editor.unfoldAll())
        assertTrue(editor.foldAll())
        assertTrue(editor.fold(Fold.UNFOLD, 0))
        assertEquals(FoldState.OPEN, editor.foldAt(0))
    }

    @Test
    fun find() {
        val editor = editorOf("😀 One one\nzone")
        val find = editor.find("one", "1")
        assertEquals(listOf(Range(3, 6), Range(7, 10), Range(12, 15)), find.matches)
        assertEquals(3, find.count)
        assertTrue(find.next())
        assertEquals(0, find.at)
        assertEquals(Range(3, 6), editor.selection.range)
        find.previous()
        assertEquals(2, find.at)
        editor.moveTo(0)
        editor.type("one ")
        assertEquals(4, find.count)
        find.go(1)
        assertEquals(Range(7, 10), editor.selection.range)
        assertTrue(find.replace())
        assertEquals("one 😀 1 one\nzone", editor.text)
        assertTrue(find.replaceAll())
        assertEquals("1 😀 1 1\nz1", editor.text)
        assertEquals(0, find.count)
        editor.undo()
        assertEquals(2, editor.find("one", options = setOf(FindOption.WHOLE_WORDS)).count)
        assertEquals(0, editor.find("ONE", options = setOf(FindOption.MATCH_CASE)).count)
        val words = editor.find("o(n)e", "$1", setOf(FindOption.REGEX))
        assertTrue(words.isValid)
        assertTrue(words.selectAll())
        assertEquals(3, editor.selections.size)
        words.replaceAll()
        assertEquals("n 😀 1 n\nzn", editor.text)
        assertFalse(editor.find("(", options = setOf(FindOption.REGEX)).isValid)
        words.close()
        assertEquals(0, words.count)
        assertEquals(emptyList(), words.matches)
        assertFalse(words.next())
    }
}

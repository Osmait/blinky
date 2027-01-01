import io.github.osmait.blinky.*
import java.lang.ref.WeakReference
import java.util.concurrent.atomic.AtomicReference
import kotlin.concurrent.thread
import kotlin.random.Random
import kotlin.test.*

/** What an app may do wrong: each one is an exception, and never a wrong read of memory. */
class SafetyTest {
    private val cells = Look.cells(20, 5)

    @AfterTest
    fun memoryAgain() = Library.memoryLimit(Long.MAX_VALUE)

    /** What it throws in another thread, or `null`. */
    private fun inThread(call: () -> Unit): Throwable? {
        val thrown = AtomicReference<Throwable>()
        thread { runCatching(call).onFailure(thrown::set) }.join()
        return thrown.get()
    }

    /** Collects until what the package has is `bytes` again. */
    private fun collectTo(bytes: Long) {
        repeat(200) {
            System.gc()
            Left.takeOut()
            if (Library.memoryTaken() == bytes) return
            Thread.sleep(10)
        }
        assertEquals(bytes, Library.memoryTaken())
    }

    /** What stays for ever, and nothing of the tests before. */
    private fun taken(): Long {
        Document("languages stay for ever", "kotlin").close()
        var last = -1L
        repeat(3) {
            System.gc()
            Thread.sleep(20)
            Left.takeOut()
            last = Library.memoryTaken()
        }
        return last
    }

    // Ends ----------------------------------------------------------------------------------------

    @Test
    fun nothingIsUsedAfterItsEnd() {
        val document = Document("one", "kotlin")
        val mark = document.mark(0, 1, 1)
        val editor = Editor(document)
        val find = editor.find("o")
        val view = View(editor, cells)
        val row = view.frame().rows[0]
        val snapshot = document.snapshot()
        for (one in listOf(view, editor, snapshot, document)) {
            one.close()
            one.close() // Twice is nothing.
        }
        assertTrue(view.isClosed && editor.isClosed && snapshot.isClosed && document.isClosed)
        val calls = listOf<() -> Any?>(
            { document.text }, { document.length }, { document.edit(0, 0, "x") }, { document.raw }, { document.snapshot() },
            { document.adopt() }, { Editor(document) }, { mark.range }, { snapshot.text }, { snapshot.search("o") },
            { snapshot.toByteArray() }, { editor.type("x") }, { editor.selections }, { editor.raw }, { View(editor, cells) },
            { find.count }, { view.frame() }, { view.letters(row) }, { view.raw }, { view.look = cells },
        )
        for ((number, call) in calls.withIndex()) assertFailsWith<ClosedException>("call $number") { call() }
        assertContains(document.toString(), "closed")
    }

    @Test
    fun nothingEndsBeforeWhatUsesIt() {
        val document = Document("one")
        val editor = Editor(document)
        val view = View(editor, cells)
        assertFailsWith<BusyException> { document.close() }
        assertFailsWith<BusyException> { editor.close() }
        assertFailsWith<BusyException> { View(editor, cells) }
        assertEquals("one", view.frame().rows[0].text) // The one that was there goes on.
        view.close()
        View(editor, cells).close()
        editor.close()
        val snapshot = document.snapshot()
        assertFailsWith<BusyException> { document.close() }
        snapshot.close()
        document.close()
    }

    private fun forgetSome() {
        repeat(20) {
            val document = Document("one", "kotlin")
            val view = View(Editor(document), cells)
            view.frame()
            view.editor.find("o")
            document.snapshot()
        }
    }

    @Test
    fun whoForgetsToClose() {
        val before = taken()
        repeat(5) {
            forgetSome()
            collectTo(before)
        }
    }

    private fun knowsItsView(): WeakReference<View> {
        val known = mutableListOf<View>()
        val view = View(Editor(Document("one")), Look.pixels(90, 90, 9, 9f)) { _, _ -> 8f * known.size }
        known += view
        view.frame()
        return WeakReference(view)
    }

    @Test
    fun aFunctionThatKnowsItsView() {
        val before = taken()
        val view = knowsItsView()
        collectTo(before)
        assertNull(view.get())
    }

    @Test
    fun anEditorKeepsItsView() {
        val editor = Editor(Document("é\né"))
        var asked = 0
        fun open() {
            View(editor, Look.pixels(90, 90, 9, 9f).wrapped()) { _, _ -> 8f.also { asked += 1 } }
        }
        open()
        System.gc()
        Thread.sleep(20)
        editor.moveTo(1)
        assertTrue(editor.run(Do.DOWN))
        assertTrue(asked > 0)
    }

    // Threads -------------------------------------------------------------------------------------

    @Test
    fun aDocumentIsOfOneThread() {
        val document = Document("one")
        val editor = Editor(document)
        val view = View(editor, cells)
        val calls = listOf<() -> Any?>(
            { document.text }, { document.edit(0, 0, "x") }, { document.close() }, { document.snapshot() }, { Editor(document) },
            { editor.type("x") }, { editor.close() }, { view.frame() }, { view.close() },
        )
        for ((number, call) in calls.withIndex()) {
            assertIs<WrongThreadException>(inThread { call() }, "call $number")
        }
        assertEquals("one", document.text)
    }

    @Test
    fun adopting() {
        val document = Document("one")
        val editor = Editor(document)
        val error = inThread {
            document.adopt()
            editor.type("x")
        }
        assertNull(error)
        assertFailsWith<WrongThreadException> { editor.type("y") }
        document.adopt()
        assertEquals("xone", document.text)
    }

    /** Several that take it from each other: only one is inside, and the text is always one that somebody wrote. */
    @Test
    fun adoptingAtOnce() {
        val document = Document("")
        val editor = Editor(document)
        val written = java.util.concurrent.atomic.AtomicInteger()
        val wrong = AtomicReference<Throwable>()
        val threads = List(4) {
            thread {
                repeat(3000) {
                    try {
                        document.adopt()
                        editor.type("é")
                        written.incrementAndGet()
                    } catch (_: WrongThreadException) {
                    } catch (_: BusyException) {
                    } catch (error: Throwable) {
                        wrong.set(error)
                    }
                }
            }
        }
        threads.forEach(Thread::join)
        assertNull(wrong.get())
        document.adopt()
        assertEquals("é".repeat(written.get()), document.text)
    }

    /** One of the JVM, which is in another one of the system after it waits. Only JDK 21 and later have them. */
    @Test
    fun aVirtualThread() {
        val start = runCatching { Thread::class.java.getMethod("startVirtualThread", Runnable::class.java) }.getOrNull()
        if (start == null) {
            println("SKIPPED: this JDK has no virtual threads")
            return
        }
        val wrong = AtomicReference<Throwable>()
        val threads = List(50) { number ->
            val work = Runnable {
                runCatching {
                    Document("$number").use { document ->
                        Editor(document).use { editor ->
                            repeat(20) {
                                editor.type("é")
                                Thread.sleep(1)
                            }
                        }
                        assertEquals("é".repeat(20) + number, document.text)
                    }
                }.onFailure(wrong::set)
            }
            start.invoke(null, work) as Thread
        }
        threads.forEach(Thread::join)
        wrong.get()?.let { throw it }
    }

    @Test
    fun aSnapshotIsOfAll() {
        val text = "one é two\n".repeat(20_000)
        val document = Document(text)
        val editor = Editor(document)
        val wrong = AtomicReference<Throwable>()
        val snapshots = List(4) { document.snapshot() }
        val threads = snapshots.map { snapshot ->
            thread {
                runCatching {
                    repeat(10) {
                        assertEquals(20_000, snapshot.search("é").size)
                        assertEquals(text, snapshot.text)
                    }
                }.onFailure(wrong::set)
            }
        }
        while (threads.any(Thread::isAlive)) editor.type("é")
        assertNull(wrong.get())
    }

    /** Many threads in one snapshot, and one that closes it: Busy while they read, and Closed after. */
    @Test
    fun closingASnapshotThatIsRead() {
        val text = "one é two\n".repeat(20_000)
        var wasBusy = 0
        repeat(10) {
            val snapshot = Document(text).snapshot()
            val wrong = AtomicReference<Throwable>()
            val threads = List(3) {
                thread {
                    try {
                        while (true) {
                            val start = System.nanoTime()
                            assertEquals(20_000, snapshot.search("é").size)
                            // If they never rest, there is always one that reads.
                            Thread.sleep((System.nanoTime() - start) / 1_000_000 + 1)
                        }
                    } catch (_: ClosedException) {
                    } catch (error: Throwable) {
                        wrong.set(error)
                    }
                }
            }
            while (!snapshot.isClosed) {
                try {
                    snapshot.close()
                } catch (_: BusyException) {
                    wasBusy += 1
                    Thread.sleep(1)
                }
            }
            threads.forEach(Thread::join)
            assertNull(wrong.get())
        }
        assertTrue(wasBusy > 0)
    }

    // In the middle -------------------------------------------------------------------------------

    /** The function that measures is called in the middle of a frame, and may do anything. */
    @Test
    fun theDocumentIsBusy() {
        val document = Document("é")
        val editor = Editor(document)
        var view: View? = null
        var found = 0
        val calls = listOf<() -> Any?>(
            { document.text }, { document.edit(0, 1, "") }, { document.close() }, { document.adopt() }, { editor.type("x") },
            { view?.frame() ?: throw BusyException("none yet") }, { view?.close() ?: throw BusyException("none yet") },
        )
        view = View(editor, Look.pixels(90, 90, 9, 9f)) { _, _ ->
            for (call in calls) {
                assertFailsWith<BusyException> { call() }
                found += 1
            }
            System.gc()
            8f
        }
        assertEquals("é", view.frame().rows[0].text)
        assertTrue(found > 0)
    }

    @Test
    fun anotherDocumentIsFree() {
        val other = Document("")
        View(Editor(Document("é")), Look.pixels(90, 90, 9, 9f)) { letter, _ ->
            other.edit(0, 0, letter)
            8f
        }.frame()
        assertContains(other.text, "é")
    }

    // Any order -----------------------------------------------------------------------------------

    /** Everything, in any order, with places that are wrong and memory that ends. */
    private class Everything(private val chance: Random) {
        val documents = mutableListOf(Document("é\n", "kotlin"))
        val editors = mutableListOf<Editor>()
        val views = mutableListOf<View>()
        val snapshots = mutableListOf<Snapshot>()
        var rows = emptyList<Row>()

        fun text() = List(chance.nextInt(6)) { listOf("a", "(", "]", "\"", " ", "\n", "\t", "é", "漢", "😀", "\u0000", "\uD83D")
            .random(chance).takeIf { it != "\uD83D" || chance.nextInt(20) == 0 } ?: "x" }.joinToString("")

        fun place() = listOf(0, 1, 2, 5, 9, chance.nextInt(40), -1, Int.MAX_VALUE).random(chance)

        fun look(): Look {
            val look = if (chance.nextBoolean()) Look.cells(chance.nextInt(1, 30), chance.nextInt(1, 9))
            else Look.pixels(chance.nextInt(1, 300), 90, 9, 8f)
            return listOf(look, look.wrapped(), look.wrapped(7)).random(chance)
        }

        fun measure(letter: String): Float {
            if (chance.nextInt(20) == 0) all.random(chance)()
            return letter.length * 7.5f
        }

        fun command() = Command(Do.entries.random(chance)).also {
            it.text = text()
            it.place = place()
            it.from = place()
            it.word = Word.entries.random(chance)
            if (chance.nextInt(4) == 0) it.texts = List(chance.nextInt(4)) { text() }
        }

        val all: List<() -> Unit> = listOf(
            { documents += Document(text().repeat(3), listOf(null, "kotlin", "json").random(chance)) },
            { editors += Editor(documents.random(chance)) },
            { snapshots += documents.random(chance).snapshot() },
            {
                val look = look()
                val editor = editors.random(chance)
                views += if (look.letterWidth > 0) View(editor, look) { letter, _ -> measure(letter) } else View(editor, look)
            },
            { rows = views.random(chance).frame().rows },
            { rows = views.random(chance).frame().rows },
            { listOf(editors, views, snapshots).random(chance).removeLast() },
            { if (documents.size > 1) documents.removeAt(chance.nextInt(documents.size)) },
            { listOf<List<AutoCloseable>>(documents, editors, views, snapshots).random(chance).random(chance).close() },
            {
                val document = documents.random(chance)
                thread {
                    runCatching { document.adopt() }
                    runCatching(all.random(chance))
                }.join()
                document.adopt()
            },
            { Library.memoryLimit(Library.memoryTaken() + chance.nextInt(200_000)) },
            { Library.memoryLimit(Long.MAX_VALUE) },
            {
                val options = if (chance.nextBoolean()) setOf(FindOption.REGEX) else emptySet()
                val find = editors.random(chance).find(text(), text(), options)
                listOf(find::next, find::replace, find::replaceAll, find::selectAll).random(chance)()
                find.matches
            },
            { documents.random(chance).edit(place(), place(), text()) },
            { documents.random(chance).undo() },
            { documents.random(chance).mark(place(), place(), MarkStyle(1, grows = true)).range },
            { documents.random(chance).toByteArray() },
            { documents.random(chance).changes() },
            { snapshots.random(chance).text },
            { snapshots.random(chance).search(text()) },
            { editors.random(chance).type(text()) },
            { editors.random(chance).type(text()) },
            { editors.random(chance).run(command()) },
            { editors.random(chance).run(command()) },
            { editors.random(chance).selections = listOf(Selection(place()), Selection(place(), place())) },
            { editors.random(chance).cut() },
            { editors.random(chance).edit(listOf(Edit(place(), place(), text()), Edit(place(), place(), text()))) },
            { editors.random(chance).undo() },
            { editors.random(chance).toggleFold(place()) },
            { editors.random(chance).foldAt(place()) },
            { editors.random(chance).rest() },
            { editors.random(chance).configure { tabSize = chance.nextInt(9) } },
            { views.random(chance).letters(rows.random(chance)) },
            { views.random(chance).leftOf(rows.random(chance), place()) },
            { views.random(chance).hit(place() % 99, place() % 99) },
            { views.random(chance).spot(place()) },
            { views.random(chance).look = look() },
            { views.random(chance).fontChanged() },
        )
    }

    private fun runSeed(seed: Int) {
        val chance = Random(seed)
        val everything = Everything(chance)
        repeat(400) {
            try {
                everything.all.random(chance)()
            } catch (_: BlinkyException) {
            } catch (_: IllegalArgumentException) {
            } catch (_: OutOfMemoryError) {
            } catch (_: NoSuchElementException) { // There is none of that kind yet.
            }
        }
    }

    @Test
    fun anyOrder() {
        val before = taken()
        for (seed in 0 until 60) {
            runSeed(seed)
            Library.memoryLimit(Long.MAX_VALUE)
            if (seed % 20 == 19) collectTo(before)
        }
    }

    @Test
    fun noMemory() {
        val document = Document("one", "kotlin")
        val view = View(Editor(document), cells)
        view.frame()
        Library.memoryLimit(0)
        assertFailsWith<OutOfMemoryError> { Document("x".repeat(1000)) }
        for (call in listOf<() -> Any?>({ Editor(document) }, { document.snapshot() })) {
            val error = runCatching(call).exceptionOrNull()
            assertTrue(error is OutOfMemoryError || error is LimitReachedException, "$error")
        }
        assertFailsWith<OutOfMemoryError> { document.textIn(0, 1) }
        Library.memoryLimit(Long.MAX_VALUE)
        assertEquals("one", view.frame().rows[0].text)
    }

    /** Each error of the bridge is one of its own, and what nobody knows says its number. */
    @Test
    fun errors() {
        fun name(result: Int) = runCatching { Errors.raise(result) }.exceptionOrNull()!!::class.simpleName
        assertEquals("OutOfMemoryError", name(Raw.BLK_OUT_OF_MEMORY))
        assertEquals("SnapshotHoldsMemoryException", name(Raw.BLK_SNAPSHOT_HOLDS_MEMORY))
        assertEquals("UnsupportedException", name(Raw.BLK_UNSUPPORTED))
        assertContains(runCatching { Errors.raise(-77) }.exceptionOrNull()!!.message!!, "-77")
    }
}

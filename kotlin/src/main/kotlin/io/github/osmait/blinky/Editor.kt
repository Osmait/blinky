package io.github.osmait.blinky

/** From where it started to where its cursor is, which may be before. If both are one, it is empty. */
public data class Selection(val anchor: Int, val cursor: Int) {
    public constructor(place: Int) : this(place, place)

    val range: Range get() = Range(minOf(anchor, cursor), maxOf(anchor, cursor))

    val isEmpty: Boolean get() = anchor == cursor
}

/** What goes to the clipboard. [Editor.paste] takes it back. */
public class Copied internal constructor(
    public val text: String,
    /** The one of each selection, if there are several. */
    public val texts: List<String>,
    /** Nothing was selected, so it is the line of the cursor. */
    public val isWholeLine: Boolean,
) {
    override fun toString(): String = text
}

/**
 * A command with all that it may need. [Editor.run] takes it, and most need nothing.
 *
 * ```
 * editor.run(Command(Do.DROP).apply { place = to; from = start })
 * ```
 */
public class Command(public val kind: Do) {
    /** What is written. */
    public var text: String = ""

    /** One for each cursor, as what was copied from several. */
    public var texts: List<String> = emptyList()

    /** How many times it moves. */
    public var count: Int = 0

    /** Shift. */
    public var select: Boolean = false

    /** The rest that changes in it. */
    public var how: Set<How> = emptySet()

    /** Where the mouse is. */
    public var place: Int = 0

    /** Where it went down, for `Do.DROP`. */
    public var from: Int = 0

    /** The one of a [Hit]. */
    public var visible: Int = 0

    /** The one of a [Hit]. */
    public var aside: Int = 0

    /** For the commands of words. */
    public var word: Word? = null

    /** For `Do.CASE`. */
    public var case: Case? = null

    /** For `Do.LINE_COMMENT`. */
    public var comment: Comment? = null

    internal fun numbers(): IntArray {
        require(count >= 0 && visible >= 0 && aside >= 0) { "a count is not negative" }
        val way = word?.number ?: case?.number ?: comment?.number ?: 0
        val flags = flagsOf(how) { it.number } or (if (select) How.SELECTING.number else 0)
        return intArrayOf(kind.number, flags, way, count, place, from, visible, aside, 0, 0, 0)
    }
}

/** How an editor edits. [Editor.configure] changes some of them. */
public data class Settings(
    val tabSize: Int = 4,
    /** Indentation is tabs, and not blanks. */
    val tabs: Boolean = false,
    val readOnly: Boolean = false,
    val overtype: Boolean = false,
    val autoIndent: Indent = Indent.FULL,
    val closeBrackets: Close = Close.BY_LANGUAGE,
    val closeQuotes: Close = Close.BY_LANGUAGE,
    val closeComments: Close = Close.BY_LANGUAGE,
    val surround: Surround = Surround.BY_LANGUAGE,
    val multiPaste: Paste = Paste.SPREAD,
    val cursorsLimit: Int = 10_000,
    /** The rest of what is on or off. */
    val others: Set<Setting> = emptySet(),
) {
    /** The same ones, to change some of them. */
    public class Changes internal constructor(from: Settings) {
        public var tabSize: Int = from.tabSize
        public var tabs: Boolean = from.tabs
        public var readOnly: Boolean = from.readOnly
        public var overtype: Boolean = from.overtype
        public var autoIndent: Indent = from.autoIndent
        public var closeBrackets: Close = from.closeBrackets
        public var closeQuotes: Close = from.closeQuotes
        public var closeComments: Close = from.closeComments
        public var surround: Surround = from.surround
        public var multiPaste: Paste = from.multiPaste
        public var cursorsLimit: Int = from.cursorsLimit
        public var others: Set<Setting> = from.others

        internal fun made() = Settings(
            tabSize, tabs, readOnly, overtype, autoIndent, closeBrackets, closeQuotes, closeComments, surround, multiPaste,
            cursorsLimit, others,
        )
    }

    /** What [Editor.configure] takes: `{ tabSize = 2 }`, and from Java `s -> s.setTabSize(2)`. */
    public fun interface Change {
        public fun Changes.change()
    }

    internal fun numbers(): IntArray {
        require(tabSize >= 0 && cursorsLimit >= 0) { "a size is not negative" }
        var flags = flagsOf(others) { it.number }
        if (tabs) flags = flags or Setting.TABS.number
        if (readOnly) flags = flags or Setting.READ_ONLY.number
        if (overtype) flags = flags or Setting.OVERTYPE.number
        return intArrayOf(
            flags, tabSize, autoIndent.number, closeBrackets.number, closeQuotes.number, closeComments.number, surround.number,
            multiPaste.number, cursorsLimit,
        )
    }

    internal companion object {
        private val NAMED = setOf(Setting.TABS, Setting.READ_ONLY, Setting.OVERTYPE)

        fun of(all: IntArray): Settings {
            val on = Setting.entries.filterTo(mutableSetOf()) { all[0] and it.number != 0 }
            fun close(number: Int) = Close.entries.first { it.number == number }
            return Settings(
                all[1], Setting.TABS in on, Setting.READ_ONLY in on, Setting.OVERTYPE in on,
                Indent.entries.first { it.number == all[2] }, close(all[3]), close(all[4]), close(all[5]),
                Surround.entries.first { it.number == all[6] }, Paste.entries.first { it.number == all[7] }, all[8], on - NAMED,
            )
        }
    }
}

/** What an editor knows of a fold that starts in a line. */
public enum class FoldState { NONE, OPEN, CLOSED }

/** Who writes in a document. A document may have several, with other cursors. */
public class Editor(
    /** Where it writes. */
    public val document: Document,
) : AutoCloseable {
    internal val handle: Handle = Handle(Kind.EDITOR, document.handle.guard)

    init {
        document.handle.use { address -> this@Editor.handle.start { editorOpen(address) } }
    }

    override fun toString(): String = "Editor($document)"

    // Commands ------------------------------------------------------------------------------------

    /**
     * Runs a command, `count` times if it moves, and with Shift if it is to `select`. `false` if there was nothing to do, as undo
     * at the start.
     */
    @JvmOverloads
    public fun run(command: Do, count: Int = 0, select: Boolean = false): Boolean = run(
        Command(command).also {
            it.count = count
            it.select = select
        },
    )

    /** The same, for a command that needs something else. */
    public fun run(command: Command): Boolean {
        val numbers = command.numbers()
        return handle.use { editorRun(it, numbers, command.text, command.texts.toTypedArray()) }
    }

    /** What a person types. Enter is `"\n"`, which indents, and a bracket brings the other one. */
    public fun type(text: String): Boolean = run(
        Command(Do.TYPE).also {
            it.text = text
            it.how = setOf(How.KEYBOARD)
        },
    )

    /** What comes from the clipboard, of another app. */
    public fun paste(text: String): Boolean = paste(Copied(text, emptyList(), false))

    /** What [copied] or [cut] gave. */
    public fun paste(copied: Copied): Boolean = run(
        Command(Do.PASTE).also {
            it.text = copied.text
            it.texts = copied.texts
            it.how = if (copied.isWholeLine) setOf(How.KEYBOARD, How.WHOLE_LINE_TEXT) else setOf(How.KEYBOARD)
        },
    )

    /** What is selected, or the line of the cursor if nothing is. */
    public fun copied(): Copied {
        val (parts, lines) = handle.use { editorCopied(it) }
        parts as Array<*>
        lines as IntArray
        val texts = parts.mapIndexed { index, text -> if (lines[index] != 0) "$text\n" else "$text" }
        return Copied(texts.joinToString("\n"), if (texts.size > 1) texts else emptyList(), lines.size == 1 && lines[0] != 0)
    }

    /** The same, and takes it away. */
    public fun cut(): Copied = copied().also { run(Do.CUT) }

    /**
     * What an input method writes, between `Do.COMPOSE_START` and `Do.COMPOSE_END`. It goes in place of what is `before` and `after`
     * each cursor, and the cursor ends `moved` from its end.
     */
    @JvmOverloads
    public fun compose(text: String, before: Int = 0, after: Int = 0, moved: Int = 0): Boolean {
        require(before >= 0 && after >= 0) { "a count is not negative" }
        val numbers = intArrayOf(Do.COMPOSE.number, How.KEYBOARD.number, 0, 0, 0, 0, 0, 0, before, after, moved)
        return handle.use { editorRun(it, numbers, text, emptyArray()) }
    }

    /**
     * Changes of the app, as a rename, with the places of before all of them. They are one step of undo, and the cursors go with their
     * text. `false` also if the editor is read-only: [Document.edit] is for that.
     */
    public fun edit(edits: Collection<Edit>): Boolean {
        val sorted = sortedEdits(edits)
        return handle.use { editorEdit(it, placesOf(sorted), textsOf(sorted)) }
    }

    /** `false` if there is nothing to undo. */
    public fun undo(): Boolean = run(Do.UNDO)

    public fun redo(): Boolean = run(Do.REDO)

    // Cursors -------------------------------------------------------------------------------------

    /** The main one is the first. */
    public var selections: List<Selection>
        get() {
            val all = handle.use { editorSelections(it) }
            return List(all.size / 2) { Selection(all[it * 2], all[it * 2 + 1]) }
        }
        set(selections) {
            require(selections.isNotEmpty()) { "an editor has one cursor at least" }
            val places = IntArray(selections.size * 2) {
                if (it % 2 == 0) selections[it / 2].anchor else selections[it / 2].cursor
            }
            handle.use { editorSelect(it, places) }
        }

    /** The main one. Setting it takes the others away. */
    public var selection: Selection
        get() = selections[0]
        set(selection) {
            selections = listOf(selection)
        }

    /** Puts one cursor there. */
    public fun moveTo(place: Int) {
        selection = Selection(place)
    }

    /** The word that touches a place, or `null`. */
    public fun wordAt(place: Int): Range? = handle.use { editorWord(it, place) }?.let(::rangeOf)

    // Settings ------------------------------------------------------------------------------------

    /** The ones of its text at the start: if it has tabs, they are tabs. */
    public var settings: Settings
        get() = Settings.of(handle.use { editorSettings(it) })
        set(settings) {
            val numbers = settings.numbers()
            handle.use { editorSettingsSet(it, numbers) }
        }

    /** Changes some settings: `editor.configure { tabSize = 2 }`. */
    public fun configure(change: Settings.Change) {
        val changes = Settings.Changes(settings)
        with(change) { changes.change() }
        settings = changes.made()
    }

    /** If a person writes here. It has the focus at the start. */
    public fun focus(hasFocus: Boolean): Unit = handle.use { editorFocus(it, hasFocus) }

    /**
     * Some milliseconds of what is left for when nobody types, as colours that are far away. `true` when there is nothing left. After
     * it, there may be something new to paint.
     */
    public fun rest(): Boolean = handle.use { editorRest(it) }

    // Folds ---------------------------------------------------------------------------------------

    /** The fold that starts in a line. They are looked for in [rest], so before it there is none. */
    public fun foldAt(line: Int): FoldState = FoldState.entries[handle.use { editorFoldAt(it, line) }]

    /** A command of folds, where the cursors are. */
    public fun fold(command: Fold): Boolean = handle.use { editorFold(it, command.number, -1) }

    /** A command of folds, only for the one that starts in a line. */
    public fun fold(command: Fold, line: Int): Boolean {
        require(line >= 0) { "a line is not negative" }
        return handle.use { editorFold(it, command.number, line) }
    }

    public fun toggleFold(line: Int): Boolean = fold(Fold.TOGGLE, line)

    public fun foldAll(): Boolean = fold(Fold.FOLD_ALL)

    public fun unfoldAll(): Boolean = fold(Fold.UNFOLD_ALL)

    // Find ----------------------------------------------------------------------------------------

    /** The box of find of a person. A second call changes what the first one searches. */
    @JvmOverloads
    public fun find(text: String, replacement: String = "", options: Set<FindOption> = FindOption.USUAL): Find {
        val flags = flagsOf(options) { it.number }
        handle.use { editorFind(it, flags, text, replacement) }
        return Find(this)
    }

    // Its end -------------------------------------------------------------------------------------

    public val isClosed: Boolean get() = handle.isClosed

    /** [BusyException] if it has a view that is not closed. */
    override fun close(): Unit = handle.close { editorClose(it) }

    /** The `blk_editor *`, for [Raw]. It is good until this object is closed. */
    public val raw: Long get() = handle.use { editorRaw(it) }
}

/** How [Editor.find] searches. */
public enum class FindOption(internal val number: Int) {
    /** It is an expression of JavaScript. */
    REGEX(Raw.BLK_FINDING_REGEX),
    WHOLE_WORDS(Raw.BLK_FINDING_WHOLE_WORD),
    MATCH_CASE(Raw.BLK_FINDING_MATCHING_CASE),

    /** The replacement has the case of what was there. */
    KEEP_CASE(Raw.BLK_FINDING_KEEPING_CASE),

    /** After the last one comes the first one. */
    LOOP(Raw.BLK_FINDING_LOOPING),
    ;

    public companion object {
        @JvmField public val USUAL: Set<FindOption> = setOf(LOOP)
    }
}

/**
 * What an editor searches now. It follows the text: after a change there are other matches.
 *
 * The view paints them as marks, with [RowMark.FOUND] and [RowMark.FOUND_CURRENT].
 */
public class Find internal constructor(private val editor: Editor) : AutoCloseable {
    private fun state(): IntArray = editor.handle.use { editorFindState(it) } ?: intArrayOf(0, 0, 0)

    /** How many there are. */
    public val count: Int get() = state()[0]

    /** Which one is selected, from zero, or -1. */
    public val at: Int get() = state()[1] - 1

    /** `false` if it is not an expression, or not all of it yet. */
    public val isValid: Boolean get() = state()[2] == 0

    /** Where they are. If there are more than 19,999, the first ones. */
    public val matches: List<Range> get() = rangesOf(editor.handle.use { editorFindMatches(it) })

    private fun run(command: Int, index: Int = 0): Boolean = editor.handle.use { editorFindDo(it, command, index) }

    /** Selects the next one. */
    public fun next(): Boolean = run(Raw.BLK_FINDING_NEXT)

    public fun previous(): Boolean = run(Raw.BLK_FINDING_PREVIOUS)

    /** Selects one by its number, from zero. */
    public fun go(index: Int): Boolean = run(Raw.BLK_FINDING_GO, index)

    /** Replaces the one that is selected, and goes to the next one. If none is, it only goes. */
    public fun replace(): Boolean = run(Raw.BLK_FINDING_REPLACE)

    /** Replaces all, in one step of undo. */
    public fun replaceAll(): Boolean = run(Raw.BLK_FINDING_REPLACE_ALL)

    /** A cursor in each one. */
    public fun selectAll(): Boolean = run(Raw.BLK_FINDING_SELECT_ALL)

    /** Nothing is searched any more, by nobody that has it. */
    override fun close(): Unit = editor.handle.use { editorFindEnd(it) }
}

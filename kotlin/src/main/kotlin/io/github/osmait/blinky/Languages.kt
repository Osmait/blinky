package io.github.osmait.blinky

/** The languages that the package has. */
public object Languages {
    private val names: List<String> by lazy {
        Library.load()
        Library.languages().asList()
    }

    /** The names of all, as `"kotlin"`. */
    @JvmStatic
    public fun all(): List<String> = names

    /** The one of a file by its name, or by the first line of its text. `null` if none is known. Nobody opens it. */
    @JvmStatic
    @JvmOverloads
    public fun ofFile(path: String, text: String = ""): String? {
        val number = numberOfFile(path, text)
        return if (number < 0) null else names[number]
    }

    internal fun numberOfFile(path: String, text: String): Int {
        Library.load()
        val end = text.indexOf('\n')
        // Half of an emoji after so many letters is not something to stop for.
        val line = if (end in 0..LINE_MAX) text.substring(0, end) else if (text.length <= LINE_MAX) text else ""
        return Library.languageOf(path, line)
    }

    internal fun numberOf(language: String?): Int {
        if (language == null || language == "plaintext") return -1
        val number = names.indexOf(language)
        require(number >= 0) { "no language is called \"$language\": Languages.all() has all of them" }
        return number
    }

    internal fun nameOf(number: Int): String? = names.getOrNull(number)

    private const val LINE_MAX = 1000
}

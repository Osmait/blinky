/** Types, undoes, and prints what is on the screen with its colours. It needs `blinky`: docs/guide/kotlin.md. */

import io.github.osmait.blinky.Do
import io.github.osmait.blinky.Document
import io.github.osmait.blinky.Editor
import io.github.osmait.blinky.Frame
import io.github.osmait.blinky.Languages
import io.github.osmait.blinky.Look
import io.github.osmait.blinky.View

// A theme says some starts of the names, as `keyword`, and the longest one is the good one.
private val theme =
    mapOf("keyword" to 35, "identifier" to 39, "string" to 32, "number" to 33, "comment" to 90, "delimiter" to 36)

private fun paint(frame: Frame) {
    for (row in frame.rows) {
        print("\u001b[90m${"%3d".format(row.line + 1)}\u001b[0m ")
        for (piece in row.pieces) {
            val start = theme.keys.filter(piece.colour::startsWith).maxByOrNull { it.length }
            print("\u001b[${theme[start] ?: 39}m${piece.text}")
        }
        println("\u001b[0m")
    }
    for (cursor in frame.cursors) println("a cursor in row ${cursor.row + 1}, after ${cursor.at} letters\n")
}

fun main() {
    val document = Document("fun greet(name: String) {\n    println(name)\n}\n", Languages.ofFile("Greet.kt"))
    val editor = Editor(document)
    val view = View(editor, Look.cells(60, 10))

    // Each key is a command, or a text that is typed.
    editor.run(Do.DOWN)
    editor.run(Do.END)
    editor.type("\nif (name == \"Zoë 🎈\") {")
    editor.type("\nreturn // Enter indents")
    paint(view.frame())

    while (editor.undo()) {
        // Until there is nothing more.
    }
    paint(view.frame())
}

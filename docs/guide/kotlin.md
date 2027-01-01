# In Kotlin and Java

From nothing to an editor in an app of the JVM. It needs a JDK 17 or later for Gradle, CMake 3.25 or later, and a compiler of C, `gcc` or
`clang`: the package compiles the library by itself, and at run time it only needs Kotlin's own library. What it makes runs from Java 11.

In a new folder, `settings.gradle.kts` says where the package is:

```kts
rootProject.name = "app"

sourceControl {
    gitRepository(uri("https://github.com/Osmait/blinky.git")) {
        producesModule("io.github.osmait:blinky")
        rootDir = "kotlin"
    }
}
```

And `build.gradle.kts` asks for it:

```kts
plugins {
    kotlin("jvm") version "2.4.0"
    application
}

repositories { mavenCentral() }

dependencies { implementation("io.github.osmait:blinky") { version { branch = "main" } } }

application { mainClass = "AppKt" }
```

This is the whole of `src/main/kotlin/App.kt`. It opens a text, types in it, draws it and saves it:

<!-- kotlin
package page
-->
```kotlin
import io.github.osmait.blinky.*

fun main() {
    val text = "fun greet() {\n    print(\"hi\")\n}\n" // Or the bytes of a file.
    val document = Document(text, Languages.ofFile("Greet.kt"))
    val editor = Editor(document)
    val view = View(editor, Look.cells(40, 5)) // Columns and rows.

    // What a person does: each key is a command, or a text that is typed.
    editor.run(Do.DOWN)
    editor.run(Do.END)
    editor.type("\nif (ready(") // Enter indents, and each bracket brings the other one.
    editor.run(Do.LEFT, count = 6, select = true) // With Shift.

    // What goes on the screen, row by row.
    val frame = view.frame()
    for (row in frame.rows) {
        print("${row.line + 1} ")
        for (piece in row.pieces) {
            print(if (piece.colour.startsWith("keyword")) "*${piece.text}*" else piece.text)
        }
        println()
    }
    for (cursor in frame.cursors) {
        val row = frame.rows[cursor.row]
        println("a cursor at ${row.line + 1}, ${view.leftOf(row, cursor.at).toInt() + 1}")
    }

    // What goes in the file, with the line endings that it had.
    println("${document.toByteArray().size} bytes")
}
```

`gradle run` prints this. The first time it compiles the library, which takes a minute:

```output
1 *fun* greet() {
2     print("hi")
3     *if* (ready())
4 }
5 
a cursor at 3, 9
49 bytes
```

From Java 24 on, the JVM warns about any library in C. `applicationDefaultJvmArgs = listOf("--enable-native-access=ALL-UNNAMED")`, inside of
`application`, says that this one is wanted.

With a copy of the repository next to the app, `includeBuild("blinky/kotlin")` in `settings.gradle.kts` goes in place of `sourceControl`, and
the dependency has no `version`.

## From Java

It is the same one. What Kotlin has as a property is a `get`, and what may be left out has another constructor or method:

<!-- java
package page;
-->
```java
import io.github.osmait.blinky.*;

public class App {
    public static void main(String[] args) {
        try (Document document = new Document("int a;\n", "java");
                Editor editor = new Editor(document);
                View view = new View(editor, Look.cells(40, 5))) {
            editor.run(Do.END);
            editor.type(" // Zoë 🎈");
            editor.configure(settings -> settings.setTabSize(2));
            for (Row row : view.frame().getRows()) System.out.println(row.getText());
        }
    }
}
```

<!-- output
int a; // Zoë 🎈

-->

## A window

An app with a window takes `Look.pixels(width, height, rowHeight, letterWidth)`. If the letters of its font have several widths, it also gives
`View` a function that measures one, which is called once for each letter. It draws a frame when something changed, and when it has nothing
to do it calls `editor.rest()` until that is `true`: far colours, the pairs of brackets, folds, and how high the text is.

<!-- kotlin
fun window() {
-->
```kotlin
val look = Look.pixels(600, 400, 20, 8f)
val measured = View(Editor(Document("wide 漢")), look) { letter, _ -> if (letter == "漢") 16f else 8f }
val row = measured.frame().rows[0]
println("${measured.letters(row).map { it.left }} ${row.width}")
```
<!-- kotlin
}
-->

## Places

**A place counts what `String` counts**, so it is an index of `document.text`, and an emoji takes two. It is also what language servers count:

<!-- kotlin
fun places() {
-->
```kotlin
val notes = Document("Zoë 🎈 flies\n")
val at = notes.text.indexOf("flies")
notes.edit(at, at + 5, "lands")
println("${notes.textIn(at, at + 5)} $at ${notes.position(at)}")

// Others count in another way, and they say it: a file counts bytes.
println("${notes.byteOf(at)} ${notes.position(at, Encoding.UTF8)}")
```

A place that is not one is an `IllegalArgumentException`: after the end, negative, or in the middle of an emoji. So is a text with half of
one. A file with `\r\n` has `\n` in its `text`, and `toByteArray` writes them back.

## What an app cannot do wrong

- **A frame is a copy**. It is good after any change, for ever, and in any thread. Asking a view about a row that is not on its screen any
  more is a `StaleException`.
- **Nobody has to keep anything alive**: a view keeps its editor, and an editor its document. `close`, or `use`, gives the memory back at that
  moment. After it, everything is a `ClosedException`. Before its editors and snapshots are closed, closing a document is a `BusyException`.
- **A document is of the thread that opened it**, with its editors and views, or it is a `WrongThreadException`. `document.adopt()` takes it to
  another one, as in a coroutine that moves. To save or to search somewhere else, a `Snapshot` is for any thread:

```kotlin
notes.snapshot().use { snapshot ->
    val saving = kotlin.concurrent.thread { println(snapshot.text.trim()) }
    notes.edit(0, 3, "Ana") // It goes on.
    saving.join()
}
```

- **`false` is that there was nothing to do**, as undo at the start. What fails is an exception, and nothing changed.

Close what you open many times: what is only forgotten goes some time after the JVM collects it, and a document has at most 32 objects at once.

<!-- output
[0.0, 8.0, 16.0, 24.0, 32.0, 40.0] 56.0
lands 7 Position(line=0, column=7)
10 Position(line=0, column=10)
Zoë 🎈 lands
-->

## What it has

| It is comfortable | Where |
| --- | --- |
| Opening, reading, changing, undo, searching, saving, places, what changed, marks | `Document` |
| Every command, selections, the clipboard, input methods, folds, find and replace, settings | `Editor`, `Do`, `Find` |
| Rows, colours, brackets, selections, marks, cursors, wrapping, scroll, the mouse, any font | `View`, `Frame` |
| The text in another thread | `Snapshot` |

The rest is raw, in `Raw`, with the names of `blinky.h`: proposals, snippets, hints, zones, the ruler, text from right to left, comparing two
texts, and the modules for Vim, language servers, several people and large files. An address is a `Long`, a struct is memory of `RawMemory`,
and `raw` of each object is the address that they take. There a mistake is as in C.

```kotlin
val info = RawMemory.of(blk_document_info)
Raw.blk_document_info_get(notes.raw, RawMemory.addressOf(info))
println(info.get(blk_document_info.can_undo)) // An `uint8_t`, which its comment says.
```
<!-- kotlin
}

object Page {
    @JvmStatic
    fun main(args: Array<String>) {
        main()
        App.main(args)
        window()
        places()
    }
}
-->

<!-- output
1
-->

`gradle run -Pblinky.languages=kotlin,json -Pblinky.modules=vim` puts only those in the library, which is smaller: 3.4 MB in place of 5.3 with
these. With `includeBuild` they may be written in `blinky/kotlin/gradle.properties`, but not in the one of the app, which Gradle keeps for the app.

## In Android

`kotlin/android` is the same package as a library of Android, with the same Kotlin and the same C. **It has not been built yet**: nobody has
tried it with the NDK. It needs the NDK and CMake 3.25 or later. With a copy of the repository next to the app, in its `settings.gradle.kts`:

```kts
includeBuild("blinky/kotlin/android")
```

And the app has `implementation("io.github.osmait:blinky-android")`.

## For other computers

What Gradle makes is for the computer that made it. To give one package to several, build `kotlin/native` in each one, and put the libraries in
a folder with these names, which `-Pblinky.natives=folder` takes in place of compiling:

```sh
natives/linux-x86_64/libblinky_jni.so
natives/macos-aarch64/libblinky_jni.dylib
natives/windows-x86_64/blinky_jni.dll
```

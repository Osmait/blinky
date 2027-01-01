# 0026: A package for Kotlin and Java, in a computer and in Android

- Status: accepted on December 31, 2026
- Follows: ADR 0025, whose layer in C it shares
- Code: `kotlin/`, `bridge/`, `tools/bindings/`, `cmake/kotlin.cmake`

## Context

An app for Android, or one of a computer with Compose, Swing or a terminal, should have an editor with one line in its Gradle file.
The core is C, and the JVM and Android have only one way in common to call it: JNI.

What makes it different from Python: threads that run at the same time, a collector that comes late, a call that is cheap but where each
object made from C is dear, strings of UTF-16, and a JNI whose "UTF-8" is another one: an emoji has six bytes there, and a zero has two.

## Decision

1. **JNI, over `bridge/`**, for the JVM from Java 11 on and for Android from API 24 on. The functions of memory that Java 22 has are not in
   Android. The same C is compiled for both, by one `kotlin/native/CMakeLists.txt`.
2. **What is written from the headers is written by `tools/bindings`**: the lists of numbers as enums, and `Raw`, which is every function of
   the five headers with its C. Where each field of a struct is, is asked to the compiler of the C and not written in Kotlin, as in a phone of
   32 bits it is somewhere else.
3. **A frame is one call.** The C packs it in one list of numbers and one text, and Kotlin makes its objects from them. So a frame is a copy, and
   it is good for ever and in any thread.
4. **Strings go as UTF-16**, and are changed to UTF-8 in `kotlin/native/`, never with `GetStringUTFChars`. Half of an emoji, alone, is an
   `IllegalArgumentException`: Java would write a `?` and say nothing.
5. **The guard of a document is in Kotlin**: who has it, and if it is in the middle of a call. In Python only one thread runs, so the bridge can
   look at the document itself. Here another thread could have freed it between looking and calling. An object of the JVM cannot be
   freed while somebody has it, so it is asked first. A virtual thread is as good as any other one.
   So the bridge is told that any thread may call, one at a time, as in Swift and in Go: which one, the guard has said already.
6. **Who forgets to close** loses nothing: the collector says it with a `PhantomReference`, and the next call of any document takes it out.
   There is no thread for it, and no `Cleaner`, which Android has only since API 33. During a call the object is an argument of it,
   so nobody collects it.
7. **The C is not copied in git.** Gradle calls CMake over the repository, one level above `kotlin/`. The jar has the library of the computer that made it
   as a resource, and it is written in a temporary file when the first document is opened. In Android it is where Gradle puts them.
8. **Kotlin is only in `kotlin/` and `examples/kotlin/`**, with the tests in Java that say if it is good from there too. `tidy` refuses it elsewhere.

## How it is installed

With a dependency on the sources, which Gradle has: it clones the repository and builds `kotlin/`. It needs a JDK, a C compiler and CMake 3.25.

```kotlin
// settings.gradle.kts
sourceControl {
    gitRepository(uri("https://github.com/Osmait/blinky.git")) {
        producesModule("io.github.osmait:blinky")
        rootDir = "kotlin"
    }
}
```

An app that has the repository in a folder says `includeBuild("blinky/kotlin")`. A registry would have one jar with the libraries of all the
systems, each one made in its own: `-Pblinky.natives=folder` puts in the jar the ones that others made.

## The face

| Type | What it is |
| --- | --- |
| `Document` | The text, its undo, its colours and its marks |
| `Editor` | The cursors, the commands, the folds and the find of a document |
| `View` | The rows of an editor that are on the screen. Each editor has one |
| `Frame`, `Row`, `Piece`, ... | What is painted, copied |
| `Snapshot` | The text as it was, for any thread |
| `Raw` | Every function of the headers, with addresses. There a mistake is as in C |

- **A place is an index of a `String`**: units of UTF-16. One between the two halves of an emoji is an `IllegalArgumentException`.
- **Errors are `BlinkyException`**, and the ones of Java where it has them: `IllegalArgumentException` and `OutOfMemoryError`. Nothing to do is `false`.
- **From Java** there are no lambdas that answer `Unit`, no functions that need ten arguments, and everything has a usual name: `document.getText()`.
- **The languages and the modules are chosen** when it is built: `-Pblinky.languages=kotlin,java` and `-Pblinky.modules=vim`. All are there if nobody
  chooses.

## What was left out

- **Views of Android, Compose or Swing.** The package paints nothing.
- **Kotlin/Native and Kotlin for the web.** The first one reads `blinky.h` by itself, and for the web there is `web/`.
- **`suspend` functions.** A document is of one thread. A `Snapshot` is what goes to another one.

## What it costs

In a computer of 12 threads that was busy, with JDK 21 and the library as Gradle builds it, three times, the middle one:

| What | Takes |
| --- | --- |
| A frame of 50 rows of 120 columns, of 20,000 lines of Kotlin, copied | 0.18 ms |
| A key and its frame | 0.29 ms |
| Asking a document for its version | 0.0002 ms |
| Opening 10 MB from a `String`, and from bytes | 64 and 43 ms. Java alone takes 25 to make the bytes |

The library has 5.1 MB without its names, with all the languages and modules.

## How it is tested

- `cmake/kotlin.cmake` builds the C with our warnings and with ASan and UBSan, and runs the tests in the JVM with `-Xcheck:jni`, which looks at each
  call to it. Its C is not built for 32 bits, nor with the sanitizers for threads and for memory, which do not know the JVM: the tests of `bridge/` are.
- Any order of everything, with places that are wrong, memory that ends, threads and a function of the app that calls back, from a seed.
- `Raw` against `blk_layout_json`: every struct and every number.
- **Not tried**: Android as a whole, as there was no NDK. Its Kotlin was compiled against the classes of Android, became a DEX, and the 81 methods
  of Java that it calls are in API 24. Windows and macOS. The plugin of Kotlin for Gradle: `build.gradle.kts` ran in Gradle 9.6 with a small
  plugin in its place, which called the same compiler.

## The names

`io.github.osmait:blinky`, and the package `io.github.osmait.blinky`. The registry of Maven gives a name of `io.github` to who has the account, so it
does not need a domain. Nobody asked the registry.

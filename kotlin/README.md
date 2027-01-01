# Blinky for Kotlin and Java

The core of a code editor, for the JVM and for Android: [`docs/guide/kotlin.md`](../docs/guide/kotlin.md) starts from nothing, and
[ADR 0026](../docs/adr/0026-a-package-for-kotlin.md) says why it is as it is.

| Path | What |
| --- | --- |
| `src/main/kotlin/` | The package. `Names.kt`, `Raw.kt` and `RawStructs.kt` are written by `tools/bindings` |
| `native/` | The layer of JNI, in C, over `bridge/`. `raw.c` is written by the same tool |
| `src/test/` | Its tests, in Kotlin and in Java |
| `build.gradle.kts` | For who uses it from Gradle |
| `android/` | The same as a library of Android. **Not built yet** |

In the repository, `cmake/kotlin.cmake` builds the C with our warnings and sanitizers, and runs the tests with `kotlinc` and JUnit 4 alone:

```sh
cmake --build build/gcc --target blinky_jni kotlin_tests guide && ctest --test-dir build/gcc -R kotlin
```

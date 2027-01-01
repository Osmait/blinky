package io.github.osmait.blinky

import java.io.File
import java.nio.ByteBuffer

/** The library in C: how it is found, and what it does that is of no document. */
internal object Library {
    private const val NAME = "blinky_jni"

    @Volatile private var isLoaded = false

    /** Before anything that is `external`. A thread that comes in the middle waits. */
    fun load() {
        if (!isLoaded) {
            synchronized(this) {
                if (!isLoaded) {
                    find()
                    isLoaded = true
                }
            }
        }
    }

    // The property `blinky.library` says a file. If not it is a resource of the jar, and in Android the system has it.
    private fun find() {
        val path = System.getProperty("blinky.library")
        val name = System.mapLibraryName(NAME)
        val resource = "native/${system()}/$name"
        val bytes = Library::class.java.getResourceAsStream(resource)
        when {
            path != null -> System.load(File(path).absolutePath)
            bytes != null -> {
                // The JVM only loads files.
                val file = File.createTempFile("blinky", name)
                try {
                    bytes.use { from -> file.outputStream().use { from.copyTo(it) } }
                    System.load(file.absolutePath)
                } finally {
                    // Windows does not delete what is in use.
                    if (!file.delete()) file.deleteOnExit()
                }
            }
            else -> try {
                System.loadLibrary(NAME)
            } catch (error: UnsatisfiedLinkError) {
                throw UnsatisfiedLinkError("blinky was not built for this computer, there is no $resource: ${error.message}")
            }
        }
    }

    // As `linux-x86_64`. `kotlin/build.gradle.kts` puts it there with the same names.
    private fun system(): String {
        val name = System.getProperty("os.name").orEmpty().lowercase()
        val processor = System.getProperty("os.arch").orEmpty().lowercase()
        val system = when {
            name.startsWith("mac") -> "macos"
            name.startsWith("windows") -> "windows"
            else -> "linux"
        }
        return system + "-" + when (processor) {
            "amd64", "x86_64" -> "x86_64"
            "arm64", "aarch64" -> "aarch64"
            else -> processor
        }
    }

    @JvmStatic external fun languages(): Array<String>

    @JvmStatic external fun languageOf(path: String, firstLine: String): Int

    @JvmStatic external fun openText(text: String, language: Int, limits: IntArray, room: Long): Long

    @JvmStatic external fun openBytes(file: ByteArray, language: Int, limits: IntArray, room: Long): Long

    @JvmStatic external fun leave(kind: Int, address: Long)

    @JvmStatic external fun rawStart(type: Class<*>)

    @JvmStatic external fun layout(index: Int): IntArray

    @JvmStatic external fun allocator(): Long

    @JvmStatic external fun bufferAddress(buffer: ByteBuffer): Long

    @JvmStatic external fun bufferAt(address: Long, bytes: Long): ByteBuffer?

    @JvmStatic external fun memoryTaken(): Long

    @JvmStatic external fun memoryLimit(bytes: Long)
}

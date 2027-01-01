package io.github.osmait.blinky

import java.nio.Buffer
import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * Memory for [Raw]. A buffer lives while somebody has it, and its address is no good after that.
 *
 * ```
 * val info = RawMemory.of(blk_document_info)
 * Raw.blk_document_info_get(document.raw, RawMemory.addressOf(info))
 * val hasUndo = info.get(blk_document_info.can_undo) != 0
 * ```
 */
public object RawMemory {
    /** All zeros. */
    @JvmStatic
    public fun of(bytes: Int): ByteBuffer = ByteBuffer.allocateDirect(bytes).order(ByteOrder.nativeOrder())

    /** For a struct. If it starts with `size`, it has it, as the core wants. */
    @JvmStatic
    public fun of(struct: RawStruct): ByteBuffer {
        val memory = of(struct.bytes())
        if (struct.hasSize) memory.putInt(0, struct.bytes())
        return memory
    }

    /** The UTF-8 of a text. */
    @JvmStatic
    public fun of(text: String): ByteBuffer {
        val bytes = text.toByteArray()
        val memory = of(maxOf(bytes.size, 1))
        memory.put(bytes)
        // An old Android only has these two in `Buffer`.
        val buffer: Buffer = memory
        buffer.rewind()
        buffer.limit(bytes.size)
        return memory
    }

    /** Of one that this object made. */
    @JvmStatic
    public fun addressOf(memory: ByteBuffer): Long {
        require(memory.isDirect) { "C only sees a direct buffer" }
        Library.load()
        return Library.bufferAddress(memory)
    }

    /** The memory at an address that C gave. Nobody looks if there are so many bytes. */
    @JvmStatic
    public fun at(address: Long, bytes: Long): ByteBuffer {
        Library.load()
        return checkNotNull(Library.bufferAt(address, bytes)).order(ByteOrder.nativeOrder())
    }

    /** A `blk_allocator *`: the one of the package, for any thread. */
    @JvmStatic
    public fun allocator(): Long {
        Library.load()
        return Library.allocator()
    }
}

/** A struct of the headers: how many bytes it has, and where its fields are, as the C compiler says. */
public abstract class RawStruct internal constructor(index: Int, internal val hasSize: Boolean = false) {
    private val numbers: IntArray = run {
        Library.load()
        Library.layout(index)
    }

    /** Its `sizeof`. */
    public fun bytes(): Int = numbers[0]

    internal fun offset(field: Int): Int = numbers[field + 1]
}

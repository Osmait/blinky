import io.github.osmait.blinky.*
import kotlin.test.*

/** `Raw` is what the library has, and shares its objects with the package. */
class RawTest {
    private fun layout(): String {
        val size = Raw.blk_layout_json(0, 0)
        val memory = RawMemory.of(size.toInt())
        assertEquals(size, Raw.blk_layout_json(RawMemory.addressOf(memory), size))
        val bytes = ByteArray(size.toInt())
        memory.get(bytes)
        return String(bytes)
    }

    // The JSON of the core has one shape: `"name":{"size":8,"alignment":4,"fields":{"a":{"offset":0,...}}}`. There is no
    // reader of JSON in the JVM.
    private val structs = Regex("\"(blk_\\w+)\":\\{\"size\":(\\d+),\"alignment\":\\d+,\"fields\":\\{(.*?\\})?\\}\\}")
    private val field = Regex("\"(\\w+)\":\\{\"offset\":(\\d+)")
    private val constant = Regex("\"(BLK_\\w+)\":(-?\\d+)")

    /** Every struct and number that the core knows has the same place and the same value here. */
    @Test
    fun theLayout() {
        val json = layout().replace(Regex("\\s"), "")
        val found = structs.findAll(json).toList()
        assertTrue(found.size > 100, "${found.size} structs")
        for (match in found) {
            val (name, size, fields) = match.destructured
            val type = Class.forName("io.github.osmait.blinky.$name")
            val here = type.getField("INSTANCE").get(null) as RawStruct
            assertEquals(size.toInt(), here.bytes(), name)
            val places = field.findAll(fields).associate { it.groupValues[1] to it.groupValues[2].toInt() }
            val mine = type.fields.filter { it.type == Int::class.java }.associate { it.name.removeSuffix("_") to it.getInt(here) }
            assertEquals(places, mine, name)
        }
        val constants = constant.findAll(json).toList()
        assertTrue(constants.size > 500, "${constants.size} constants")
        for (match in constants) {
            val (name, value) = match.destructured
            val here = (Raw::class.java.getField(name).get(null) as Number).toLong()
            // The JVM has no numbers without sign.
            assertTrue(here == value.toLong() || here and 0xFFFFFFFF == value.toLong(), name)
        }
    }

    @Test
    fun theObjectsOfThePackage() {
        val document = Document("😀a")
        val editor = Editor(document)
        val view = View(editor, Look.cells(9, 9))
        val info = RawMemory.of(blk_document_info)
        assertEquals(blk_document_info.bytes(), info.getInt(blk_document_info.size))
        document.edit(0, 0, "x")
        Raw.blk_document_info_get(document.raw, RawMemory.addressOf(info))
        assertEquals(1, info.get(blk_document_info.can_undo)) // An `uint8_t`.
        assertEquals(document.raw, Raw.blk_editor_document(editor.raw))
        assertNotEquals(0, view.raw)
    }

    @Test
    fun memory() {
        val text = RawMemory.of("é\u0000😀")
        assertEquals(7, text.remaining())
        val same = RawMemory.at(RawMemory.addressOf(text), 7)
        assertEquals(text, same)
        assertFailsWith<IllegalArgumentException> { RawMemory.addressOf(java.nio.ByteBuffer.allocate(4)) }
    }
}

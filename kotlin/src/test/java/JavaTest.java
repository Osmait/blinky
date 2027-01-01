import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertThrows;
import static org.junit.Assert.assertTrue;

import io.github.osmait.blinky.ClosedException;
import io.github.osmait.blinky.Command;
import io.github.osmait.blinky.Do;
import io.github.osmait.blinky.Document;
import io.github.osmait.blinky.Edit;
import io.github.osmait.blinky.Editor;
import io.github.osmait.blinky.Find;
import io.github.osmait.blinky.Frame;
import io.github.osmait.blinky.Languages;
import io.github.osmait.blinky.Look;
import io.github.osmait.blinky.MarkStyle;
import io.github.osmait.blinky.Raw;
import io.github.osmait.blinky.RawMemory;
import io.github.osmait.blinky.Selection;
import io.github.osmait.blinky.View;
import io.github.osmait.blinky.blk_document_info;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.List;
import org.junit.Test;

/** The package from Java: nothing of Kotlin has to be seen. */
public class JavaTest {
    @Test
    public void anEditor() {
        try (Document document = new Document("int a;\n", "java");
                Editor editor = new Editor(document);
                View view = new View(editor, Look.cells(20, 5))) {
            editor.moveTo(6);
            assertTrue(editor.type("\n😀"));
            assertEquals("int a;\n😀\n", document.getText());
            assertEquals(new Selection(9), editor.getSelection());
            assertTrue(editor.run(Do.LEFT));
            assertTrue(editor.run(Do.RIGHT, 1, true));
            Command command = new Command(Do.MOVE_TO);
            command.setPlace(3);
            editor.run(command);
            editor.configure(settings -> settings.setTabSize(2));
            assertEquals(2, editor.getSettings().getTabSize());
            Frame frame = view.frame();
            assertEquals("int a;", frame.getRows().get(0).getText());
            assertEquals("keyword", frame.getRows().get(0).getPieces().get(0).getColour().split("\\.")[0]);
            document.edit(List.of(new Edit(0, 3, "long")));
            document.mark(0, 4, new MarkStyle(7));
            try (Find find = editor.find("a", "b")) {
                assertTrue(find.replaceAll());
            }
            assertTrue(editor.undo());
            assertEquals("java", Languages.ofFile("A.java"));
        }
    }

    @Test
    public void aFont() {
        Editor editor = new Editor(new Document("é"));
        View view = new View(editor, Look.pixels(100, 100, 20, 8), (letter, font) -> 9);
        assertEquals(9, view.frame().getRows().get(0).getWidth(), 0);
    }

    @Test
    public void files() {
        byte[] file = "one\r\n".getBytes(StandardCharsets.UTF_8);
        Document document = new Document(file, Languages.ofFile("a.txt"));
        assertArrayEquals(file, document.toByteArray());
        document.close();
        assertThrows(ClosedException.class, document::getText);
    }

    @Test
    public void raw() {
        Document document = new Document("a");
        ByteBuffer info = RawMemory.of(blk_document_info.INSTANCE);
        Raw.blk_document_info_get(document.getRaw(), RawMemory.addressOf(info));
        assertFalse(info.get(blk_document_info.can_undo) != 0);
    }
}

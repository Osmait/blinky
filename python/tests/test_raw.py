"""`blinky.raw` is what the library has, and shares its objects with the package."""

import ctypes
import json
import unittest

from blinky import Document, Editor, Look, View, raw


class Raw(unittest.TestCase):
    def test_the_layout(self) -> None:
        """Every struct and number that the core knows has the same place and the same value here."""
        size = raw.blk_layout_json(None, 0)
        text = ctypes.create_string_buffer(size)
        self.assertEqual(raw.blk_layout_json(text, size), size)
        layout = json.loads(text.raw)
        self.assertGreater(len(layout["structs"]), 100)
        self.assertGreater(len(layout["constants"]), 500)
        for name, struct in layout["structs"].items():
            with self.subTest(struct=name):
                here = getattr(raw, name)
                self.assertEqual(ctypes.sizeof(here), struct["size"])
                self.assertEqual(ctypes.alignment(here), struct["alignment"])
                names = [field.removesuffix("_") for field, _ in here._fields_]
                self.assertEqual(names, list(struct["fields"]))
                for (name_here, _), field in zip(here._fields_, struct["fields"].values(), strict=True):
                    self.assertEqual(getattr(here, name_here).offset, field["offset"])
        for name, value in layout["constants"].items():
            with self.subTest(constant=name):
                self.assertEqual(getattr(raw, name), value)

    def test_the_objects_of_the_package(self) -> None:
        document = Document("éa")
        editor = Editor(document)
        view = View(editor, Look.cells(9, 9))
        text = raw.blk_document_text(document.raw)
        self.assertEqual(raw.blk_text_end(text).byte, 3)
        info = raw.blk_view_info()
        self.assertEqual(info.size, ctypes.sizeof(info))
        self.assertEqual(raw.blk_editor_document(editor.raw), document.raw)
        self.assertNotEqual(view.raw, 0)
        self.assertEqual(raw.blk_result_name(raw.BLK_BUSY), b"BLK_BUSY")

    def test_a_struct_is_not_taken_for_another_one(self) -> None:
        document = Document("")
        with self.assertRaises(ctypes.ArgumentError):
            raw.blk_editor_do(Editor(document).raw, raw.blk_view_info(), None)


if __name__ == "__main__":
    unittest.main()

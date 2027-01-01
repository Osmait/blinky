"""The text: places against a `str`, edits, undo, marks and files."""

import random
import unittest

import blinky
from blinky import Decoration, Document, Edit, Encoding, Paint, Position, Range

# What takes one, two, three and four bytes, what is painted together, and a zero.
LETTERS = ["a", "b", " ", "\n", "é", "漢", "😀", "👩‍👩‍👧", "e\u0301", "\0", "\t", "ﷺ", "\u2028"]


def random_text(chance: random.Random, letters: int) -> str:
    return "".join(chance.choices(LETTERS, k=chance.randrange(letters + 1)))


class Places(unittest.TestCase):
    """A place is the index of a `str`, whatever the text has."""

    def compare(self, document: Document, text: str) -> None:
        self.assertEqual(document.text, text)
        self.assertEqual(len(document), len(text))
        lines = text.split("\n")
        self.assertEqual(document.lines, len(lines))
        self.assertEqual([document.line(line) for line in range(len(lines))], lines)

    def compare_places(self, document: Document, text: str) -> None:
        for place in range(len(text) + 1):
            before = text[:place]
            line = before.count("\n")
            column = place - (before.rfind("\n") + 1)
            self.assertEqual(document.position(place), Position(line, column))
            self.assertEqual(document.place(line, column), place)
            units = len(before[place - column :].encode("utf-16-le")) // 2
            position = document.position(place, Encoding.UTF16)
            self.assertEqual(position, Position(line, units))
            self.assertEqual(document.place(*position, Encoding.UTF16), place)
            self.assertEqual(document.byte_of(place), len(before.encode()))
            self.assertEqual(document.place_of_byte(len(before.encode())), place)

    def test_against_a_str(self) -> None:
        for seed in range(30):
            chance = random.Random(seed)
            with self.subTest(seed=seed):
                text = random_text(chance, 60)
                document = Document(text)
                undone = [text]
                for _ in range(20):
                    start = chance.randrange(len(text) + 1)
                    end = min(len(text), start + chance.randrange(8))
                    written = random_text(chance, 6)
                    if document.edit(start, end, written):
                        text = text[:start] + written + text[end:]
                        undone.append(text)
                    self.compare(document, text)
                    self.assertEqual(document.text_in(start, start), "")
                    low, high = sorted(chance.choices(range(len(text) + 1), k=2))
                    self.assertEqual(document.text_in(low, high), text[low:high])
                self.compare_places(document, text)
                while document.undo():
                    self.assertIn(document.text, undone)
                self.assertEqual(document.text, undone[0])
                while document.redo():
                    pass
                self.assertEqual(document.text, text)

    def test_search_is_the_one_of_str(self) -> None:
        text = "é aé 😀é AÉ é"
        document = Document(text)
        found = document.search("é")
        self.assertEqual([one.start for one in found], [i for i, one in enumerate(text) if one == "é"])
        for one in found:
            self.assertEqual(text[slice(*one)], "é")
        self.assertEqual(len(document.search("é", whole_words=True)), 2)  # As Monaco: 😀é is a word.
        self.assertEqual(len(document.search("aé", ignore_case=True)), 2)

    def test_what_is_not_a_place_is_loud(self) -> None:
        document = Document("a😀b")
        for place in (-1, 4, 2**70):
            with self.subTest(place=place), self.assertRaises((ValueError, OverflowError)):
                document.position(place)
        for start, end in ((-1, 0), (0, 4), (2, 1)):
            with self.subTest(start=start, end=end):
                with self.assertRaises(ValueError):
                    document.text_in(start, end)
                with self.assertRaises(ValueError):
                    document.edit(start, end, "x")
        # Bytes, and units of UTF-16, are never taken for places.
        with self.assertRaises(ValueError):
            document.place_of_byte(3)
        with self.assertRaises(ValueError):
            document.place(0, 2, Encoding.UTF16)
        with self.assertRaises(ValueError):
            document.line(1)
        with self.assertRaises(TypeError):
            document.position(1.0)  # type: ignore[arg-type]
        self.assertEqual(document.text, "a😀b")


class Documents(unittest.TestCase):
    def test_files(self) -> None:
        file = b"\xef\xbb\xbfone\r\ntwo\r\n"
        document = Document(file)
        self.assertEqual(document.text, "one\ntwo\n")
        self.assertEqual(document.newline, "\r\n")
        self.assertEqual(document.to_bytes(), file)
        document.newline = "\n"
        self.assertEqual(document.to_bytes(), b"\xef\xbb\xbfone\ntwo\n")
        with self.assertRaises(ValueError):
            document.newline = "\r"
        self.assertFalse(document.replaced_invalid)
        invalid = Document(b"a\xff\x00b")
        self.assertTrue(invalid.replaced_invalid)
        self.assertEqual(invalid.text, "a\ufffd\0b")
        with self.assertRaises(UnicodeEncodeError):
            Document("\ud800")

    def test_languages(self) -> None:
        self.assertIn("python", blinky.languages())
        self.assertEqual(blinky.language_of("a/main.rs"), "rust")
        self.assertEqual(blinky.language_of("run", "#!/usr/bin/env python3\nx"), "python")
        self.assertIsNone(blinky.language_of("a.nothing"))
        document = Document(b"x", path="a.json")
        self.assertEqual(document.language, "json")
        document.language = None
        self.assertIsNone(document.language)
        with self.assertRaisesRegex(ValueError, "pythn"):
            document.language = "pythn"
        with self.assertRaises(ValueError):
            Document("", "pythn")

    def test_edits_go_together(self) -> None:
        document = Document("one two one")
        edits = [Edit(8, 11, "1"), (0, 3, "1"), Edit(3, 3, "a"), Edit(3, 3, "b")]
        self.assertTrue(document.edit_all(edits))
        self.assertEqual(document.text, "1ab two 1")
        self.assertTrue(document.undo())
        self.assertEqual(document.text, "one two one")
        with self.assertRaises(ValueError):
            document.edit_all([(0, 3, ""), (2, 4, "")])
        self.assertFalse(document.edit_all([]))
        self.assertEqual(document.text, "one two one")

    def test_versions(self) -> None:
        document = Document("é")
        version, content = document.version, document.content
        self.assertFalse(document.can_undo)
        document.edit(1, 1, "漢")
        self.assertEqual([tuple(change) for change in document.changes()], [(1, 1, 2)])
        self.assertTrue(document.can_undo)
        self.assertNotEqual(document.content, content)
        document.undo()
        self.assertEqual(document.content, content)
        self.assertNotEqual(document.version, version)
        self.assertTrue(document.can_redo)
        self.assertFalse(document.undo())

    def test_marks(self) -> None:
        document = Document("😀 one two")
        mark = document.mark(2, 5, 7)
        grows = document.mark(2, 5, 8, owner=3, grows=True, whole_lines=True, paint=Paint.TEXT)
        document.edit(5, 5, "s")
        document.edit(0, 0, "漢")
        self.assertEqual(mark.range, Range(3, 6))
        self.assertEqual(grows.range, Range(3, 7))
        document.clear_marks(3)
        self.assertIsNone(grows.range)
        self.assertFalse(grows.remove())
        self.assertTrue(mark.remove())
        self.assertIsNone(mark.range)
        with self.assertRaises(ValueError):
            document.mark(0, 1, blinky.LOOK_FOUND)
        with self.assertRaises(blinky.Unsupported):
            document.mark(0, 1, 1, flags=Decoration(1 << 30))

    def test_a_snapshot_does_not_change(self) -> None:
        with Document(b"one\r\ntwo\xc3\xa9") as document:
            with document.snapshot() as snapshot:
                document.edit(0, 3, "1")
                self.assertEqual(snapshot.text, "one\ntwoé")
                self.assertEqual(snapshot.to_bytes(), b"one\r\ntwo\xc3\xa9")
                self.assertEqual(snapshot.line(1), "twoé")
                self.assertEqual(snapshot.search("é"), [Range(7, 8)])
                self.assertEqual(snapshot.lines, 2)
            self.assertEqual(document.text, "1\ntwoé")

    def test_it_grows(self) -> None:
        document = Document("", room=1)
        part = "0123456789é\n" * 1000
        for _ in range(60):
            document.edit(len(document), len(document), part)
        self.assertEqual(document.text, part * 60)
        self.assertTrue(document.undo())


if __name__ == "__main__":
    unittest.main()

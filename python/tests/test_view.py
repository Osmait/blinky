"""What is painted, with cells and with a font that measures."""

import unittest

from blinky import (
    LOOK_BRACKET_MATCH,
    LOOK_FOUND,
    LOOK_FOUND_CURRENT,
    Document,
    Editor,
    Frame,
    Look,
    Paint,
    Reveal,
    Stale,
    View,
)


def view_of(text: str, look: Look, language: str | None = None, measure=None) -> View:
    return View(Editor(Document(text, language)), look, measure)


class Frames(unittest.TestCase):
    def test_rows(self) -> None:
        view = view_of("é = [漢]\nb", Look.cells(20, 5), "python")
        while not view.editor.rest():  # The pairs of brackets are for later.
            pass
        frame = view.frame()
        self.assertEqual([row.text for row in frame.rows], ["é = [漢]", "b"])
        first = frame.rows[0]
        self.assertEqual("".join(piece.text for piece in first.pieces), first.text)
        for piece in first.pieces:
            self.assertEqual(first.text[piece.start : piece.start + len(piece.text)], piece.text)
        bracket = next(piece for piece in first.pieces if piece.text == "[")
        self.assertEqual((bracket.start, bracket.level, bracket.is_alone), (4, 0, False))
        self.assertTrue(bracket.colour.startswith("delimiter"))
        self.assertEqual(first.width, 8)
        self.assertEqual((frame.rows[1].y, frame.rows[1].line, frame.rows[1].is_first), (1, 1, True))
        self.assertEqual(view.left_of(first, 6), 7)
        self.assertEqual([one.text for one in view.letters(first)], list(first.text))
        self.assertEqual(view.letters(first)[5][1:], (5, 7))

    def test_what_is_over_the_text(self) -> None:
        view = view_of("(é)\n(b)\nc", Look.cells(20, 5), "python")
        editor = view.editor
        editor.document.mark(1, 6, 7)
        editor.document.mark(1, 2, 9, paint=Paint.TEXT)
        editor.select((0, 5), 8)
        frame = view.frame()
        first, second, _ = frame.rows
        self.assertEqual([(one.start, one.end, one.look) for one in first.marks], [(1, 3, 7)])
        self.assertEqual((first.marks[0].starts, first.marks[0].ends), (True, False))
        self.assertEqual([piece.looks for piece in first.pieces if piece.text == "é"], [(9,)])
        self.assertEqual(tuple(first.selections[0]), (0, 3, True, True))
        self.assertEqual(tuple(second.selections[0]), (0, 1, True, False))
        self.assertEqual([tuple(one) for one in frame.cursors], [(1, 1, True), (2, 0, False)])
        editor.select(0)
        while not editor.rest():
            pass
        looks = [mark.look for mark in view.frame().rows[0].marks]
        self.assertEqual(looks.count(LOOK_BRACKET_MATCH), 2)

    def test_find_is_painted(self) -> None:
        view = view_of("one one", Look.cells(20, 5))
        view.editor.find("one").next()
        looks = {mark.look for mark in view.frame().rows[0].marks}
        self.assertEqual(looks, {LOOK_FOUND, LOOK_FOUND_CURRENT})

    def test_a_frame_is_good_for_ever(self) -> None:
        view = view_of("one\ntwo", Look.cells(20, 5))
        frame = view.frame()
        self.assertIsInstance(frame, Frame)
        first, second = frame.rows
        view.editor.type("x")
        after = view.frame()
        self.assertEqual(first.text, "one")
        # The row that changed is another one, and the other one is the same.
        self.assertEqual(after.rows[1].stamp, second.stamp)
        self.assertEqual(view.left_of(second, 1), 1)
        with self.assertRaises(Stale):
            view.letters(first)
        view.close()
        self.assertEqual(frame.rows[1].text, "two")
        with self.assertRaises(AttributeError):
            first.text = ""  # type: ignore[misc]

    def test_a_row_of_another_view(self) -> None:
        document = Document("one")
        views = [View(Editor(document), Look.cells(9, 2)) for _ in range(2)]
        rows = [view.frame().rows[0] for view in views]
        self.assertEqual(views[0].left_of(rows[0], 1), 1)
        with self.assertRaises(Stale):
            views[0].left_of(rows[1], 1)

    def test_moving(self) -> None:
        view = view_of("\n".join(str(line) for line in range(100)), Look.cells(10, 5))
        view.scroll_to(50)
        self.assertEqual(view.frame().rows[0].text, "50")
        view.scroll_by(-10)
        self.assertEqual(view.frame().scroll_top, 40)
        view.scroll_to(-5)
        self.assertEqual(view.extent.scroll_top, 0)
        view.scroll_to(10**9)
        self.assertEqual(view.frame().rows[0].text, "99")
        place = view.editor.document.place(30, 0)
        view.reveal(place, where=Reveal.CENTER)
        self.assertEqual(view.spot(place).y, 2)
        hit = view.hit(1, 2)
        self.assertEqual((hit.place, hit.line, hit.is_past_end), (place + 1, 30, False))
        with self.assertRaises(ValueError):
            view.spot(9999)

    def test_looks(self) -> None:
        view = view_of("one two three", Look.cells(6, 5, wrap=True))
        self.assertEqual([row.text for row in view.frame().rows], ["one ", "two ", "three"])
        narrow = view_of("one two three", Look.cells(80, 5, wrap=4))
        self.assertEqual([row.text for row in narrow.frame().rows], ["one ", "two ", "thre", "e"])
        self.assertEqual([row.is_first for row in view.frame().rows], [True, False, False])
        view.look = Look.cells(80, 5)
        self.assertEqual(len(view.frame().rows), 1)
        self.assertEqual(view.look.width, 80)
        with self.assertRaises(ValueError):
            view.look = Look.pixels(80, 5, 10, 8)
        for sizes in ((0, 1), (1, 70_000), (1, 1, 0), (1, 1, 1, 0, 0)):
            with self.subTest(sizes=sizes), self.assertRaises(ValueError):
                Look(*sizes)
        with self.assertRaises(ValueError):
            Look.pixels(10, 10, 10, 0)


class Fonts(unittest.TestCase):
    LOOK = Look.pixels(200, 100, 20, 8)

    def test_measuring(self) -> None:
        asked: list[str] = []

        def measure(letter: str, font: int) -> float:
            asked.append(letter)
            return {"i": 3.5, "é": 7.25, "👩‍👩‍👧": 20}.get(letter, 8)

        view = view_of("ié👩‍👩‍👧i", self.LOOK, measure=measure)
        row = view.frame().rows[0]
        self.assertEqual([one.left for one in view.letters(row)], [0, 3.5, 10.75, 30.75])
        self.assertEqual(row.width, 34.25)
        self.assertEqual(asked.count("i"), 1)
        view.font_changed()
        view.frame()
        self.assertEqual(asked.count("i"), 2)
        self.assertEqual(view.hit(11, 5).place, 2)

    def test_what_measures_may_fail(self) -> None:
        def broken(letter: str, font: int) -> float:
            raise KeyError(letter)

        with self.assertRaises(KeyError):
            view_of("é", self.LOOK, measure=broken).frame()
        for width in (-1, float("nan"), float("inf"), 1e9):
            with self.subTest(width=width), self.assertRaises(ValueError):
                view_of("é", self.LOOK, measure=lambda _letter, _font, w=width: w).frame()
        with self.assertRaises(TypeError):
            view_of("é", self.LOOK, measure=lambda _letter, _font: "8").frame()
        with self.assertRaises(ValueError):
            view_of("é", Look.cells(5, 5), measure=lambda _letter, _font: 1)


if __name__ == "__main__":
    unittest.main()

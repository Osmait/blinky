"""Commands, cursors, settings, folds and find."""

import unittest

from blinky import (
    Close,
    Copied,
    Do,
    Document,
    Editor,
    Fold,
    How,
    LimitReached,
    Range,
    Selection,
    Unsupported,
    Word,
)


def editor_of(text: str, language: str | None = None, **limits: int) -> Editor:
    return Editor(Document(text, language, **limits))


class Commands(unittest.TestCase):
    def test_typing(self) -> None:
        editor = editor_of("def f():\n    pass", "python")
        editor.select(8)
        self.assertTrue(editor.type("\nif x["))
        self.assertEqual(editor.document.text, "def f():\n    if x[]\n    pass")
        while editor.undo():
            pass
        self.assertEqual(editor.document.text, "def f():\n    pass")
        self.assertTrue(editor.redo())
        editor = editor_of("")
        editor.type("a😀漢")
        self.assertEqual(editor.selection, Selection(3, 3))
        editor.run(Do.LEFT, select=True, count=1)
        self.assertEqual(editor.selection, Selection(3, 2))
        self.assertEqual(editor.selection.range, Range(2, 3))
        editor.run(Do.DELETE_LEFT)
        editor.run(Do.DELETE_LEFT)
        self.assertEqual(editor.document.text, "a")

    def test_several_cursors(self) -> None:
        editor = editor_of("one\ntwo\nthree")
        editor.select(0, 4, (13, 8))
        self.assertEqual(editor.selections, [Selection(0, 0), Selection(4, 4), Selection(13, 8)])
        editor.type("é")
        self.assertEqual(editor.document.text, "éone\nétwo\né")
        with self.assertRaises(ValueError):
            editor.select()
        with self.assertRaises(ValueError):
            editor.select(0, 99)
        self.assertEqual(len(editor.selections), 3)
        few = editor_of("a\nb\nc", cursors=2)
        with self.assertRaises(LimitReached):
            few.select(0, 2, 4)

    def test_clipboard(self) -> None:
        editor = editor_of("é one\ntwo")
        self.assertEqual(editor.copied(), Copied("é one\n", (), True))
        self.assertEqual(editor.cut(), Copied("é one\n", (), True))
        self.assertEqual(editor.document.text, "two")
        editor.paste("é one\n", whole_line=True)
        self.assertEqual(editor.document.text, "é one\ntwo")
        editor.select((0, 1), (6, 9))
        copied = editor.copied()
        self.assertEqual(copied, Copied("é\ntwo", ("é", "two"), False))
        other = editor_of("\n")
        other.select(0, 1)
        other.paste(*copied)
        self.assertEqual(other.document.text, "é\ntwo")

    def test_words_and_ways(self) -> None:
        editor = editor_of("one two")
        editor.run(Do.WORD_RIGHT, way=Word.END, select=True)
        self.assertEqual(editor.selection, Selection(0, 3))
        self.assertEqual(editor.word_at(5), Range(4, 7))
        self.assertIsNone(editor_of("  ").word_at(1))
        with self.assertRaises(Unsupported):
            editor.run(9999)  # type: ignore[arg-type]
        with self.assertRaises(TypeError):
            editor.run(Do.TYPE, b"x")  # type: ignore[arg-type]

    def test_an_input_method(self) -> None:
        editor = editor_of("")
        editor.run(Do.COMPOSE_START)
        editor.compose("に")
        editor.compose("日本", before=1)
        editor.run(Do.COMPOSE_END)
        self.assertEqual(editor.document.text, "日本")

    def test_edits_of_the_app(self) -> None:
        editor = editor_of("a b a")
        editor.select(5)
        self.assertTrue(editor.edit_all([(4, 5, "long"), (0, 1, "long")]))
        self.assertEqual(editor.document.text, "long b long")
        self.assertEqual(editor.selection, Selection(11, 11))
        editor.undo()
        self.assertEqual(editor.document.text, "a b a")
        self.assertEqual(editor.selection, Selection(5, 5))

    def test_settings(self) -> None:
        editor = editor_of("\tone\n\ttwo\n")
        self.assertTrue(editor.settings.tabs)
        before = editor.settings
        editor.configure(tab_size=2, tabs=False, close_brackets=Close.NEVER)
        self.assertEqual((editor.settings.tab_size, editor.settings.tabs), (2, False))
        editor.select(0)
        editor.type("(")
        self.assertEqual(editor.document.line(0), "(\tone")
        editor.settings = before
        self.assertEqual(editor.settings, before)
        editor.configure(read_only=True)
        self.assertFalse(editor.type("x"))
        self.assertFalse(editor.edit_all([(0, 1, "")]))
        with self.assertRaises(TypeError):
            editor.configure(tab_sise=2)
        with self.assertRaises(ValueError):
            editor.configure(tab_size=99_999)

    def test_folds(self) -> None:
        editor = editor_of("a = [\n    1,\n]\nb = 1\n", "python")
        while not editor.rest():
            pass
        self.assertIs(editor.fold_at(0), False)
        self.assertIsNone(editor.fold_at(3))
        self.assertTrue(editor.toggle_fold(0))
        self.assertIs(editor.fold_at(0), True)
        self.assertTrue(editor.unfold_all())
        self.assertTrue(editor.fold_all())
        self.assertTrue(editor.fold(Fold.UNFOLD, 0))
        self.assertIs(editor.fold_at(0), False)

    def test_find(self) -> None:
        editor = editor_of("😀 One one\nzone")
        find = editor.find("one", "1")
        self.assertEqual(find.matches, [Range(2, 5), Range(6, 9), Range(11, 14)])
        self.assertEqual(len(find), 3)
        self.assertTrue(find.next())
        self.assertEqual(find.at, 0)
        self.assertEqual(editor.selection.range, Range(2, 5))
        find.previous()
        self.assertEqual(find.at, 2)
        editor.select(0)
        editor.type("one ")
        self.assertEqual(len(find), 4)
        find.go(1)
        self.assertEqual(editor.selection.range, Range(6, 9))
        self.assertTrue(find.replace())
        self.assertEqual(editor.document.text, "one 😀 1 one\nzone")
        self.assertTrue(find.replace_all())
        self.assertEqual(editor.document.text, "1 😀 1 1\nz1")
        self.assertEqual(len(find), 0)
        editor.undo()
        self.assertEqual(editor.document.text, "one 😀 1 one\nzone")
        self.assertEqual(len(editor.find("one", whole_words=True)), 2)
        self.assertEqual(len(editor.find("ONE", match_case=True)), 0)
        words = editor.find("o(n)e", "$1", regex=True)
        self.assertTrue(words.is_valid)
        self.assertTrue(words.select_all())
        self.assertEqual(len(editor.selections), 3)
        words.replace_all()
        self.assertEqual(editor.document.text, "n 😀 1 n\nzn")
        self.assertFalse(editor.find("(", regex=True).is_valid)
        words.close()
        self.assertEqual((len(words), words.matches, words.next()), (0, [], False))

    def test_flags(self) -> None:
        editor = editor_of("a\nb\nc")
        editor.run(Do.DOWN, how=How.SELECTING, count=2)
        self.assertEqual(editor.selection, Selection(0, 4))


if __name__ == "__main__":
    unittest.main()

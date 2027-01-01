"""What an app may do wrong: each one is an exception, and never a wrong read of memory."""

import gc
import random
import subprocess
import sys
import threading
import unittest
import weakref

import blinky
from blinky import _native
from blinky import (
    Busy,
    Closed,
    Do,
    Document,
    Editor,
    LimitReached,
    Look,
    Snapshot,
    View,
    WrongThread,
)

CELLS = Look.cells(20, 5)


def in_thread(call) -> list:
    """What it gives, or raises, in another thread."""
    given: list = []

    def run() -> None:
        try:
            given.append(call())
        except Exception as error:
            given.append(error)

    thread = threading.Thread(target=run)
    thread.start()
    thread.join()
    return given


class Ends(unittest.TestCase):
    def test_nothing_is_used_after_its_end(self) -> None:
        document = Document("one", "python")
        mark = document.mark(0, 1, 1)
        editor = Editor(document)
        find = editor.find("o")
        view = View(editor, CELLS)
        row = view.frame().rows[0]
        snapshot = document.snapshot()
        for one in (view, editor, snapshot, document):
            one.close()
            self.assertTrue(one.is_closed)
            one.close()  # Twice is nothing.
        calls = [
            lambda: document.text,
            lambda: len(document),
            lambda: document.edit(0, 0, "x"),
            lambda: document.raw,
            lambda: document.snapshot(),
            lambda: document.adopt(),
            lambda: Editor(document),
            lambda: mark.range,
            lambda: snapshot.text,
            lambda: snapshot.search("o"),
            lambda: editor.type("x"),
            lambda: editor.selections,
            lambda: editor.raw,
            lambda: View(editor, CELLS),
            lambda: len(find),
            lambda: view.frame(),
            lambda: view.letters(row),
            lambda: view.raw,
        ]
        for number, call in enumerate(calls):
            with self.subTest(number=number), self.assertRaises(Closed):
                call()
        self.assertIn("closed", repr(document))

    def test_nothing_ends_before_what_uses_it(self) -> None:
        document = Document("one")
        editor = Editor(document)
        view = View(editor, CELLS)
        for one in (document, editor):
            with self.assertRaises(Busy):
                one.close()
        with self.assertRaises(Busy):
            View(editor, CELLS)
        view.close()
        editor.close()
        snapshot = document.snapshot()
        with self.assertRaises(Busy):
            document.close()
        snapshot.close()
        document.close()

    def test_who_forgets_to_close(self) -> None:
        Document("languages stay for ever", "python").close()
        gc.collect()
        before = _native.memory_taken()
        for _ in range(100):  # More than the ones that may be alive.
            document = Document("one", "python")
            view = View(Editor(document), CELLS)
            view.frame()
            view.editor.find("o")
            document.snapshot()
        del document, view
        gc.collect()
        self.assertEqual(_native.memory_taken(), before)

    def test_a_function_that_knows_its_view(self) -> None:
        def make() -> weakref.ref:
            known = []

            def measure(_letter: str, _font: int) -> float:
                return 8 * len(known)

            view = View(Editor(Document("one")), Look.pixels(90, 90, 9, 9), measure)
            known.append(view)
            view.frame()
            return weakref.ref(view)

        view = make()
        gc.collect()
        self.assertIsNone(view())

    def test_leaving_with_everything_open(self) -> None:
        program = (
            "from blinky import *\n"
            "document = Document('one', 'python')\n"
            "view = View(Editor(document), Look.pixels(90, 90, 9, 9), lambda letter, font: 8)\n"
            "frame, snapshot = view.frame(), document.snapshot()\n"
        )
        done = subprocess.run([sys.executable, "-c", program], capture_output=True, check=False)
        self.assertEqual((done.returncode, done.stderr), (0, b""))


class Threads(unittest.TestCase):
    def test_a_document_is_of_one_thread(self) -> None:
        document = Document("one")
        editor = Editor(document)
        view = View(editor, CELLS)
        calls = [
            lambda: document.text,
            lambda: document.edit(0, 0, "x"),
            lambda: document.close(),
            lambda: document.snapshot(),
            lambda: Editor(document),
            lambda: editor.type("x"),
            lambda: editor.close(),
            lambda: view.frame(),
            lambda: view.close(),
        ]
        for number, call in enumerate(calls):
            with self.subTest(number=number):
                self.assertIsInstance(in_thread(call)[0], WrongThread)
        self.assertEqual(document.text, "one")

    def test_adopting(self) -> None:
        document = Document("one")
        editor = Editor(document)

        def work() -> str:
            document.adopt()
            editor.type("x")
            return document.text

        self.assertEqual(in_thread(work), ["xone"])
        with self.assertRaises(WrongThread):
            editor.type("y")
        document.adopt()
        self.assertEqual(document.text, "xone")

    def test_a_snapshot_is_of_all(self) -> None:
        text = "one é two\n" * 20_000
        document = Document(text)
        editor = Editor(document)
        snapshots = [document.snapshot() for _ in range(4)]
        wrong: list[str] = []

        def read(snapshot: Snapshot) -> None:
            for _ in range(10):
                if len(snapshot.search("é")) != 20_000 or snapshot.to_bytes() != text.encode():
                    wrong.append("another text")

        threads = [threading.Thread(target=read, args=(one,)) for one in snapshots]
        for thread in threads:
            thread.start()
        while any(thread.is_alive() for thread in threads):
            editor.type("é")
        self.assertEqual(wrong, [])

    def test_closing_a_snapshot_that_is_read(self) -> None:
        text = "one é two\n" * 200_000
        for _ in range(5):
            snapshot = Document(text).snapshot()
            thread = threading.Thread(target=lambda one=snapshot: one.search("nothing"))
            thread.start()
            while thread.is_alive():
                try:
                    snapshot.close()
                except Busy:
                    continue
                break
            thread.join()

    def test_forgetting_in_another_thread(self) -> None:
        gc.collect()
        before = _native.memory_taken()
        for _ in range(50):
            document = Document("one")
            alive = [View(Editor(document), CELLS), document.snapshot()]
            thread = threading.Thread(target=alive.clear)
            thread.start()
            document.edit(0, 0, "x")
            thread.join()
        del document
        gc.collect()
        self.assertEqual(_native.memory_taken(), before)


class InTheMiddle(unittest.TestCase):
    """The function that measures is called in the middle of a frame, and may do anything."""

    def test_the_document_is_busy(self) -> None:
        document = Document("é")
        editor = Editor(document)
        found: list[Exception] = []
        view: View | None = None
        calls = [
            lambda: document.text,
            lambda: document.edit(0, 1, ""),
            lambda: document.close(),
            lambda: document.adopt(),
            lambda: editor.type("x"),
            lambda: view and view.frame(),
            lambda: view and view.close(),
        ]

        def measure(_letter: str, _font: int) -> float:
            for call in calls:
                try:
                    call()
                except Busy as error:
                    found.append(error)
            gc.collect()
            return 8

        view = View(editor, Look.pixels(90, 90, 9, 9), measure)
        self.assertEqual(view.frame().rows[0].text, "é")
        self.assertEqual(len(found) % len(calls), 0)
        self.assertGreater(len(found), 0)

    def test_the_view_goes_while_an_editor_measures(self) -> None:
        """A command of the editor asks the view, and nobody holds it: a collection takes it, or
        another thread loses it."""
        text = "".join(chr(0x4E00 + index) for index in range(200))
        for elsewhere in (False, True):
            with self.subTest(elsewhere=elsewhere):
                editor = Editor(Document(text))
                views: list[View] = []
                asked: list[str] = []

                def measure(letter: str, _font: int, views=views, asked=asked) -> float:
                    asked.append(letter)
                    if elsewhere:
                        in_thread(views.clear)
                    views.clear()
                    return 9

                look = Look.pixels(400, 90, 9, 9, wrap=True)
                views.append(View(editor, look, measure))
                # It has to know where each row ends.
                self.assertTrue(editor.run(Do.DOWN))
                # After the one that lost it, nobody asks for a view that is not there.
                self.assertEqual(len(asked), 1)
                # And its place is free.
                self.assertEqual(len(View(editor, look, lambda _letter, _font: 9).frame().rows), 5)

    def test_another_document_is_free(self) -> None:
        other = Document("")

        def measure(letter: str, _font: int) -> float:
            other.edit(0, 0, letter)
            return 8

        View(Editor(Document("é")), Look.pixels(90, 90, 9, 9), measure).frame()
        self.assertIn("é", other.text)


class AnyOrder(unittest.TestCase):
    """Everything, in any order, with places that are wrong and memory that ends."""

    EXPECTED = (blinky.Error, ValueError, OverflowError, MemoryError)

    def actions(self, chance: random.Random) -> list:
        documents: list[Document] = [Document("é\n", "python")]
        editors: list[Editor] = []
        views: list[View] = []
        snapshots: list[Snapshot] = []
        rows: list = []

        def one(of: list):
            return chance.choice(of) if of else None

        def text() -> str:
            return "".join(chance.choices("a(]\" \n\té漢😀\0", k=chance.randrange(6)))

        def new_letters() -> str:
            """Each letter is measured once, so without new ones nobody asks any more."""
            return "".join(chr(0x4E00 + chance.randrange(9000)) for _ in range(40))

        def place() -> int:
            return chance.choice([0, 1, 2, 5, 9, chance.randrange(40), -1, 2**33])

        def look() -> Look:
            wrap = chance.choice([False, True, 7])
            if chance.random() < 0.5:
                return Look.cells(chance.randrange(1, 30), chance.randrange(1, 9), wrap=wrap)
            return Look.pixels(chance.randrange(1, 300), 90, 9, 8, wrap=wrap)

        def measure(letter: str, _font: int) -> float:
            if chance.random() < 0.05:
                chance.choice(everything)()
            if chance.random() < 0.1:
                views.clear()  # Also the one that asks, if only an editor has it in the middle.
            return len(letter) * 7.5

        def view_open() -> None:
            shape = look()
            views.append(View(one(editors), shape, measure if shape.letter_width else None))

        def paint() -> None:
            rows[:] = one(views).frame().rows or rows

        def forget() -> None:
            of = chance.choice([documents, editors, views, snapshots])
            if of and (of is not documents or len(of) > 1):
                of.pop(chance.randrange(len(of)))

        def end() -> None:
            one(chance.choice([documents, editors, views, snapshots])).close()

        def elsewhere() -> None:
            in_thread(chance.choice(everything))
            document = one(documents)
            in_thread(document.adopt)
            document.adopt()

        def limit() -> None:
            _native.memory_limit(_native.memory_taken() + chance.randrange(200_000))

        def find() -> None:
            box = one(editors).find(text(), text(), regex=chance.random() < 0.5)
            chance.choice([box.next, box.replace, box.replace_all, box.select_all, box.close])()
            len(box.matches)

        everything = [
            lambda: documents.append(Document(text() * 3, chance.choice([None, "python", "json"]))),
            lambda: editors.append(Editor(one(documents))),
            lambda: snapshots.append(one(documents).snapshot()),
            view_open,
            paint,
            paint,
            forget,
            end,
            elsewhere,
            limit,
            find,
            lambda: _native.memory_limit(2**62),
            lambda: one(documents).edit(place(), place(), text()),
            lambda: one(documents).undo(),
            lambda: one(documents).mark(place(), place(), 1, grows=True).range,
            lambda: one(documents).to_bytes(),
            lambda: one(documents).changes(),
            lambda: one(snapshots).text,
            lambda: one(snapshots).search(text()),
            lambda: one(editors).type(text()),
            lambda: one(editors).type(text()),
            lambda: one(editors).run(chance.choice(list(Do)), text(), place=place(), origin=place()),
            lambda: one(editors).run(chance.choice(list(Do)), text(), way=chance.randrange(8)),
            lambda: one(editors).select(place(), (place(), place())),
            # Going to another row, an editor measures by itself.
            lambda: one(editors).type(new_letters()),
            lambda: one(editors).run(chance.choice([Do.DOWN, Do.UP])),
            lambda: one(editors).run(chance.choice([Do.DOWN, Do.UP])),
            lambda: one(editors).cut(),
            lambda: one(editors).undo(),
            lambda: one(editors).toggle_fold(place()),
            lambda: one(editors).rest(),
            lambda: one(editors).configure(tab_size=chance.randrange(9)),
            lambda: one(views).letters(one(rows)),
            lambda: one(views).left_of(one(rows), place()),
            lambda: one(views).hit(place() % 99, place() % 99),
            lambda: one(views).spot(place()),
            lambda: setattr(one(views), "look", look()),
            lambda: one(views).font_changed(),
        ]
        return everything

    def run_seed(self, seed: int, turns: int) -> None:
        chance = random.Random(seed)
        everything = self.actions(chance)
        for _ in range(turns):
            action = chance.choice(everything)
            try:
                action()
            except self.EXPECTED:
                pass
            except (AttributeError, TypeError) as error:
                # There is none of that kind yet.
                if "None" not in str(error):
                    raise

    def test_any_order(self) -> None:
        self.addCleanup(_native.memory_limit, 2**62)
        blinky.languages()  # They stay for ever.
        gc.collect()
        before = _native.memory_taken()
        for seed in range(40):
            with self.subTest(seed=seed):
                self.run_seed(seed, 400)
                _native.memory_limit(2**62)
                gc.collect()
                self.assertEqual(_native.memory_taken(), before)

    def test_no_memory(self) -> None:
        self.addCleanup(_native.memory_limit, 2**62)
        document = Document("one", "python")
        view = View(Editor(document), CELLS)
        view.frame()
        _native.memory_limit(0)
        for call in (lambda: Document("x" * 1000), lambda: Editor(document), lambda: document.snapshot()):
            with self.subTest(), self.assertRaises((MemoryError, LimitReached)):
                call()
        with self.assertRaises(MemoryError):
            document.text_in(0, 1)
        _native.memory_limit(2**62)
        self.assertEqual(view.frame().rows[0].text, "one")


if __name__ == "__main__":
    unittest.main()

"""The examples of `examples/python/`, as a person runs them. An sdist does not have them."""

import contextlib
import io
import os
import re
import runpy
import select
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

EXAMPLES = Path(__file__).resolve().parents[2] / "examples/python"


@unittest.skipUnless(EXAMPLES.is_dir(), "the examples are in the repository")
class Examples(unittest.TestCase):
    def test_editor(self) -> None:
        printed = io.StringIO()
        with contextlib.redirect_stdout(printed):
            runpy.run_path(str(EXAMPLES / "editor.py"), run_name="__main__")
        text = re.sub(r"\x1b\[\d+m", "", printed.getvalue())
        typed, undone = text.split("a cursor in row 4, after 41 letters\n\n")
        self.assertIn('  3     if name == "Zoë 🎈":\n  4         return len(name)  # Enter', typed)
        self.assertTrue(undone.startswith("  1 def greet(name):\n  2     print(name)\n  3 \n"))
        self.assertIn("\x1b[35mdef", printed.getvalue())

    def test_terminal(self) -> None:
        import pty

        with tempfile.TemporaryDirectory() as folder:
            file = Path(folder) / "greet.py"
            file.write_bytes(b"def f():\r\n    pass\r\n")
            outside, inside = pty.openpty()
            program = subprocess.Popen(
                [sys.executable, str(EXAMPLES / "terminal.py"), str(file)],
                stdin=inside,
                stdout=inside,
                stderr=inside,
                env=os.environ | {"TERM": "xterm-256color", "LINES": "10", "COLUMNS": "40"},
            )
            os.close(inside)
            shown = b""

            def wait_for(text: bytes) -> None:
                nonlocal shown
                while text not in shown:
                    if not select.select([outside], [], [], 30)[0]:
                        self.fail(f"it never showed {text!r}: {shown!r}")
                    try:
                        shown += os.read(outside, 65536)
                    except OSError:
                        self.fail(f"it ended before {text!r}: {shown.decode()}")

            try:
                wait_for(b"pass")
                for keys in ("\x1bOC" * 6, "é🎈", "\x1b[1;2D", "\x18", "x", "\x1a", "\x16", "\x13", "\x11"):
                    os.write(outside, keys.encode())
                while select.select([outside], [], [], 30)[0]:
                    try:
                        shown += os.read(outside, 65536)
                    except OSError:  # It ended.
                        break
                self.assertEqual(program.wait(30), 0, shown)
                self.assertEqual(file.read_bytes().decode(), "def f(é🎈):\r\n    pass\r\n")
            finally:
                program.kill()
                program.wait()
                os.close(outside)


if __name__ == "__main__":
    unittest.main()

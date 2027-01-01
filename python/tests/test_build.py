"""The backend: an sdist has everything, and a wheel of some languages works by itself.

It compiles the core, so it only runs with `BLINKY_BUILD_TESTS=1`, as `cmake` does.
"""

import os
import subprocess
import sys
import sysconfig
import tarfile
import tempfile
import tomllib
import unittest
import zipfile
from pathlib import Path
from unittest import mock

PACKAGE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(PACKAGE / "backend"))

import blinky_build  # noqa: E402

LANGUAGES = "python,json"
PROGRAM = """
import blinky
assert blinky.languages() == ["python", "json"], blinky.languages()
view = blinky.View(blinky.Editor(blinky.Document("def f(): 1", "python")), blinky.Look.cells(20, 2))
view.editor.type("é")
assert view.frame().rows[0].text == "édef f(): 1"
from blinky import raw
assert raw.blk_version() == raw.BLK_VERSION
try:
    raw.blk_lsp_create(None, None)
except blinky.Unsupported:
    print("good")
"""


class Data(unittest.TestCase):
    def test_what_it_says(self) -> None:
        lines = blinky_build.metadata().splitlines()
        self.assertIn("Name: blinky-editor", lines)
        self.assertIn(f"Version: {blinky_build.version()}", lines)
        self.assertEqual([line for line in lines if line.startswith("Requires-Dist")], [])
        with (PACKAGE / "pyproject.toml").open("rb") as file:
            asked = tomllib.load(file)["project"]
        # What the backend would leave out without saying it.
        known = {"name", "dynamic", "description", "readme", "requires-python", "license"}
        known |= {"license-files", "keywords", "classifiers", "urls"}
        self.assertEqual(set(asked), known)

    def test_mistakes_are_told(self) -> None:
        for name, value in (("BLINKY_LANGUAGES", "pythn"), ("BLINKY_MODULES", "vi"), ("BLINKY_LANGUAGES", "")):
            with (
                self.subTest(name=name, value=value),
                mock.patch.dict(os.environ, {name: value}),
                self.assertRaisesRegex(blinky_build.BuildError, name),
            ):
                blinky_build.sources(blinky_build.c_root())
        for command, said in (("no-such-compiler", "does not start"), (f"{sys.executable} -c 'raise SystemExit(1)'", "as them")):
            with (
                self.subTest(command=command),
                mock.patch.dict(os.environ, {"CC": command}),
                self.assertRaisesRegex(blinky_build.BuildError, said),
            ):
                with mock.patch.object(blinky_build, "includes", return_value=[]):
                    blinky_build.compiler_check(blinky_build.compiler())

    def test_macos(self) -> None:
        asked = {"ARCHFLAGS": "-arch arm64 -arch x86_64", "MACOSX_DEPLOYMENT_TARGET": "11.0"}
        with (
            mock.patch.object(sys, "platform", "darwin"),
            mock.patch.object(sysconfig, "get_platform", return_value="macosx-15.0-arm64"),
        ):
            with mock.patch.dict(os.environ, asked):
                self.assertEqual(blinky_build.tag(), "cp311-abi3-macosx_11_0_universal2")
            self.assertEqual(blinky_build.tag(), "cp311-abi3-macosx_15_0_arm64")


@unittest.skipUnless(os.environ.get("BLINKY_BUILD_TESTS"), "BLINKY_BUILD_TESTS=1 compiles the core")
class Wheel(unittest.TestCase):
    def test_from_an_sdist(self) -> None:
        with tempfile.TemporaryDirectory() as folder:
            place = Path(folder)
            name = blinky_build.build_sdist(folder)
            with tarfile.open(place / name) as archive:
                archive.extractall(place, filter="data")
            source = place / name.removesuffix(".tar.gz")
            self.assertTrue((source / "LICENSE").is_file())
            # Far from the repository, as one that comes from PyPI.
            build = "import blinky_build; print(blinky_build.build_wheel('.'))"
            environment = os.environ | {
                "PYTHONPATH": str(source / "backend"),
                "BLINKY_LANGUAGES": LANGUAGES,
                "BLINKY_MODULES": "vim",
                "BLINKY_JOBS": "2",
                "CFLAGS": "-O0",
            }
            command = [sys.executable, "-c", build]
            made = subprocess.run(command, cwd=place, env=environment, capture_output=True, check=False)
            self.assertEqual(made.returncode, 0, made.stderr.decode())
            wheel = place / made.stdout.decode().strip()
            self.assertRegex(wheel.name, r"^blinky_editor-[\d.]+-cp311-abi3-\w+\.whl$")
            with zipfile.ZipFile(wheel) as archive:
                self.assertIsNone(archive.testzip())
                archive.extractall(place / "site")
                names = archive.namelist()
                record = next(one for one in names if one.endswith("RECORD"))
                self.assertEqual(len(archive.read(record).splitlines()), len(names))
            self.assertIn("blinky/py.typed", names)
            environment = os.environ | {"PYTHONPATH": str(place / "site")}
            used = subprocess.run([sys.executable, "-c", PROGRAM], env=environment, capture_output=True, check=False)
            self.assertEqual((used.stdout.strip(), used.stderr), (b"good", b""))


if __name__ == "__main__":
    unittest.main()

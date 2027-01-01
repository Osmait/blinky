"""Builds the package: a backend of PEP 517 and 660 with the standard library alone. ADR 0025 says why.

It reads the environment, as other ones do:

- `CC`, `CFLAGS`, `LDFLAGS` and, in macOS, `ARCHFLAGS` and `MACOSX_DEPLOYMENT_TARGET`.
- `BLINKY_LANGUAGES`: the ones that go in, as `python,json`. All, if it is not there.
- `BLINKY_MODULES`: the ones that `blinky.raw` has, of `vim,lsp,together,large`. All, if it is not there.
- `BLINKY_JOBS`: how many files are compiled at once. As many as processors.
"""

import base64
import gzip
import hashlib
import io
import os
import re
import shlex
import shutil
import subprocess
import sys
import sysconfig
import tarfile
import tempfile
import time
import tomllib
import zipfile
from collections.abc import Iterator
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
MODULES = ("vim", "lsp", "together", "large")
STABLE_ABI = "cp311-abi3"
EPOCH = 315532800  # 1980, when the dates of a zip start.


class BuildError(Exception):
    """What a person has to do, and not where the backend was."""


# The sources ---------------------------------------------------------------------------------------


def c_root() -> Path:
    """Where the C is: `c/` of an sdist, or the repository around this folder."""
    for root in (HERE / "c", HERE.parent):
        if (root / "include/blinky.h").is_file() and (root / "bridge/bridge.h").is_file():
            return root
    raise BuildError(
        "the sources in C are neither in `c/` nor in the folder above: this package is built inside "
        "of its repository, or from an sdist"
    )


def version() -> str:
    header = (c_root() / "include/blinky.h").read_text(encoding="utf-8")
    parts = (re.search(rf"#define BLK_VERSION_{part} (\d+)", header) for part in ("MAJOR", "MINOR", "PATCH"))
    return ".".join(part[1] for part in parts if part)


def asked(name: str, known: list[str]) -> list[str]:
    """A list of the environment, or all of them."""
    value = os.environ.get(name)
    if value is None:
        return known
    names = [one.strip() for one in value.split(",") if one.strip()]
    for one in names:
        if one not in known:
            raise BuildError(f"{name}: {one!r} is none of {', '.join(known)}")
    return names


def languages_known(root: Path) -> list[str]:
    names = re.findall(r"^ +blk_grammar_(\w+),", (root / "grammars/all.c").read_text("utf-8"), re.M)
    return sorted(names)


def sources(root: Path) -> tuple[list[Path], list[str]]:
    """The files to compile, and the definitions that they need."""
    files = [*sorted(root.glob("src/*/*.c")), *sorted(root.glob("bridge/*.c"))]
    for module in asked("BLINKY_MODULES", list(MODULES)):
        files += sorted((root / "modules" / module).glob("*.c"))
    files += sorted((HERE / "native").glob("*.c"))
    grammars = sorted((root / "grammars").glob("*.c"))
    if "BLINKY_LANGUAGES" not in os.environ:
        return files + grammars, []
    names = asked("BLINKY_LANGUAGES", languages_known(root))
    if not names:
        raise BuildError("BLINKY_LANGUAGES: at least one language")
    files += [file for file in grammars if file.stem.split("_tag_")[0] in names]
    return files, ["-DBLK_BRIDGE_GRAMMARS=" + ",".join(f"blk_grammar_{name}" for name in names)]


# The compiler --------------------------------------------------------------------------------------


def compiler() -> list[str]:
    """The one of `CC`, or the first of the usual ones."""
    if "CC" in os.environ:
        return shlex.split(os.environ["CC"])
    # The one that built Python may be in no computer but that one.
    built = shlex.split(sysconfig.get_config_var("CC") or "")
    for command in (built, ["cc"], ["clang"], ["gcc"]):
        if command and shutil.which(command[0]):
            return command
    raise BuildError("there is no C compiler: install `gcc` or `clang`, or say which one it is in `CC`")


def compiler_check(command: list[str]) -> None:
    program = b"#if !defined(__GNUC__)\n#error other\n#endif\n#include <Python.h>\n"
    call = [*command, "-E", *includes(), "-x", "c", "-"]
    try:
        done = subprocess.run(call, input=program, capture_output=True, check=False)
    except OSError as error:
        raise BuildError(f"the C compiler does not start: {error}") from error
    if done.returncode == 0:
        return
    said = done.stderr.decode(errors="replace")
    if "Python.h" in said:
        raise BuildError(
            "there is no `Python.h`: install the headers of this Python, as `python3-dev` in Debian and "
            "Ubuntu, or `python3-devel` in Fedora"
        )
    raise BuildError(f"it needs `clang` or `gcc`, and {shlex.join(command)} does not work as them:\n{said}")


def includes() -> list[str]:
    """The headers of Python are of the system, for the warnings."""
    folders = dict.fromkeys(sysconfig.get_path(name) for name in ("include", "platinclude"))
    return [argument for folder in folders for argument in ("-isystem", folder)]


def flags(root: Path) -> list[str]:
    given = [*shlex.split(os.environ.get("CFLAGS", "")), *shlex.split(os.environ.get("ARCHFLAGS", ""))]
    folders = [root / "include", root / "src", root / "modules", root / "grammars", root]
    return [
        "-std=c11",
        "-O2",
        "-DNDEBUG",
        *([] if os.name == "nt" else ["-fPIC"]),
        "-fvisibility=hidden",
        "-fno-common",
        "-ffp-contract=off",  # Or the last bit of a colour is another one.
        "-Wno-overlength-strings",
        f"-ffile-prefix-map={root}=.",  # The same wheel in any folder.
        f"-ffile-prefix-map={HERE}=python",
        *(f"-I{folder}" for folder in folders),
        *includes(),
        "-include",
        str(HERE / "native/visible.h"),
        *given,
    ]


def link_flags() -> list[str]:
    given = [*shlex.split(os.environ.get("ARCHFLAGS", "")), *shlex.split(os.environ.get("LDFLAGS", ""))]
    if sys.platform == "darwin":
        return ["-bundle", "-undefined", "dynamic_lookup", *given]
    if os.name == "nt":
        library = Path(sys.base_prefix) / "libs"
        return ["-shared", f"-L{library}", *given, "-lpython3"]
    return ["-shared", "-Wl,--gc-sections", *given, "-lm", "-pthread"]


def jobs() -> int:
    given = os.environ.get("BLINKY_JOBS")
    if given:
        return max(int(given), 1)
    return len(os.sched_getaffinity(0)) if hasattr(os, "sched_getaffinity") else os.cpu_count() or 1


def extension_name() -> str:
    return "_native.pyd" if os.name == "nt" else "_native.abi3.so"


def run(command: list[str]) -> None:
    done = subprocess.run(command, capture_output=True, check=False)
    if done.returncode != 0:
        said = done.stderr.decode(errors="replace")
        raise BuildError(f"{shlex.join(command)}\n{said}")


def extension_build(output: Path) -> None:
    if sysconfig.get_config_var("Py_GIL_DISABLED"):
        raise BuildError("this Python has no GIL, and the package needs it: use the usual one")
    root = c_root()
    command = compiler()
    compiler_check(command)
    files, definitions = sources(root)
    common = [*command, *flags(root), *definitions]
    with tempfile.TemporaryDirectory(prefix="blinky-") as folder:
        objects = [str(Path(folder) / f"{index}.o") for index in range(len(files))]
        print(f"blinky: {len(files)} files with {shlex.join(command)}", file=sys.stderr)
        with ThreadPoolExecutor(jobs()) as pool:
            calls = [
                pool.submit(run, [*common, "-c", str(file), "-o", name])
                for file, name in zip(files, objects, strict=True)
            ]
            try:
                for call in calls:
                    call.result()
            except BaseException:
                pool.shutdown(cancel_futures=True)
                raise
        # The list of the objects is longer than what a command of Windows may have.
        names = Path(folder) / "objects"
        names.write_text("\n".join(name.replace("\\", "/") for name in objects), encoding="utf-8")
        run([*command, f"@{names}", "-o", str(output), *link_flags()])


# Its data ------------------------------------------------------------------------------------------


def project() -> dict:
    with (HERE / "pyproject.toml").open("rb") as file:
        return tomllib.load(file)["project"]


def distribution() -> str:
    return re.sub(r"[-_.]+", "_", project()["name"]).lower()


def metadata() -> str:
    """What `pyproject.toml` says, as PyPI reads it."""
    about = project()
    lines = [
        "Metadata-Version: 2.4",
        f"Name: {about['name']}",
        f"Version: {version()}",
        f"Summary: {about['description']}",
        f"Keywords: {','.join(about['keywords'])}",
        f"License-Expression: {about['license']}",
        *(f"License-File: {name}" for name in about["license-files"]),
        *(f"Classifier: {name}" for name in about["classifiers"]),
        *(f"Project-URL: {name}, {url}" for name, url in about["urls"].items()),
        f"Requires-Python: {about['requires-python']}",
        "Description-Content-Type: text/markdown",
        "",
        (HERE / about["readme"]).read_text(encoding="utf-8"),
    ]
    return "\n".join(lines)


def platform_tag() -> str:
    """As `linux_x86_64`. `auditwheel` gives the ones that PyPI takes."""
    name = sysconfig.get_platform()
    if sys.platform == "darwin":
        _, target, machine = name.split("-")
        target = os.environ.get("MACOSX_DEPLOYMENT_TARGET", target)
        major, _, minor = target.partition(".")
        machines = set(re.findall(r"-arch (\S+)", os.environ.get("ARCHFLAGS", "")))
        if len(machines) > 1:
            machine = "universal2"
        elif machines:
            machine = machines.pop()
        name = f"macosx-{major}.{minor or 0}-{machine}"
    return re.sub(r"[-.]", "_", name)


def licenses() -> Iterator[tuple[str, bytes]]:
    for name in project()["license-files"]:
        yield name, (c_root() / name).read_bytes()


def moment() -> int:
    """The date of every file, so that the same sources give the same package."""
    return max(int(os.environ.get("SOURCE_DATE_EPOCH", EPOCH)), EPOCH)


def information() -> dict[str, bytes]:
    folder = f"{distribution()}-{version()}.dist-info"
    wheel = f"Wheel-Version: 1.0\nGenerator: blinky_build\nRoot-Is-Purelib: false\nTag: {tag()}\n"
    files = {f"{folder}/METADATA": metadata().encode(), f"{folder}/WHEEL": wheel.encode()}
    files |= {f"{folder}/licenses/{name}": text for name, text in licenses()}
    return files


def tag() -> str:
    return f"{STABLE_ABI}-{platform_tag()}"


def wheel_write(folder: str, files: dict[str, bytes]) -> str:
    files = files | information()
    record = f"{distribution()}-{version()}.dist-info/RECORD"
    lines = []
    for name, data in files.items():
        digest = base64.urlsafe_b64encode(hashlib.sha256(data).digest()).rstrip(b"=").decode()
        lines.append(f"{name},sha256={digest},{len(data)}\n")
    files[record] = "".join([*lines, f"{record},,\n"]).encode()
    wheel = f"{distribution()}-{version()}-{tag()}.whl"
    date = time.gmtime(moment())[:6]
    with zipfile.ZipFile(Path(folder) / wheel, "w", zipfile.ZIP_DEFLATED) as archive:
        for name, data in files.items():
            entry = zipfile.ZipInfo(name, date)
            entry.compress_type = zipfile.ZIP_DEFLATED
            entry.external_attr = (0o755 if name.endswith((".so", ".pyd")) else 0o644) << 16
            archive.writestr(entry, data)
    return wheel


def package_files() -> dict[str, bytes]:
    source = HERE / "src"
    files = [file for end in ("*.py", "*.pyi", "py.typed") for file in source.glob(f"blinky/{end}")]
    return {file.relative_to(source).as_posix(): file.read_bytes() for file in sorted(files)}


# What pip, uv and build call -----------------------------------------------------------------------


def get_requires_for_build_wheel(config_settings=None):
    return []


get_requires_for_build_sdist = get_requires_for_build_wheel
get_requires_for_build_editable = get_requires_for_build_wheel


def prepare_metadata_for_build_wheel(metadata_directory, config_settings=None):
    for name, data in information().items():
        path = Path(metadata_directory) / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    return f"{distribution()}-{version()}.dist-info"


prepare_metadata_for_build_editable = prepare_metadata_for_build_wheel


def told(build):
    """An error of a person without the pages of where it was."""

    def call(*arguments, **names):
        try:
            return build(*arguments, **names)
        except BuildError as error:
            raise SystemExit(f"blinky: {error}") from None

    return call


@told
def build_wheel(wheel_directory, config_settings=None, metadata_directory=None):
    with tempfile.TemporaryDirectory(prefix="blinky-") as folder:
        extension = Path(folder) / extension_name()
        extension_build(extension)
        files = package_files() | {f"blinky/{extension.name}": extension.read_bytes()}
    return wheel_write(wheel_directory, files)


@told
def build_editable(wheel_directory, config_settings=None, metadata_directory=None):
    """The extension stays in `src/blinky/`: after a change in C, install it again."""
    extension_build(HERE / "src/blinky" / extension_name())
    return wheel_write(wheel_directory, {"_blinky_editor.pth": f"{HERE / 'src'}\n".encode()})


@told
def build_sdist(sdist_directory, config_settings=None):
    """With a copy of the C, so that it needs no repository."""
    root = c_root()
    name = f"{distribution()}-{version()}"
    files = {"PKG-INFO": metadata().encode()}
    for pattern in ("pyproject.toml", "README.md", "backend/*.py", "native/*.[ch]", "tests/*.py"):
        files |= {file.relative_to(HERE).as_posix(): file.read_bytes() for file in sorted(HERE.glob(pattern))}
    files |= {f"src/{path}": data for path, data in package_files().items()}
    folders = ["include", "src/*", "grammars", "bridge", *(f"modules/{module}" for module in MODULES)]
    for folder in folders:
        found = sorted(root.glob(f"{folder}/*.[ch]"))
        files |= {f"c/{file.relative_to(root).as_posix()}": file.read_bytes() for file in found}
    for path, data in licenses():
        files |= {path: data, f"c/{path}": data}
    archive = Path(sdist_directory) / f"{name}.tar.gz"
    with (
        archive.open("wb") as output,
        gzip.GzipFile("", "wb", fileobj=output, mtime=moment()) as packed,
        tarfile.open(fileobj=packed, mode="w", format=tarfile.PAX_FORMAT) as tar,
    ):
        for path, data in files.items():
            entry = tarfile.TarInfo(f"{name}/{path}")
            entry.size = len(data)
            entry.mtime = moment()
            tar.addfile(entry, io.BytesIO(data))
    return archive.name

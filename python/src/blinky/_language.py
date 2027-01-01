"""The languages that the package has."""

from os import PathLike, fspath

from . import _native


def languages() -> list[str]:
    """The names of all, as `"python"`."""
    return [_native.language_name(number) for number in range(_native.languages_count())]


def language_of(path: str | PathLike[str], text: str = "") -> str | None:
    """The one of a file by its name, or by the first line of its text. `None` if none is known."""
    first_line = text.partition("\n")[0]
    number = _native.language_of_file(fspath(path), first_line)
    return None if number == _native.NO_LANGUAGE else _native.language_name(number)


def number_of(language: str | None) -> int:
    if language is None or language == "plaintext":
        return _native.NO_LANGUAGE
    number = _native.language_find(language)
    if number == _native.NO_LANGUAGE:
        raise ValueError(f"no language is called {language!r}: `blinky.languages()` has all of them")
    return number


def name_of(number: int) -> str | None:
    return None if number == _native.NO_LANGUAGE else _native.language_name(number)

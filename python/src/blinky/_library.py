"""The library that `raw` calls: the same file as the extension, so both share the objects."""

import ctypes
from collections.abc import Callable
from typing import Any

from . import _native
from ._errors import Unsupported

# It holds the GIL, so no other thread is in a document in the middle of a raw call.
_library = ctypes.PyDLL(_native.__file__)


class _Struct(ctypes.Structure):
    """One that starts with `size` has it from the start, as the core wants."""

    def __init__(self, *arguments: Any, **names: Any) -> None:
        super().__init__(*arguments, **names)
        fields = getattr(self, "_fields_", ())
        if fields and fields[0][0] == "size" and self.size == 0:
            self.size = ctypes.sizeof(self)


def _declare(name: str, answer: Any, *arguments: Any) -> Callable[..., Any]:
    function = getattr(_library, name, None)
    if function is None:

        def missing(*_arguments: Any) -> Any:
            raise Unsupported(f"{name} is of a module that was left out when this was built")

        return missing
    function.restype = answer
    function.argtypes = arguments
    return function

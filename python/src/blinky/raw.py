"""All of `blinky.h`, and the headers of its modules, as they are, with `ctypes`.

It is for what has no face in the package. The names, the rules and the mistakes are the ones of C:
places are bytes, and a pointer that is wrong stops the program. `Document.raw`, `Editor.raw` and
`View.raw` are the objects of the package:

    info = raw.blk_document_info()
    raw.blk_document_info_get(document.raw, info)

- A struct has its `size` from the start.
- A `uint8_t *`, and a pointer to something that only the core knows, are `c_void_p`: an address, some
  `bytes` that live until the call ends, or `None`. A `char *` is `bytes`.
- A field that is called as a word of Python has a `_` after it, as `from_`.
- Nothing here may destroy, or give to another one, an object of the package.
"""

from ._declarations import *  # noqa: F403

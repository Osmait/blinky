"""What goes wrong. A place that is not in the text is a `ValueError`, and no memory a `MemoryError`."""


class Error(Exception):
    """Why something was not done. Unless a function says something else, nothing changed."""


class LimitReached(Error):
    """A limit of `Document(...)` is full, as `cursors`, or there are too many objects alive."""


class SnapshotHoldsMemory(Error):
    """There would be room without the oldest `Snapshot`."""


class Busy(Error):
    """Something else is alive, or in the middle.

    A document cannot be closed before its editors and snapshots, nor an editor before its view.
    An editor has one view. And nothing asks a document for more in the middle of a call.
    """


class Closed(Error):
    """The object was closed."""


class WrongThread(Error):
    """A document, its editors and their views are of the thread that opened it.

    `Document.adopt` changes it, and a `Snapshot` is for any thread.
    """


class Stale(Error):
    """That row is not on the screen any more. Ask for another frame."""


class Unsupported(Error):
    """This version, or how it was built, does not have it."""

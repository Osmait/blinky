// What the files of the extension share. It turns objects of Python into calls of the bridge, and
// decides nothing: the classes that an app sees are in `src/blinky/`.
//
// - Every method takes only places, in order. The names of the arguments are in Python.
// - The GIL is held in every call, but for reading a snapshot.
// - Between `native_enter` and `blk_bridge_exit` some code of Python may run, as when an object is
// made
//   and the collector starts. If it comes back to the same document, it gets `Busy`.
#pragma once

#define PY_SSIZE_T_CLEAN
// Python 3.11, and every one after it. The name is of Python.
// NOLINTNEXTLINE(readability-identifier-naming)
#define Py_LIMITED_API 0x030B0000
#include <Python.h>

#include "bridge/bridge.h"

#include <blinky.h>

#include <stdbool.h>
#include <stdint.h>

/// How many a list of the bridge has.
#define NATIVE_COUNT(bytes, type) ((Py_ssize_t)((bytes).used / sizeof(type)))

typedef struct native_document {
    PyObject_HEAD blk_bridge_document *document; // NULL after its end, as in the ones below.
} native_document;

typedef struct native_snapshot {
    PyObject_HEAD blk_bridge_snapshot *snapshot;
    uint32_t newline;
    bool has_mark;
    uint32_t readers; // Threads that read it without the GIL.
} native_snapshot;

typedef struct native_editor {
    PyObject_HEAD blk_bridge_editor *editor;
    PyObject *owner; // The one of its document.
} native_editor;

typedef struct native_view {
    PyObject_HEAD blk_bridge_view *view;
    PyObject *owner;   // The one of its editor.
    PyObject *measure; // Or NULL.
    struct native_measuring *measuring;
    uint32_t units;
} native_view;

// The types, for the ones that make or take one.
extern PyTypeObject *native_document_type;
extern PyTypeObject *native_editor_type;

bool native_document_start(PyObject *module);
bool native_snapshot_start(PyObject *module);
bool native_editor_start(PyObject *module);
bool native_view_start(PyObject *module);
bool native_frame_start(PyObject *module);
bool native_errors_start(void);

/// Adds a type to the module, and keeps it if `kept` is not NULL.
bool native_type_add(PyObject *module, PyType_Spec *spec, PyTypeObject **kept);

/// False, with an exception, if something went wrong here or in a function of the app.
bool native_check(int32_t result);
/// `True` if it was done, `False` if there was nothing to do, or an exception.
PyObject *native_done(int32_t result);
/// An exception, and NULL.
PyObject *native_closed(void);

/// Goes in, or gives an exception and false.
bool native_enter(blk_bridge_document *document);

/// For `O&` of `PyArg_ParseTuple`: a number from zero.
int native_place(PyObject *object, void *place);
/// The letters of a `str`, while it lives.
bool native_piece(PyObject *text, blk_piece *piece);
/// Edits from a list of `(start, end, text)`. The caller gives them back.
bool native_edits(PyObject *list, blk_bridge_bytes *edits);
PyObject *native_text(const uint8_t *text, uint64_t bytes);
/// A list of `(start, end)`. It gives the ranges back.
PyObject *native_ranges(blk_bridge_bytes *ranges);

// What a document and a snapshot read in the same way.
PyObject *native_text_size(const blk_bridge_text *text);
PyObject *native_text_read(const blk_bridge_text *text, PyObject *arguments);
PyObject *native_text_line(const blk_bridge_text *text, PyObject *arguments);
PyObject *native_text_place(const blk_bridge_text *text, PyObject *arguments);
PyObject *native_text_position(const blk_bridge_text *text, PyObject *arguments);
PyObject *native_text_byte(const blk_bridge_text *text, PyObject *arguments);
PyObject *native_text_place_of_byte(const blk_bridge_text *text, PyObject *arguments);

/// The last frame of a view, inside.
PyObject *native_frame(const native_view *view, const blk_frame *frame);
/// Pixels, or cells, which are whole.
PyObject *native_units(const native_view *view, uint64_t units);

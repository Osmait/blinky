// `_native.Snapshot`: the text as it was, for any thread. While one reads it the others go on, so
// it counts who is reading: closing it in the middle is `Busy`.
#include "native.h"

#include "bridge/bridge.h"

#include <blinky.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static PyObject *snapshot_new(PyTypeObject *type, PyObject *arguments, PyObject *names) {
    PyObject *owner = NULL;
    (void)names;
    if (!PyArg_ParseTuple(arguments, "O!", native_document_type, &owner)) return NULL;
    native_snapshot *self = (native_snapshot *)PyType_GenericAlloc(type, 0);
    if (self == NULL) return NULL;
    // After what may run the collector, and with it something of the app that closes it.
    blk_bridge_document *document = ((native_document *)owner)->document;
    if (document == NULL) (void)native_closed();
    bool is_done = document != NULL && native_enter(document);
    if (is_done) {
        const blk_document_info info = blk_bridge_document_info(document);
        self->newline = info.newline;
        self->has_mark = info.has_mark != 0;
        const blk_result result = blk_bridge_snapshot_take(document, &self->snapshot);
        if (result != BLK_OK) self->snapshot = NULL;
        blk_bridge_exit(document);
        is_done = native_check(result);
    }
    if (!is_done) Py_CLEAR(self);
    return (PyObject *)self;
}

static void snapshot_end(PyObject *object) {
    native_snapshot *self = (native_snapshot *)object;
    PyTypeObject *type = Py_TYPE(object);
    if (self->snapshot != NULL) blk_bridge_snapshot_leave(self->snapshot);
    self->snapshot = NULL;
    ((freefunc)PyType_GetSlot(type, Py_tp_free))(object);
    Py_DECREF(type);
}

static PyObject *snapshot_close(PyObject *object, PyObject *nothing) {
    native_snapshot *self = (native_snapshot *)object;
    (void)nothing;
    if (self->readers > 0) return native_done(BLK_BUSY);
    if (self->snapshot != NULL) blk_bridge_snapshot_leave(self->snapshot);
    self->snapshot = NULL;
    Py_RETURN_NONE;
}

static PyObject *snapshot_is_closed(PyObject *object, PyObject *nothing) {
    (void)nothing;
    return PyBool_FromLong(((native_snapshot *)object)->snapshot == NULL);
}

static PyObject *snapshot_size(PyObject *object, PyObject *nothing) {
    const native_snapshot *self = (native_snapshot *)object;
    (void)nothing;
    if (self->snapshot == NULL) return native_closed();
    const blk_bridge_text text = blk_bridge_snapshot_text(self->snapshot);
    return native_text_size(&text);
}

// These are short, so the GIL stays.
#define SNAPSHOT_READ(name, call)                                                                  \
    static PyObject *name(PyObject *object, PyObject *arguments) {                                 \
        const native_snapshot *self = (native_snapshot *)object;                                   \
        if (self->snapshot == NULL) return native_closed();                                        \
        const blk_bridge_text text = blk_bridge_snapshot_text(self->snapshot);                     \
        return call(&text, arguments);                                                             \
    }

SNAPSHOT_READ(snapshot_read, native_text_read)
SNAPSHOT_READ(snapshot_line, native_text_line)
SNAPSHOT_READ(snapshot_place, native_text_place)
SNAPSHOT_READ(snapshot_position, native_text_position)
SNAPSHOT_READ(snapshot_byte_of, native_text_byte)
SNAPSHOT_READ(snapshot_place_of_byte, native_text_place_of_byte)

static PyObject *snapshot_search(PyObject *object, PyObject *arguments) {
    native_snapshot *self = (native_snapshot *)object;
    PyObject *pattern = NULL;
    unsigned int flags = 0;
    blk_piece piece = {.text = NULL};
    if (!PyArg_ParseTuple(arguments, "OI", &pattern, &flags)) return NULL;
    if (!native_piece(pattern, &piece)) return NULL;
    if (self->snapshot == NULL) return native_closed();
    const blk_bridge_text text = blk_bridge_snapshot_text(self->snapshot);
    blk_bridge_bytes found = {.used = 0};
    blk_result result = BLK_OK;
    self->readers += 1;
    Py_BEGIN_ALLOW_THREADS result = blk_bridge_text_search(&text, piece, flags, &found);
    Py_END_ALLOW_THREADS self->readers -= 1;
    if (native_check(result)) return native_ranges(&found);
    blk_bridge_bytes_free(&found);
    return NULL;
}

static PyObject *snapshot_save(PyObject *object, PyObject *nothing) {
    native_snapshot *self = (native_snapshot *)object;
    (void)nothing;
    if (self->snapshot == NULL) return native_closed();
    const blk_bridge_text text = blk_bridge_snapshot_text(self->snapshot);
    blk_bridge_bytes file = {.used = 0};
    blk_result result = BLK_OK;
    self->readers += 1;
    Py_BEGIN_ALLOW_THREADS result = blk_bridge_text_save(
        &text, self->newline, self->has_mark, &file);
    Py_END_ALLOW_THREADS self->readers -= 1;
    PyObject *saved = NULL;
    if (native_check(result)) {
        saved = PyBytes_FromStringAndSize((const char *)file.items, (Py_ssize_t)file.used);
    }
    blk_bridge_bytes_free(&file);
    return saved;
}

static PyMethodDef methods[] = {
    {"byte_of", snapshot_byte_of, METH_VARARGS, NULL},
    {"close", snapshot_close, METH_NOARGS, NULL},
    {"is_closed", snapshot_is_closed, METH_NOARGS, NULL},
    {"line", snapshot_line, METH_VARARGS, NULL},
    {"place", snapshot_place, METH_VARARGS, NULL},
    {"place_of_byte", snapshot_place_of_byte, METH_VARARGS, NULL},
    {"position", snapshot_position, METH_VARARGS, NULL},
    {"read", snapshot_read, METH_VARARGS, NULL},
    {"save", snapshot_save, METH_NOARGS, NULL},
    {"search", snapshot_search, METH_VARARGS, NULL},
    {"size", snapshot_size, METH_NOARGS, NULL},
    {NULL, NULL, 0, NULL},
};

static PyType_Slot slots[] = {
    {Py_tp_new, snapshot_new},
    {Py_tp_dealloc, snapshot_end},
    {Py_tp_methods, methods},
    {0, NULL},
};

static PyType_Spec spec = {.name = "blinky._native.Snapshot",
    .basicsize = sizeof(native_snapshot),
    .flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_IMMUTABLETYPE,
    .slots = slots};

bool native_snapshot_start(PyObject *module) {
    return native_type_add(module, &spec, NULL);
}

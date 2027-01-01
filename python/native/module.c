// The module, its errors, and what turns objects of Python into the ones of the bridge.
#include "native.h"

#include "bridge/bridge.h"

#include <blinky.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define COUNT(list) (sizeof(list) / sizeof((list)[0]))

// Errors ------------------------------------------------------------------------------------------

typedef struct native_error {
    int32_t result;
    const char *name; // Of `blinky._errors`, or NULL for one of Python.
    const char *message;
    PyObject *type;
} native_error;

static PyObject *closed;
static native_error errors[] = {
    {.result = BLK_LIMIT_REACHED, .name = "LimitReached", .message = "it is over a limit"},
    {.result = BLK_SNAPSHOT_HOLDS_MEMORY,
        .name = "SnapshotHoldsMemory",
        .message = "there is no more room while a snapshot is alive"},
    {.result = BLK_BUSY, .name = "Busy", .message = "something is alive, or in the middle"},
    {.result = BLK_UNSUPPORTED, .name = "Unsupported", .message = "the core does not do that"},
    {.result = BLK_NEEDS_WIDTHS, .name = "Error", .message = "some letters have no width"},
    {.result = BLK_BRIDGE_OTHER_THREAD,
        .name = "WrongThread",
        .message = "the document is of another thread: `adopt` brings it here"},
    {.result = BLK_BRIDGE_STALE,
        .name = "Stale",
        .message = "that row is not on the screen any more: ask for another frame"},
};

bool native_errors_start(void) {
    PyObject *module = PyImport_ImportModule("blinky._errors");
    if (module == NULL) return false;
    closed = PyObject_GetAttrString(module, "Closed");
    bool is_done = closed != NULL;
    for (size_t index = 0; index < COUNT(errors) && is_done; index += 1) {
        errors[index].type = PyObject_GetAttrString(module, errors[index].name);
        is_done = errors[index].type != NULL;
    }
    Py_DECREF(module);
    return is_done;
}

bool native_check(int32_t result) {
    // The one of a function of the app says more.
    if (PyErr_Occurred() != NULL) return false;
    if (result == BLK_OK) return true;
    if (result == BLK_OUT_OF_MEMORY) {
        (void)PyErr_NoMemory();
        return false;
    }
    if (result == BLK_INVALID) {
        PyErr_SetString(PyExc_ValueError, "a place that is not in the text, two parts that "
                                          "overlap, or a number that is not known");
        return false;
    }
    for (size_t index = 0; index < COUNT(errors); index += 1) {
        if (errors[index].result != result) continue;
        PyErr_SetString(errors[index].type, errors[index].message);
        return false;
    }
    PyErr_Format(PyExc_RuntimeError, "blinky: %s", blk_result_name(result));
    return false;
}

PyObject *native_done(int32_t result) {
    const bool is_done = result != BLK_NOTHING_TO_DO;
    if (!native_check(is_done ? result : BLK_OK)) return NULL;
    return PyBool_FromLong(is_done);
}

PyObject *native_closed(void) {
    PyErr_SetString(closed, "it was closed");
    return NULL;
}

bool native_enter(blk_bridge_document *document) {
    return native_check(blk_bridge_enter(document));
}

// Objects -----------------------------------------------------------------------------------------

int native_place(PyObject *object, void *place) {
    PyObject *index = PyNumber_Index(object);
    if (index == NULL) return 0;
    const long long number = PyLong_AsLongLong(index);
    Py_DECREF(index);
    if (number == -1 && PyErr_Occurred() != NULL) return 0;
    if (number < 0) {
        PyErr_SetString(PyExc_ValueError, "a place counts from the start: it is not negative");
        return 0;
    }
    *(uint64_t *)place = (uint64_t)number;
    return 1;
}

bool native_piece(PyObject *text, blk_piece *piece) {
    if (!PyUnicode_Check(text)) {
        PyErr_SetString(PyExc_TypeError, "a text is a str");
        return false;
    }
    Py_ssize_t bytes = 0;
    const char *letters = PyUnicode_AsUTF8AndSize(text, &bytes);
    if (letters == NULL) return false;
    *piece = (blk_piece){.text = (const uint8_t *)letters, .text_bytes = (uint64_t)bytes};
    return true;
}

PyObject *native_text(const uint8_t *text, uint64_t bytes) {
    return PyUnicode_DecodeUTF8((const char *)text, (Py_ssize_t)bytes, NULL);
}

bool native_edits(PyObject *list, blk_bridge_bytes *edits) {
    const Py_ssize_t count = PyList_Size(list);
    if (count < 0) return false;
    if (count > INT32_MAX) return native_check(BLK_LIMIT_REACHED);
    if (!blk_bridge_bytes_grow(edits, (uint64_t)count * sizeof(blk_edit))) {
        return native_check(BLK_OUT_OF_MEMORY);
    }
    blk_edit *all = (blk_edit *)(void *)edits->items;
    for (Py_ssize_t index = 0; index < count; index += 1) {
        blk_edit edit = {.start = 0};
        PyObject *text = NULL;
        blk_piece piece = {.text = NULL};
        // The list and its tuples are of the package, so the texts live until the call ends.
        if (!PyArg_ParseTuple(PyList_GetItem(list, index), "O&O&O", native_place, &edit.start,
                native_place, &edit.end, &text) ||
            !native_piece(text, &piece)) {
            return false;
        }
        edit.text = piece.text;
        edit.text_bytes = piece.text_bytes;
        all[index] = edit;
    }
    edits->used = (uint64_t)count * sizeof(blk_edit);
    return true;
}

PyObject *native_ranges(blk_bridge_bytes *ranges) {
    const Py_ssize_t count = NATIVE_COUNT(*ranges, blk_range);
    const blk_range *all = (const blk_range *)(const void *)ranges->items;
    PyObject *list = PyList_New(count);
    for (Py_ssize_t index = 0; list != NULL && index < count; index += 1) {
        PyObject *pair = Py_BuildValue(
            "KK", (unsigned long long)all[index].start, (unsigned long long)all[index].end);
        if (pair == NULL || PyList_SetItem(list, index, pair) != 0) Py_CLEAR(list);
    }
    blk_bridge_bytes_free(ranges);
    return list;
}

// The module --------------------------------------------------------------------------------------

bool native_type_add(PyObject *module, PyType_Spec *spec, PyTypeObject **kept) {
    PyObject *type = PyType_FromSpec(spec);
    if (type == NULL) return false;
    const bool is_done = PyModule_AddType(module, (PyTypeObject *)type) == 0;
    if (is_done && kept != NULL) {
        *kept = (PyTypeObject *)type;
    } else {
        Py_DECREF(type);
    }
    return is_done;
}

static PyObject *language_find(PyObject *module, PyObject *name) {
    (void)module;
    blk_piece piece = {.text = NULL};
    if (!native_piece(name, &piece)) return NULL;
    return PyLong_FromUnsignedLong(blk_bridge_language_find(piece));
}

static PyObject *language_of_file(PyObject *module, PyObject *arguments) {
    (void)module;
    PyObject *path = NULL;
    PyObject *line = NULL;
    blk_piece path_piece = {.text = NULL};
    blk_piece line_piece = {.text = NULL};
    if (!PyArg_ParseTuple(arguments, "OO", &path, &line)) return NULL;
    if (!native_piece(path, &path_piece) || !native_piece(line, &line_piece)) return NULL;
    return PyLong_FromUnsignedLong(blk_bridge_language_of_file(path_piece, line_piece));
}

static PyObject *language_name(PyObject *module, PyObject *number) {
    (void)module;
    const unsigned long language = PyLong_AsUnsignedLong(number);
    if (PyErr_Occurred() != NULL) return NULL;
    const blk_piece name = blk_bridge_language_name((uint32_t)language);
    return native_text(name.text, name.text_bytes);
}

static PyObject *languages_count(PyObject *module, PyObject *nothing) {
    (void)module;
    (void)nothing;
    return PyLong_FromUnsignedLong(blk_bridge_languages_count());
}

static PyObject *memory_taken(PyObject *module, PyObject *nothing) {
    (void)module;
    (void)nothing;
    return PyLong_FromUnsignedLongLong(blk_bridge_memory_taken());
}

static PyObject *memory_limit(PyObject *module, PyObject *bytes) {
    (void)module;
    const unsigned long long limit = PyLong_AsUnsignedLongLong(bytes);
    if (PyErr_Occurred() != NULL) return NULL;
    blk_bridge_memory_limit(limit);
    Py_RETURN_NONE;
}

static PyMethodDef functions[] = {
    {"language_find", language_find, METH_O, NULL},
    {"language_of_file", language_of_file, METH_VARARGS, NULL},
    {"language_name", language_name, METH_O, NULL},
    {"languages_count", languages_count, METH_NOARGS, NULL},
    {"memory_taken", memory_taken, METH_NOARGS, NULL},
    {"memory_limit", memory_limit, METH_O, NULL},
    {NULL, NULL, 0, NULL},
};

static struct PyModuleDef definition = {
    PyModuleDef_HEAD_INIT,
    .m_name = "blinky._native",
    .m_size = -1, // One for the program: another interpreter is refused by Python.
    .m_methods = functions,
};

// The program stops after this: it is a mistake in the core or in the bridge, or in what an app
// does with `blinky.raw`.
static void failed(void *context, const char *condition, const char *file, uint32_t line) {
    (void)context;
    (void)fprintf(stderr, "blinky: %s:%u: %s\n", file, (unsigned)line, condition);
}

// Python looks for it by this name.
// NOLINTNEXTLINE(misc-use-internal-linkage, readability-identifier-naming)
PyMODINIT_FUNC PyInit__native(void);

// NOLINTNEXTLINE(misc-use-internal-linkage, readability-identifier-naming)
PyMODINIT_FUNC PyInit__native(void) {
    blk_failure_handler_set(failed, NULL);
    PyObject *module = PyModule_Create(&definition);
    if (module == NULL) return NULL;
    const bool is_done = native_errors_start() && native_document_start(module) &&
                         native_snapshot_start(module) && native_editor_start(module) &&
                         native_view_start(module) && native_frame_start(module) &&
                         PyModule_AddIntConstant(
                             module, "NO_LANGUAGE", (long)BLK_LANGUAGE_UNKNOWN) == 0;
    if (!is_done) Py_CLEAR(module);
    return module;
}

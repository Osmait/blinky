// `_native.Document`, over `blk_bridge_document`.
#include "native.h"

#include "bridge/bridge.h"

#include <blinky.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

PyTypeObject *native_document_type;

// Inside of the document, or NULL with an exception.
static blk_bridge_document *document_in(PyObject *object) {
    const native_document *self = (native_document *)object;
    if (self->document == NULL) {
        (void)native_closed();
        return NULL;
    }
    return native_enter(self->document) ? self->document : NULL;
}

static PyObject *document_new(PyTypeObject *type, PyObject *arguments, PyObject *names) {
    PyObject *text = NULL;
    unsigned int language = 0;
    unsigned int cursors = 0;
    unsigned int marks = 0;
    unsigned int lines = 0;
    uint64_t room = 0;
    char *bytes = NULL;
    Py_ssize_t bytes_count = 0;
    blk_piece piece = {.text = NULL};
    (void)names;
    if (!PyArg_ParseTuple(arguments, "OIIIIO&", &text, &language, &cursors, &marks, &lines,
            native_place, &room)) {
        return NULL;
    }
    if (PyBytes_Check(text)) {
        if (PyBytes_AsStringAndSize(text, &bytes, &bytes_count) != 0) return NULL;
        piece = (blk_piece){.text = (const uint8_t *)bytes, .text_bytes = (uint64_t)bytes_count};
    } else if (!native_piece(text, &piece)) {
        return NULL;
    }
    const blk_bridge_document_options options = {.text = piece,
        .language = language,
        .counts = BLK_BRIDGE_COUNTS_POINTS,
        .cursors_max = cursors,
        .marks_max = marks,
        .lines_max = lines,
        .room_bytes = room};
    native_document *self = (native_document *)PyType_GenericAlloc(type, 0);
    if (self == NULL) return NULL;
    if (!native_check(blk_bridge_document_open(&options, &self->document))) {
        self->document = NULL;
        Py_DECREF(self);
        return NULL;
    }
    return (PyObject *)self;
}

// The collector calls it from any thread.
static void document_end(PyObject *object) {
    native_document *self = (native_document *)object;
    PyTypeObject *type = Py_TYPE(object);
    if (self->document != NULL) blk_bridge_document_leave(self->document);
    self->document = NULL;
    ((freefunc)PyType_GetSlot(type, Py_tp_free))(object);
    Py_DECREF(type);
}

static PyObject *document_close(PyObject *object, PyObject *nothing) {
    native_document *self = (native_document *)object;
    (void)nothing;
    if (self->document == NULL) Py_RETURN_NONE;
    blk_bridge_document *document = document_in(object);
    if (document == NULL) return NULL;
    const blk_result result = blk_bridge_document_close(document);
    if (result == BLK_OK) {
        self->document = NULL;
    } else {
        blk_bridge_exit(document);
    }
    if (!native_check(result)) return NULL;
    Py_RETURN_NONE;
}

static PyObject *document_is_closed(PyObject *object, PyObject *nothing) {
    (void)nothing;
    return PyBool_FromLong(((native_document *)object)->document == NULL);
}

static PyObject *document_adopt(PyObject *object, PyObject *nothing) {
    const native_document *self = (native_document *)object;
    (void)nothing;
    if (self->document == NULL) return native_closed();
    if (!native_check(blk_bridge_document_adopt(self->document))) return NULL;
    Py_RETURN_NONE;
}

static PyObject *document_info(PyObject *object, PyObject *nothing) {
    (void)nothing;
    blk_bridge_document *document = document_in(object);
    if (document == NULL) return NULL;
    const blk_document_info info = blk_bridge_document_info(document);
    const uint32_t language = blk_bridge_document_language(document);
    const bool has_replaced = blk_bridge_document_replaced_invalid(document);
    blk_bridge_exit(document);
    return Py_BuildValue("KIIiiiiiI", (unsigned long long)info.version, info.content, info.newline,
        info.has_mark, info.newline_mixed, info.can_undo, info.can_redo, has_replaced, language);
}

// Reading -----------------------------------------------------------------------------------------

typedef PyObject *(*text_call)(const blk_bridge_text *text, PyObject *arguments);

static PyObject *document_read_with(PyObject *object, PyObject *arguments, text_call call) {
    blk_bridge_document *document = document_in(object);
    if (document == NULL) return NULL;
    const blk_bridge_text text = blk_bridge_document_text(document);
    PyObject *read = call(&text, arguments);
    blk_bridge_exit(document);
    return read;
}

static PyObject *text_size(const blk_bridge_text *text, PyObject *nothing) {
    (void)nothing;
    return native_text_size(text);
}

static PyObject *document_size(PyObject *object, PyObject *nothing) {
    return document_read_with(object, nothing, text_size);
}

static PyObject *document_read(PyObject *object, PyObject *arguments) {
    return document_read_with(object, arguments, native_text_read);
}

static PyObject *document_line(PyObject *object, PyObject *arguments) {
    return document_read_with(object, arguments, native_text_line);
}

static PyObject *document_place(PyObject *object, PyObject *arguments) {
    return document_read_with(object, arguments, native_text_place);
}

static PyObject *document_position(PyObject *object, PyObject *arguments) {
    return document_read_with(object, arguments, native_text_position);
}

static PyObject *document_byte_of(PyObject *object, PyObject *arguments) {
    return document_read_with(object, arguments, native_text_byte);
}

static PyObject *document_place_of_byte(PyObject *object, PyObject *arguments) {
    return document_read_with(object, arguments, native_text_place_of_byte);
}

static PyObject *document_search(PyObject *object, PyObject *arguments) {
    PyObject *pattern = NULL;
    unsigned int flags = 0;
    blk_piece piece = {.text = NULL};
    if (!PyArg_ParseTuple(arguments, "OI", &pattern, &flags)) return NULL;
    if (!native_piece(pattern, &piece)) return NULL;
    blk_bridge_document *document = document_in(object);
    if (document == NULL) return NULL;
    const blk_bridge_text text = blk_bridge_document_text(document);
    blk_bridge_bytes found = {.used = 0};
    const blk_result result = blk_bridge_text_search(&text, piece, flags, &found);
    blk_bridge_exit(document);
    if (native_check(result)) return native_ranges(&found);
    blk_bridge_bytes_free(&found);
    return NULL;
}

static PyObject *document_save(PyObject *object, PyObject *nothing) {
    (void)nothing;
    blk_bridge_document *document = document_in(object);
    if (document == NULL) return NULL;
    const blk_bridge_text text = blk_bridge_document_text(document);
    const blk_document_info info = blk_bridge_document_info(document);
    blk_bridge_bytes file = {.used = 0};
    const blk_result result = blk_bridge_text_save(&text, info.newline, info.has_mark != 0, &file);
    blk_bridge_exit(document);
    PyObject *saved = NULL;
    if (native_check(result)) {
        saved = PyBytes_FromStringAndSize((const char *)file.items, (Py_ssize_t)file.used);
    }
    blk_bridge_bytes_free(&file);
    return saved;
}

// Changing ----------------------------------------------------------------------------------------

static PyObject *document_edit(PyObject *object, PyObject *list) {
    blk_bridge_bytes edits = {.used = 0};
    PyObject *done = NULL;
    blk_bridge_document *document = native_edits(list, &edits) ? document_in(object) : NULL;
    if (document != NULL) {
        done = native_done(blk_bridge_document_edit(
            document, (blk_edit *)(void *)edits.items, (uint32_t)NATIVE_COUNT(edits, blk_edit)));
        blk_bridge_exit(document);
    }
    blk_bridge_bytes_free(&edits);
    return done;
}

static PyObject *document_undo(PyObject *object, PyObject *is_redo) {
    const int redoes = PyObject_IsTrue(is_redo);
    if (redoes < 0) return NULL;
    blk_bridge_document *document = document_in(object);
    if (document == NULL) return NULL;
    const blk_result result = blk_bridge_document_undo(document, redoes != 0);
    blk_bridge_exit(document);
    return native_done(result);
}

static PyObject *document_newline_set(PyObject *object, PyObject *newline) {
    const unsigned long number = PyLong_AsUnsignedLong(newline);
    if (PyErr_Occurred() != NULL) return NULL;
    blk_bridge_document *document = document_in(object);
    if (document == NULL) return NULL;
    const blk_result result = blk_bridge_document_newline_set(document, (uint32_t)number);
    blk_bridge_exit(document);
    return native_done(result);
}

static PyObject *document_language_set(PyObject *object, PyObject *language) {
    const unsigned long number = PyLong_AsUnsignedLong(language);
    if (PyErr_Occurred() != NULL) return NULL;
    blk_bridge_document *document = document_in(object);
    if (document == NULL) return NULL;
    const blk_result result = blk_bridge_document_language_set(document, (uint32_t)number);
    blk_bridge_exit(document);
    return native_done(result);
}

// `(start, end_old, end_new)`, in places.
static PyObject *document_changes(PyObject *object, PyObject *nothing) {
    (void)nothing;
    blk_bridge_document *document = document_in(object);
    if (document == NULL) return NULL;
    const blk_bridge_text text = blk_bridge_document_text(document);
    blk_bridge_bytes changes = {.used = 0};
    const blk_result result = blk_bridge_document_changes(document, &changes);
    PyObject *list = native_check(result) ? PyList_New(NATIVE_COUNT(changes, blk_change)) : NULL;
    const blk_change *all = (const blk_change *)(const void *)changes.items;
    for (Py_ssize_t index = 0; list != NULL && index < NATIVE_COUNT(changes, blk_change);
        index += 1) {
        PyObject *one = Py_BuildValue("KKK",
            (unsigned long long)blk_bridge_text_place(&text, &all[index].start),
            (unsigned long long)blk_bridge_text_place(&text, &all[index].end_old),
            (unsigned long long)blk_bridge_text_place(&text, &all[index].end_new));
        if (one == NULL || PyList_SetItem(list, index, one) != 0) Py_CLEAR(list);
    }
    blk_bridge_exit(document);
    blk_bridge_bytes_free(&changes);
    return list;
}

// Marks -------------------------------------------------------------------------------------------

static PyObject *document_mark_add(PyObject *object, PyObject *arguments) {
    blk_decoration_options mark = {.size = sizeof(mark)};
    if (!PyArg_ParseTuple(arguments, "O&O&IIiIII", native_place, &mark.start, native_place,
            &mark.end, &mark.decoration.look, &mark.decoration.owner, &mark.decoration.order,
            &mark.decoration.paint, &mark.decoration.flags, &mark.marks)) {
        return NULL;
    }
    if (mark.decoration.look >= BLK_BRIDGE_LOOK_BRACKET_MATCH) {
        PyErr_SetString(PyExc_ValueError, "the last looks are of the package");
        return NULL;
    }
    blk_bridge_document *document = document_in(object);
    if (document == NULL) return NULL;
    blk_mark added = {.index = 0};
    const blk_result result = blk_bridge_mark_add(document, &mark, &added);
    blk_bridge_exit(document);
    return native_check(result) ? Py_BuildValue("II", added.index, added.age) : NULL;
}

static PyObject *document_mark_get(PyObject *object, PyObject *arguments) {
    blk_mark mark = {.index = 0};
    blk_range places = {.start = 0};
    if (!PyArg_ParseTuple(arguments, "II", &mark.index, &mark.age)) return NULL;
    blk_bridge_document *document = document_in(object);
    if (document == NULL) return NULL;
    const blk_result result = blk_bridge_mark_get(document, mark, &places);
    blk_bridge_exit(document);
    if (result == BLK_NOTHING_TO_DO) Py_RETURN_NONE;
    if (!native_check(result)) return NULL;
    return Py_BuildValue("KK", (unsigned long long)places.start, (unsigned long long)places.end);
}

static PyObject *document_mark_remove(PyObject *object, PyObject *arguments) {
    blk_mark mark = {.index = 0};
    if (!PyArg_ParseTuple(arguments, "II", &mark.index, &mark.age)) return NULL;
    blk_bridge_document *document = document_in(object);
    if (document == NULL) return NULL;
    const blk_result result = blk_bridge_mark_remove(document, mark);
    blk_bridge_exit(document);
    return native_done(result);
}

static PyObject *document_marks_clear(PyObject *object, PyObject *owner) {
    const unsigned long number = PyLong_AsUnsignedLong(owner);
    if (PyErr_Occurred() != NULL) return NULL;
    blk_bridge_document *document = document_in(object);
    if (document == NULL) return NULL;
    blk_bridge_marks_clear(document, (uint32_t)number);
    blk_bridge_exit(document);
    Py_RETURN_NONE;
}

static PyObject *document_raw(PyObject *object, PyObject *nothing) {
    (void)nothing;
    blk_bridge_document *document = document_in(object);
    if (document == NULL) return NULL;
    void *raw = blk_bridge_document_raw(document);
    blk_bridge_exit(document);
    return PyLong_FromVoidPtr(raw);
}

static PyMethodDef methods[] = {
    {"adopt", document_adopt, METH_NOARGS, NULL},
    {"byte_of", document_byte_of, METH_VARARGS, NULL},
    {"changes", document_changes, METH_NOARGS, NULL},
    {"close", document_close, METH_NOARGS, NULL},
    {"edit", document_edit, METH_O, NULL},
    {"info", document_info, METH_NOARGS, NULL},
    {"is_closed", document_is_closed, METH_NOARGS, NULL},
    {"language_set", document_language_set, METH_O, NULL},
    {"line", document_line, METH_VARARGS, NULL},
    {"mark_add", document_mark_add, METH_VARARGS, NULL},
    {"mark_get", document_mark_get, METH_VARARGS, NULL},
    {"mark_remove", document_mark_remove, METH_VARARGS, NULL},
    {"marks_clear", document_marks_clear, METH_O, NULL},
    {"newline_set", document_newline_set, METH_O, NULL},
    {"place", document_place, METH_VARARGS, NULL},
    {"place_of_byte", document_place_of_byte, METH_VARARGS, NULL},
    {"position", document_position, METH_VARARGS, NULL},
    {"raw", document_raw, METH_NOARGS, NULL},
    {"read", document_read, METH_VARARGS, NULL},
    {"save", document_save, METH_NOARGS, NULL},
    {"search", document_search, METH_VARARGS, NULL},
    {"size", document_size, METH_NOARGS, NULL},
    {"undo", document_undo, METH_O, NULL},
    {NULL, NULL, 0, NULL},
};

static PyType_Slot slots[] = {
    {Py_tp_new, document_new},
    {Py_tp_dealloc, document_end},
    {Py_tp_methods, methods},
    {0, NULL},
};

static PyType_Spec spec = {.name = "blinky._native.Document",
    .basicsize = sizeof(native_document),
    .flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_IMMUTABLETYPE,
    .slots = slots};

bool native_document_start(PyObject *module) {
    return native_type_add(module, &spec, &native_document_type);
}

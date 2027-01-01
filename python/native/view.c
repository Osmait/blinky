// `_native.View`, over `blk_bridge_view`. It is the only one that keeps a function of the app,
// which may know the view, so the collector looks inside of it.
#include "native.h"

#include "bridge/bridge.h"

#include <blinky.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#define PIXELS_MAX 65535.0

static blk_bridge_view *view_in(PyObject *object) {
    const native_view *self = (native_view *)object;
    if (self->view == NULL) {
        (void)native_closed();
        return NULL;
    }
    blk_bridge_document *document = blk_bridge_editor_document(blk_bridge_view_editor(self->view));
    return native_enter(document) ? self->view : NULL;
}

static void view_out(const blk_bridge_view *view) {
    blk_bridge_exit(blk_bridge_editor_document(blk_bridge_view_editor(view)));
}

// Letters -----------------------------------------------------------------------------------------

// What the bridge gives to who measures. It is not the object, which may go in the middle: the
// function of the app, or a collection, may lose the last reference to it, and the bridge is still
// inside of `measure`. It says with `forget` when nobody is.
typedef struct native_measuring {
    PyObject *function; // The one of the object, or NULL after its end.
    uint32_t units;
} native_measuring;

// One letter: `measure(letter, font)` answers its pixels.
static bool letter_measure(
    const native_measuring *self, PyObject *function, blk_letter_width *letter) {
    const Py_ssize_t bytes = letter->text_bytes < sizeof(letter->text) ? letter->text_bytes
                                                                       : sizeof(letter->text);
    // A longer one is cut, maybe in the middle of a code point.
    PyObject *text = PyUnicode_DecodeUTF8((const char *)letter->text, bytes, "ignore");
    if (text == NULL) return false;
    PyObject *width = PyObject_CallFunction(function, "Ni", text, (int)letter->font);
    if (width == NULL) return false;
    const double pixels = PyFloat_AsDouble(width);
    Py_DECREF(width);
    if (PyErr_Occurred() != NULL) return false;
    if (!(pixels >= 0 && pixels < PIXELS_MAX)) {
        PyErr_SetString(PyExc_ValueError, "the width of a letter is some pixels");
        return false;
    }
    letter->width = (uint32_t)(pixels * self->units + 0.5);
    return true;
}

static bool measure(void *context, blk_letter_width *letters, uint32_t count) {
    const native_measuring *self = context;
    for (uint32_t index = 0; index < count; index += 1) {
        // Each letter asks again: the one before it may have been the last one.
        PyObject *function = Py_XNewRef(self->function);
        if (function == NULL) return false;
        const bool is_measured = letter_measure(self, function, &letters[index]);
        Py_DECREF(function);
        if (!is_measured) return false;
    }
    return true;
}

// Making it ---------------------------------------------------------------------------------------

// `(width, height, row_height, letter_width, wraps, column, wrap_indent, rows_around, flags)`.
static bool look_read(PyObject *tuple, blk_view_settings *look) {
    blk_view_settings asked = {.size = 0};
    double letter_width = 0;
    if (!PyArg_ParseTuple(tuple, "IIIdIIIII", &asked.width, &asked.height, &asked.row_height,
            &letter_width, &asked.wrap, &asked.wrap_column, &asked.wrap_indent, &asked.rows_around,
            &asked.flags)) {
        return false;
    }
    *look = blk_bridge_look(asked.row_height, letter_width);
    look->width = asked.width;
    look->height = asked.height;
    if (asked.wrap != 0) blk_bridge_look_wrap(look, asked.wrap_column);
    look->wrap_indent = asked.wrap_indent;
    look->rows_around = asked.rows_around;
    look->flags |= asked.flags;
    return true;
}

static PyObject *view_new(PyTypeObject *type, PyObject *arguments, PyObject *names) {
    PyObject *owner = NULL;
    PyObject *look = NULL;
    PyObject *function = NULL;
    blk_view_settings settings;
    (void)names;
    if (!PyArg_ParseTuple(arguments, "O!OO", native_editor_type, &owner, &look, &function)) {
        return NULL;
    }
    if (!look_read(look, &settings)) return NULL;
    native_view *self = (native_view *)PyType_GenericAlloc(type, 0);
    if (self == NULL) return NULL;
    self->owner = Py_NewRef(owner);
    self->measure = Py_IsNone(function) ? NULL : Py_NewRef(function);
    self->units = settings.units;
    self->measuring = calloc(1, sizeof(*self->measuring));
    if (self->measuring == NULL) {
        Py_DECREF(self);
        return PyErr_NoMemory();
    }
    self->measuring->function = self->measure;
    self->measuring->units = settings.units;
    const blk_bridge_view_options options = {.settings = &settings,
        .measure = self->measure == NULL ? NULL : measure,
        .context = self->measuring,
        .forget = free};
    // After what may run the collector, and with it something of the app that closes it.
    blk_bridge_editor *editor = ((native_editor *)owner)->editor;
    if (editor == NULL) (void)native_closed();
    blk_bridge_document *document = editor == NULL ? NULL : blk_bridge_editor_document(editor);
    bool is_done = document != NULL && native_enter(document);
    if (is_done) {
        const blk_result result = blk_bridge_view_open(editor, &options, &self->view);
        if (result != BLK_OK) self->view = NULL;
        blk_bridge_exit(document);
        is_done = native_check(result);
    }
    if (!is_done) Py_CLEAR(self);
    return (PyObject *)self;
}

static int view_visit(PyObject *object, visitproc visit, void *arg) {
    const native_view *self = (native_view *)object;
    Py_VISIT(Py_TYPE(object));
    Py_VISIT(self->owner);
    Py_VISIT(self->measure);
    return 0;
}

// Nobody starts to measure after this, so the view goes first. Who is measuring now finds no
// function. The bridge frees `measuring` if the view ever opened.
static int view_clear(PyObject *object) {
    native_view *self = (native_view *)object;
    if (self->measuring != NULL) self->measuring->function = NULL;
    if (self->view != NULL) {
        blk_bridge_view_leave(self->view);
    } else {
        free(self->measuring);
    }
    self->view = NULL;
    self->measuring = NULL;
    Py_CLEAR(self->measure);
    Py_CLEAR(self->owner);
    return 0;
}

static void view_end(PyObject *object) {
    PyTypeObject *type = Py_TYPE(object);
    PyObject_GC_UnTrack(object);
    (void)view_clear(object);
    ((freefunc)PyType_GetSlot(type, Py_tp_free))(object);
    Py_DECREF(type);
}

static PyObject *view_close(PyObject *object, PyObject *nothing) {
    native_view *self = (native_view *)object;
    (void)nothing;
    if (self->view == NULL) Py_RETURN_NONE;
    blk_bridge_document *document = blk_bridge_editor_document(blk_bridge_view_editor(self->view));
    blk_bridge_view *view = view_in(object);
    if (view == NULL) return NULL;
    blk_bridge_view_close(view);
    self->view = NULL;
    self->measuring = NULL;
    blk_bridge_exit(document);
    Py_RETURN_NONE;
}

static PyObject *view_is_closed(PyObject *object, PyObject *nothing) {
    (void)nothing;
    return PyBool_FromLong(((native_view *)object)->view == NULL);
}

// The screen --------------------------------------------------------------------------------------

static PyObject *view_frame(PyObject *object, PyObject *nothing) {
    (void)nothing;
    blk_bridge_view *view = view_in(object);
    if (view == NULL) return NULL;
    const blk_frame *frame = NULL;
    const blk_result result = blk_bridge_view_frame(view, &frame);
    PyObject *made = native_check(result) ? native_frame((native_view *)object, frame) : NULL;
    view_out(view);
    return made;
}

static PyObject *view_look_set(PyObject *object, PyObject *look) {
    blk_view_settings settings;
    if (!look_read(look, &settings)) return NULL;
    blk_bridge_view *view = view_in(object);
    if (view == NULL) return NULL;
    ((native_view *)object)->units = settings.units;
    ((native_view *)object)->measuring->units = settings.units;
    const blk_result result = blk_bridge_view_settings_set(view, &settings);
    view_out(view);
    return native_done(result);
}

static PyObject *view_font_changed(PyObject *object, PyObject *nothing) {
    (void)nothing;
    blk_bridge_view *view = view_in(object);
    if (view == NULL) return NULL;
    blk_bridge_view_font_changed(view);
    view_out(view);
    Py_RETURN_NONE;
}

static PyObject *view_info(PyObject *object, PyObject *nothing) {
    (void)nothing;
    blk_view_info info;
    blk_bridge_view *view = view_in(object);
    if (view == NULL) return NULL;
    const blk_result result = blk_bridge_view_info(view, &info);
    view_out(view);
    if (!native_check(result)) return NULL;
    return Py_BuildValue("KIKIIII", (unsigned long long)info.scroll_top, info.scroll_left,
        (unsigned long long)info.height, info.width, info.rows_count, info.page_size,
        info.rows_seen);
}

static PyObject *view_scroll(PyObject *object, PyObject *arguments) {
    uint64_t top = 0;
    uint64_t left = 0;
    if (!PyArg_ParseTuple(arguments, "O&O&", native_place, &top, native_place, &left)) return NULL;
    blk_bridge_view *view = view_in(object);
    if (view == NULL) return NULL;
    const blk_result result = blk_bridge_view_scroll(view, top, left);
    view_out(view);
    return native_done(result);
}

static PyObject *view_reveal(PyObject *object, PyObject *arguments) {
    uint64_t start = 0;
    uint64_t end = 0;
    unsigned int kind = 0;
    if (!PyArg_ParseTuple(arguments, "O&O&I", native_place, &start, native_place, &end, &kind)) {
        return NULL;
    }
    blk_bridge_view *view = view_in(object);
    if (view == NULL) return NULL;
    const blk_result result = blk_bridge_view_reveal(view, start, end, kind);
    view_out(view);
    return native_done(result);
}

static PyObject *view_hit(PyObject *object, PyObject *arguments) {
    int x = 0;
    int y = 0;
    blk_view_hit hit;
    if (!PyArg_ParseTuple(arguments, "ii", &x, &y)) return NULL;
    blk_bridge_view *view = view_in(object);
    if (view == NULL) return NULL;
    const blk_result result = blk_bridge_view_hit(view, x, y, &hit);
    view_out(view);
    if (!native_check(result)) return NULL;
    return Py_BuildValue("KIIIii", (unsigned long long)hit.place, hit.line, hit.visible, hit.aside,
        (int)hit.is_past_row, (int)hit.is_past_end);
}

static PyObject *view_box(PyObject *object, PyObject *place) {
    uint64_t at = 0;
    blk_view_box box;
    if (native_place(place, &at) == 0) return NULL;
    blk_bridge_view *view = view_in(object);
    if (view == NULL) return NULL;
    const blk_result result = blk_bridge_view_box(view, at, &box);
    view_out(view);
    if (!native_check(result)) return NULL;
    return Py_BuildValue("IKI", box.left, (unsigned long long)box.top, box.height);
}

// Rows --------------------------------------------------------------------------------------------

// `(text, left, right)` for each letter.
static PyObject *view_letters(PyObject *object, PyObject *arguments) {
    unsigned long long stamp = 0;
    PyObject *text = NULL;
    blk_piece piece = {.text = NULL};
    if (!PyArg_ParseTuple(arguments, "KO", &stamp, &text) || !native_piece(text, &piece)) {
        return NULL;
    }
    blk_bridge_view *view = view_in(object);
    if (view == NULL) return NULL;
    blk_bridge_bytes letters = {.used = 0};
    const blk_result result = blk_bridge_row_letters(view, stamp, &letters);
    view_out(view);
    const Py_ssize_t count = NATIVE_COUNT(letters, blk_row_letter);
    const blk_row_letter *all = (const blk_row_letter *)(const void *)letters.items;
    PyObject *list = native_check(result) ? PyList_New(count) : NULL;
    for (Py_ssize_t index = 0; list != NULL && index < count; index += 1) {
        const blk_row_range range = all[index].range;
        PyObject *one = NULL;
        // The text is what the app says that the row has.
        if (range.end > piece.text_bytes) {
            (void)native_check(BLK_BRIDGE_STALE);
        } else {
            one = Py_BuildValue("NNN",
                native_text(&piece.text[range.start], range.end - range.start),
                native_units((native_view *)object, all[index].left),
                native_units((native_view *)object, all[index].right));
        }
        if (one == NULL || PyList_SetItem(list, index, one) != 0) Py_CLEAR(list);
    }
    blk_bridge_bytes_free(&letters);
    return list;
}

static PyObject *view_left_of(PyObject *object, PyObject *arguments) {
    unsigned long long stamp = 0;
    PyObject *text = NULL;
    uint64_t at = 0;
    uint64_t left = 0;
    uint32_t byte = 0;
    blk_piece piece = {.text = NULL};
    if (!PyArg_ParseTuple(arguments, "KOO&", &stamp, &text, native_place, &at) ||
        !native_piece(text, &piece)) {
        return NULL;
    }
    const uint32_t place = at < UINT32_MAX ? (uint32_t)at : UINT32_MAX;
    if (!blk_bridge_count_byte(piece, BLK_BRIDGE_COUNTS_POINTS, place, &byte)) {
        return native_done(BLK_INVALID);
    }
    blk_bridge_view *view = view_in(object);
    if (view == NULL) return NULL;
    const blk_result result = blk_bridge_row_left(view, stamp, byte, &left);
    view_out(view);
    return native_check(result) ? native_units((native_view *)object, left) : NULL;
}

static PyObject *view_raw(PyObject *object, PyObject *nothing) {
    (void)nothing;
    blk_bridge_view *view = view_in(object);
    if (view == NULL) return NULL;
    void *raw = blk_bridge_view_raw(view);
    view_out(view);
    return PyLong_FromVoidPtr(raw);
}

static PyMethodDef methods[] = {
    {"box", view_box, METH_O, NULL},
    {"close", view_close, METH_NOARGS, NULL},
    {"font_changed", view_font_changed, METH_NOARGS, NULL},
    {"frame", view_frame, METH_NOARGS, NULL},
    {"hit", view_hit, METH_VARARGS, NULL},
    {"info", view_info, METH_NOARGS, NULL},
    {"is_closed", view_is_closed, METH_NOARGS, NULL},
    {"left_of", view_left_of, METH_VARARGS, NULL},
    {"letters", view_letters, METH_VARARGS, NULL},
    {"look_set", view_look_set, METH_O, NULL},
    {"raw", view_raw, METH_NOARGS, NULL},
    {"reveal", view_reveal, METH_VARARGS, NULL},
    {"scroll", view_scroll, METH_VARARGS, NULL},
    {NULL, NULL, 0, NULL},
};

static PyType_Slot slots[] = {
    {Py_tp_new, view_new},
    {Py_tp_dealloc, view_end},
    {Py_tp_traverse, view_visit},
    {Py_tp_clear, view_clear},
    {Py_tp_methods, methods},
    {0, NULL},
};

static PyType_Spec spec = {.name = "blinky._native.View",
    .basicsize = sizeof(native_view),
    .flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_IMMUTABLETYPE | Py_TPFLAGS_HAVE_GC,
    .slots = slots};

bool native_view_start(PyObject *module) {
    return native_type_add(module, &spec, NULL);
}

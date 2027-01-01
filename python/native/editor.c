// `_native.Editor`, over `blk_bridge_editor`.
#include "native.h"

#include "bridge/bridge.h"

#include <blinky.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

PyTypeObject *native_editor_type;

// Inside of its document, or NULL with an exception.
static blk_bridge_editor *editor_in(PyObject *object) {
    const native_editor *self = (native_editor *)object;
    if (self->editor == NULL) {
        (void)native_closed();
        return NULL;
    }
    return native_enter(blk_bridge_editor_document(self->editor)) ? self->editor : NULL;
}

static void editor_out(const blk_bridge_editor *editor) {
    blk_bridge_exit(blk_bridge_editor_document(editor));
}

static PyObject *editor_new(PyTypeObject *type, PyObject *arguments, PyObject *names) {
    PyObject *owner = NULL;
    (void)names;
    if (!PyArg_ParseTuple(arguments, "O!", native_document_type, &owner)) return NULL;
    native_editor *self = (native_editor *)PyType_GenericAlloc(type, 0);
    if (self == NULL) return NULL;
    self->owner = Py_NewRef(owner);
    // After what may run the collector, and with it something of the app that closes it.
    blk_bridge_document *document = ((native_document *)owner)->document;
    if (document == NULL) (void)native_closed();
    bool is_done = document != NULL && native_enter(document);
    if (is_done) {
        const blk_editor_settings settings = blk_bridge_settings_of(document);
        const blk_result result = blk_bridge_editor_open(document, &settings, &self->editor);
        if (result != BLK_OK) self->editor = NULL;
        blk_bridge_exit(document);
        is_done = native_check(result);
    }
    if (!is_done) Py_CLEAR(self);
    return (PyObject *)self;
}

static void editor_end(PyObject *object) {
    native_editor *self = (native_editor *)object;
    PyTypeObject *type = Py_TYPE(object);
    if (self->editor != NULL) blk_bridge_editor_leave(self->editor);
    self->editor = NULL;
    Py_CLEAR(self->owner);
    ((freefunc)PyType_GetSlot(type, Py_tp_free))(object);
    Py_DECREF(type);
}

static PyObject *editor_close(PyObject *object, PyObject *nothing) {
    native_editor *self = (native_editor *)object;
    (void)nothing;
    if (self->editor == NULL) Py_RETURN_NONE;
    blk_bridge_document *document = blk_bridge_editor_document(self->editor);
    blk_bridge_editor *editor = editor_in(object);
    if (editor == NULL) return NULL;
    const blk_result result = blk_bridge_editor_close(editor);
    blk_bridge_exit(document);
    if (result == BLK_OK) self->editor = NULL;
    if (!native_check(result)) return NULL;
    Py_RETURN_NONE;
}

static PyObject *editor_is_closed(PyObject *object, PyObject *nothing) {
    (void)nothing;
    return PyBool_FromLong(((native_editor *)object)->editor == NULL);
}

// Commands ----------------------------------------------------------------------------------------

// A list of `str`, as pieces.
static bool texts_read(PyObject *list, blk_bridge_bytes *pieces) {
    const Py_ssize_t count = PyList_Size(list);
    if (count < 0) return false;
    const uint64_t bytes = (uint64_t)count * sizeof(blk_piece);
    if (count > INT32_MAX || !blk_bridge_bytes_grow(pieces, bytes)) {
        return native_check(BLK_OUT_OF_MEMORY);
    }
    blk_piece *all = (blk_piece *)(void *)pieces->items;
    for (Py_ssize_t index = 0; index < count; index += 1) {
        if (!native_piece(PyList_GetItem(list, index), &all[index])) return false;
    }
    pieces->used = bytes;
    return true;
}

static PyObject *editor_run(PyObject *object, PyObject *arguments) {
    PyObject *text = NULL;
    PyObject *texts = NULL;
    blk_piece piece = {.text = NULL};
    blk_editor_command command = {.size = sizeof(command)};
    if (!PyArg_ParseTuple(arguments, "IIIIO&O&IIOO", &command.kind, &command.flags, &command.way,
            &command.count, native_place, &command.place, native_place, &command.from,
            &command.visible, &command.aside, &text, &texts) ||
        !native_piece(text, &piece)) {
        return NULL;
    }
    // Its place is of a composition, which has another call, or a sequence, which has none here.
    blk_bridge_bytes pieces = {.used = 0};
    PyObject *done = NULL;
    blk_bridge_editor *editor = texts_read(texts, &pieces) ? editor_in(object) : NULL;
    if (editor != NULL) {
        command.text = piece.text;
        command.text_bytes = piece.text_bytes;
        command.texts_count = (uint32_t)NATIVE_COUNT(pieces, blk_piece);
        if (command.texts_count > 0) command.texts = (const blk_piece *)(void *)pieces.items;
        const blk_result result = blk_bridge_editor_run(editor, &command);
        editor_out(editor);
        done = native_done(result);
    }
    blk_bridge_bytes_free(&pieces);
    return done;
}

// What an input method writes: units of UTF-16 before and after the cursor, and where it ends.
static PyObject *editor_compose(PyObject *object, PyObject *arguments) {
    PyObject *text = NULL;
    blk_piece piece = {.text = NULL};
    blk_editor_command command = {.size = sizeof(command)};
    if (!PyArg_ParseTuple(arguments, "IOIIi", &command.kind, &text, &command.units_before,
            &command.units_after, &command.units_moved) ||
        !native_piece(text, &piece)) {
        return NULL;
    }
    blk_bridge_editor *editor = editor_in(object);
    if (editor == NULL) return NULL;
    command.flags = BLK_HOW_KEYBOARD;
    command.text = piece.text;
    command.text_bytes = piece.text_bytes;
    const blk_result result = blk_bridge_editor_run(editor, &command);
    editor_out(editor);
    return native_done(result);
}

static PyObject *editor_edit(PyObject *object, PyObject *list) {
    blk_bridge_bytes edits = {.used = 0};
    PyObject *done = NULL;
    blk_bridge_editor *editor = native_edits(list, &edits) ? editor_in(object) : NULL;
    if (editor != NULL) {
        const blk_result result = blk_bridge_editor_edit(
            editor, (blk_edit *)(void *)edits.items, (uint32_t)NATIVE_COUNT(edits, blk_edit));
        editor_out(editor);
        done = native_done(result);
    }
    blk_bridge_bytes_free(&edits);
    return done;
}

// `(text, is_line)` for each part.
static PyObject *copied_list(blk_bridge_document *document, const blk_bridge_bytes *parts) {
    const blk_bridge_text text = blk_bridge_document_text(document);
    const blk_copied *all = (const blk_copied *)(const void *)parts->items;
    PyObject *list = PyList_New(NATIVE_COUNT(*parts, blk_copied));
    blk_bridge_bytes copy = {.used = 0};
    for (Py_ssize_t at = 0; list != NULL && at < NATIVE_COUNT(*parts, blk_copied); at += 1) {
        const blk_range range = {.start = all[at].start, .end = all[at].end};
        PyObject *one = NULL;
        copy.used = 0;
        if (blk_bridge_bytes_grow(&copy, range.end - range.start + 1U)) {
            blk_bridge_text_copy(&text, range, copy.items);
            one = Py_BuildValue(
                "Ni", native_text(copy.items, range.end - range.start), (int)all[at].is_line);
        } else {
            (void)PyErr_NoMemory();
        }
        if (one == NULL || PyList_SetItem(list, at, one) != 0) Py_CLEAR(list);
    }
    blk_bridge_bytes_free(&copy);
    return list;
}

static PyObject *editor_copied(PyObject *object, PyObject *nothing) {
    (void)nothing;
    blk_bridge_editor *editor = editor_in(object);
    if (editor == NULL) return NULL;
    blk_bridge_bytes parts = {.used = 0};
    PyObject *list = NULL;
    if (native_check(blk_bridge_editor_copied(editor, &parts))) {
        list = copied_list(blk_bridge_editor_document(editor), &parts);
    }
    editor_out(editor);
    blk_bridge_bytes_free(&parts);
    return list;
}

// Cursors -----------------------------------------------------------------------------------------

static PyObject *editor_selections(PyObject *object, PyObject *nothing) {
    (void)nothing;
    blk_bridge_editor *editor = editor_in(object);
    if (editor == NULL) return NULL;
    _Static_assert(sizeof(blk_selection) == sizeof(blk_range), "both are two places");
    blk_bridge_bytes found = {.used = 0};
    const blk_result result = blk_bridge_editor_selections(editor, &found);
    editor_out(editor);
    if (native_check(result)) return native_ranges(&found);
    blk_bridge_bytes_free(&found);
    return NULL;
}

static PyObject *editor_select(PyObject *object, PyObject *list) {
    const Py_ssize_t count = PyList_Size(list);
    if (count < 0) return NULL;
    blk_bridge_bytes selections = {.used = 0};
    if (count > INT32_MAX ||
        !blk_bridge_bytes_grow(&selections, (uint64_t)count * sizeof(blk_selection))) {
        return PyErr_NoMemory();
    }
    blk_selection *all = (blk_selection *)(void *)selections.items;
    bool is_done = true;
    for (Py_ssize_t index = 0; is_done && index < count; index += 1) {
        is_done = PyArg_ParseTuple(PyList_GetItem(list, index), "O&O&", native_place,
                      &all[index].anchor, native_place, &all[index].cursor) != 0;
    }
    blk_bridge_editor *editor = is_done ? editor_in(object) : NULL;
    PyObject *done = NULL;
    if (editor != NULL) {
        const blk_result result = blk_bridge_editor_select(editor, all, (uint32_t)count);
        editor_out(editor);
        done = native_done(result);
    }
    blk_bridge_bytes_free(&selections);
    return done;
}

static PyObject *editor_word(PyObject *object, PyObject *place) {
    uint64_t at = 0;
    blk_range word = {.start = 0};
    if (native_place(place, &at) == 0) return NULL;
    blk_bridge_editor *editor = editor_in(object);
    if (editor == NULL) return NULL;
    const blk_result result = blk_bridge_editor_word(editor, at, &word);
    editor_out(editor);
    if (result == BLK_NOTHING_TO_DO) Py_RETURN_NONE;
    if (!native_check(result)) return NULL;
    return Py_BuildValue("KK", (unsigned long long)word.start, (unsigned long long)word.end);
}

// Settings ----------------------------------------------------------------------------------------

static PyObject *editor_settings(PyObject *object, PyObject *nothing) {
    (void)nothing;
    blk_bridge_editor *editor = editor_in(object);
    if (editor == NULL) return NULL;
    const blk_editor_settings settings = blk_bridge_editor_settings(editor);
    editor_out(editor);
    return Py_BuildValue("IIIIIIIII", settings.flags, settings.tab_size, settings.auto_indent,
        settings.close_brackets, settings.close_quotes, settings.close_comments, settings.surround,
        settings.multi_paste, settings.cursors_limit);
}

static PyObject *editor_settings_set(PyObject *object, PyObject *arguments) {
    blk_editor_settings asked = {.size = 0};
    if (!PyArg_ParseTuple(arguments, "IIIIIIIII", &asked.flags, &asked.tab_size, &asked.auto_indent,
            &asked.close_brackets, &asked.close_quotes, &asked.close_comments, &asked.surround,
            &asked.multi_paste, &asked.cursors_limit)) {
        return NULL;
    }
    blk_bridge_editor *editor = editor_in(object);
    if (editor == NULL) return NULL;
    blk_editor_settings settings = blk_bridge_editor_settings(editor);
    settings.flags = asked.flags;
    settings.tab_size = asked.tab_size;
    settings.auto_indent = asked.auto_indent;
    settings.close_brackets = asked.close_brackets;
    settings.close_quotes = asked.close_quotes;
    settings.close_comments = asked.close_comments;
    settings.surround = asked.surround;
    settings.multi_paste = asked.multi_paste;
    settings.cursors_limit = asked.cursors_limit;
    const blk_result result = blk_bridge_editor_settings_set(editor, &settings);
    editor_out(editor);
    return native_done(result);
}

static PyObject *editor_focus(PyObject *object, PyObject *has_focus) {
    const int is_here = PyObject_IsTrue(has_focus);
    if (is_here < 0) return NULL;
    blk_bridge_editor *editor = editor_in(object);
    if (editor == NULL) return NULL;
    blk_bridge_editor_focus_set(editor, is_here != 0);
    editor_out(editor);
    Py_RETURN_NONE;
}

static PyObject *editor_rest(PyObject *object, PyObject *nothing) {
    (void)nothing;
    blk_bridge_editor *editor = editor_in(object);
    if (editor == NULL) return NULL;
    const bool is_done = blk_bridge_editor_rest(editor);
    editor_out(editor);
    return native_check(BLK_OK) ? PyBool_FromLong(is_done) : NULL;
}

// Folds -------------------------------------------------------------------------------------------

static PyObject *editor_fold_at(PyObject *object, PyObject *line) {
    uint64_t at = 0;
    if (native_place(line, &at) == 0) return NULL;
    blk_bridge_editor *editor = editor_in(object);
    if (editor == NULL) return NULL;
    const uint32_t fold = at > UINT32_MAX ? BLK_BRIDGE_FOLD_NONE
                                          : blk_bridge_editor_fold_at(editor, (uint32_t)at);
    editor_out(editor);
    return PyLong_FromUnsignedLong(fold);
}

static PyObject *editor_fold(PyObject *object, PyObject *arguments) {
    unsigned int kind = 0;
    PyObject *line = NULL;
    uint64_t at = 0;
    if (!PyArg_ParseTuple(arguments, "IO", &kind, &line)) return NULL;
    const bool has_line = !Py_IsNone(line);
    if (has_line && native_place(line, &at) == 0) return NULL;
    if (at > UINT32_MAX) return native_done(BLK_INVALID);
    blk_bridge_editor *editor = editor_in(object);
    if (editor == NULL) return NULL;
    const uint32_t short_line = (uint32_t)at;
    const blk_result result = blk_bridge_editor_fold(editor, kind, has_line ? &short_line : NULL);
    editor_out(editor);
    return native_done(result);
}

// Find --------------------------------------------------------------------------------------------

static PyObject *editor_find(PyObject *object, PyObject *arguments) {
    unsigned int flags = 0;
    PyObject *texts[2] = {NULL, NULL};
    blk_piece pieces[2] = {{.text = NULL}, {.text = NULL}};
    if (!PyArg_ParseTuple(arguments, "IOO", &flags, &texts[0], &texts[1])) return NULL;
    if (!native_piece(texts[0], &pieces[0]) || !native_piece(texts[1], &pieces[1])) return NULL;
    blk_bridge_editor *editor = editor_in(object);
    if (editor == NULL) return NULL;
    const blk_result result = blk_bridge_find(editor, flags, pieces[0], pieces[1]);
    editor_out(editor);
    return native_done(result);
}

static PyObject *editor_find_do(PyObject *object, PyObject *arguments) {
    unsigned int command = 0;
    unsigned int index = 0;
    if (!PyArg_ParseTuple(arguments, "II", &command, &index)) return NULL;
    blk_bridge_editor *editor = editor_in(object);
    if (editor == NULL) return NULL;
    const blk_result result = blk_bridge_find_do(editor, command, index);
    editor_out(editor);
    return native_done(result);
}

// `(count, at, flags, pattern)`, or `None` if nothing is searched.
static PyObject *editor_find_state(PyObject *object, PyObject *nothing) {
    (void)nothing;
    blk_finding_state state = {.size = sizeof(state)};
    blk_bridge_editor *editor = editor_in(object);
    if (editor == NULL) return NULL;
    const blk_result result = blk_bridge_find_state(editor, &state);
    editor_out(editor);
    if (result == BLK_NOTHING_TO_DO) Py_RETURN_NONE;
    if (!native_check(result)) return NULL;
    return Py_BuildValue("IIII", state.count, state.at, state.flags, state.pattern);
}

static PyObject *editor_find_matches(PyObject *object, PyObject *nothing) {
    (void)nothing;
    blk_bridge_editor *editor = editor_in(object);
    if (editor == NULL) return NULL;
    blk_bridge_bytes matches = {.used = 0};
    const blk_result result = blk_bridge_find_matches(editor, &matches);
    editor_out(editor);
    if (native_check(result == BLK_NOTHING_TO_DO ? BLK_OK : result)) {
        return native_ranges(&matches);
    }
    blk_bridge_bytes_free(&matches);
    return NULL;
}

static PyObject *editor_find_end(PyObject *object, PyObject *nothing) {
    (void)nothing;
    blk_bridge_editor *editor = editor_in(object);
    if (editor == NULL) return NULL;
    blk_bridge_find_end(editor);
    editor_out(editor);
    Py_RETURN_NONE;
}

static PyObject *editor_raw(PyObject *object, PyObject *nothing) {
    (void)nothing;
    blk_bridge_editor *editor = editor_in(object);
    if (editor == NULL) return NULL;
    void *raw = blk_bridge_editor_raw(editor);
    editor_out(editor);
    return PyLong_FromVoidPtr(raw);
}

static PyMethodDef methods[] = {
    {"close", editor_close, METH_NOARGS, NULL},
    {"compose", editor_compose, METH_VARARGS, NULL},
    {"copied", editor_copied, METH_NOARGS, NULL},
    {"edit", editor_edit, METH_O, NULL},
    {"find", editor_find, METH_VARARGS, NULL},
    {"find_do", editor_find_do, METH_VARARGS, NULL},
    {"find_end", editor_find_end, METH_NOARGS, NULL},
    {"find_matches", editor_find_matches, METH_NOARGS, NULL},
    {"find_state", editor_find_state, METH_NOARGS, NULL},
    {"focus", editor_focus, METH_O, NULL},
    {"fold", editor_fold, METH_VARARGS, NULL},
    {"fold_at", editor_fold_at, METH_O, NULL},
    {"is_closed", editor_is_closed, METH_NOARGS, NULL},
    {"raw", editor_raw, METH_NOARGS, NULL},
    {"rest", editor_rest, METH_NOARGS, NULL},
    {"run", editor_run, METH_VARARGS, NULL},
    {"select", editor_select, METH_O, NULL},
    {"selections", editor_selections, METH_NOARGS, NULL},
    {"settings", editor_settings, METH_NOARGS, NULL},
    {"settings_set", editor_settings_set, METH_VARARGS, NULL},
    {"word", editor_word, METH_O, NULL},
    {NULL, NULL, 0, NULL},
};

static PyType_Slot slots[] = {
    {Py_tp_new, editor_new},
    {Py_tp_dealloc, editor_end},
    {Py_tp_methods, methods},
    {0, NULL},
};

static PyType_Spec spec = {.name = "blinky._native.Editor",
    .basicsize = sizeof(native_editor),
    .flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_IMMUTABLETYPE,
    .slots = slots};

bool native_editor_start(PyObject *module) {
    return native_type_add(module, &spec, &native_editor_type);
}

// A frame as tuples with names, which are copies: they are good for ever. It is made in one call,
// because it is hundreds of small objects (ADR 0025 has what it takes).
#include "native.h"

#include "bridge/bridge.h"

#include <blinky.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static PyTypeObject *frame_type;
static PyTypeObject *row_type;
static PyTypeObject *piece_type;
static PyTypeObject *mark_type;
static PyTypeObject *selection_type;
static PyTypeObject *cursor_type;

// A tuple with names from its values, which it takes. NULL if one of them is.
static PyObject *tuple_of(PyTypeObject *type, PyObject *const *values, Py_ssize_t count) {
    PyObject *made = PyStructSequence_New(type);
    bool is_done = made != NULL;
    for (Py_ssize_t index = 0; index < count; index += 1) {
        is_done = is_done && values[index] != NULL;
        if (made != NULL) {
            PyStructSequence_SetItem(made, index, values[index]);
        } else {
            Py_XDECREF(values[index]);
        }
    }
    if (!is_done) Py_CLEAR(made);
    return made;
}

#define TUPLE_OF(type, ...)                                                                        \
    tuple_of(type, (PyObject *const[]){__VA_ARGS__},                                               \
        (Py_ssize_t)(sizeof((PyObject *const[]){__VA_ARGS__}) / sizeof(PyObject *)))

// Puts one in a tuple that is not read yet, and takes it. If there is none, there is no tuple.
static void tuple_put(PyObject **tuple, Py_ssize_t index, PyObject *item) {
    if (item == NULL || PyTuple_SetItem(*tuple, index, item) != 0) Py_CLEAR(*tuple);
}

PyObject *native_units(const native_view *view, uint64_t units) {
    if (view->units == 1U) return PyLong_FromUnsignedLongLong(units);
    return PyFloat_FromDouble((double)units / view->units);
}

// What the parts of one row need.
typedef struct row_reading {
    const native_view *view;
    const blk_bridge_document *document;
    const blk_frame *frame;
    const uint8_t *text; // Of the row.
    uint32_t bytes;
    bool is_plain; // Each letter has one byte.
} row_reading;

static PyObject *place_of(const row_reading *self, uint32_t byte) {
    const uint32_t place = self->is_plain
                               ? byte
                               : blk_bridge_count(self->text, byte, BLK_BRIDGE_COUNTS_POINTS);
    return PyLong_FromUnsignedLong(place);
}

// Pieces ------------------------------------------------------------------------------------------

static bool is_of_brackets(uint32_t look) {
    return look >= BLK_BRIDGE_LOOK_BRACKET_ALONE &&
           look < BLK_BRIDGE_LOOK_BRACKET_FIRST + BLK_BRIDGE_LOOK_BRACKETS;
}

static PyObject *piece_of(const row_reading *self, const blk_row_piece *piece) {
    const uint32_t *looks = &self->frame->looks[piece->looks];
    PyObject *level = NULL;
    bool is_alone = false;
    Py_ssize_t others = 0;
    for (uint32_t index = 0; index < piece->looks_count; index += 1) {
        if (!is_of_brackets(looks[index])) {
            others += 1;
        } else if (looks[index] == BLK_BRIDGE_LOOK_BRACKET_ALONE) {
            is_alone = true;
        } else if (level == NULL) {
            level = PyLong_FromLong((long)(looks[index] - BLK_BRIDGE_LOOK_BRACKET_FIRST));
        }
    }
    PyObject *own = PyTuple_New(others);
    others = 0;
    for (uint32_t index = 0; own != NULL && index < piece->looks_count; index += 1) {
        if (is_of_brackets(looks[index])) continue;
        (void)PyTuple_SetItem(own, others, PyLong_FromUnsignedLong(looks[index]));
        others += 1;
    }
    const blk_piece colour = blk_bridge_document_colour(self->document, piece->token);
    const blk_row_range range = piece->range;
    return TUPLE_OF(piece_type, native_text(&self->text[range.start], range.end - range.start),
        place_of(self, range.start), native_text(colour.text, colour.text_bytes), own,
        level == NULL ? Py_NewRef(Py_None) : level, PyBool_FromLong(is_alone));
}

static PyObject *pieces_of(const row_reading *self, const blk_frame_row *row) {
    PyObject *pieces = PyTuple_New(row->pieces_count);
    for (uint32_t index = 0; pieces != NULL && index < row->pieces_count; index += 1) {
        PyObject *piece = piece_of(self, &self->frame->pieces[row->pieces + index]);
        tuple_put(&pieces, index, piece);
    }
    return pieces;
}

// Marks and selections ----------------------------------------------------------------------------

// The ones that only paint letters are in the pieces.
static bool is_seen(const blk_row_decoration *one) {
    return (one->row_flags & BLK_ROW_IS_HIDDEN) == 0 &&
           (one->decoration.paint & ~BLK_PAINT_TEXT) != 0;
}

static PyObject *marks_of(const row_reading *self, const blk_frame_row *row) {
    const blk_row_decoration *all = &self->frame->decorations[row->decorations];
    Py_ssize_t count = 0;
    for (uint32_t index = 0; index < row->decorations_count; index += 1) {
        if (is_seen(&all[index])) count += 1;
    }
    PyObject *marks = PyTuple_New(count);
    Py_ssize_t place = 0;
    for (uint32_t index = 0; marks != NULL && index < row->decorations_count; index += 1) {
        const blk_row_decoration *one = &all[index];
        if (!is_seen(one)) continue;
        const bool is_whole = (one->decoration.flags & BLK_DECORATION_WHOLE_LINE) != 0;
        PyObject *mark = TUPLE_OF(mark_type, place_of(self, one->range.start),
            place_of(self, one->range.end), PyLong_FromUnsignedLong(one->decoration.look),
            PyBool_FromLong(is_whole), PyBool_FromLong((one->row_flags & BLK_ROW_STARTS) != 0),
            PyBool_FromLong((one->row_flags & BLK_ROW_ENDS) != 0));
        tuple_put(&marks, place, mark);
        place += 1;
    }
    return marks;
}

static PyObject *selection_of(const row_reading *self, const blk_frame_selection *one) {
    return TUPLE_OF(selection_type, place_of(self, one->range.start),
        place_of(self, one->range.end), PyBool_FromLong(one->selection == 0),
        PyBool_FromLong((one->row_flags & BLK_ROW_ENDS) == 0));
}

// They are in the order of their rows, so each row goes on from the one before it.
static PyObject *selections_of(const row_reading *self, uint32_t row, uint32_t *at) {
    const blk_frame *frame = self->frame;
    const uint32_t first = *at;
    while (*at < frame->selections_count && frame->selections[*at].row == row) *at += 1;
    PyObject *selections = PyTuple_New(*at - first);
    for (uint32_t index = first; selections != NULL && index < *at; index += 1) {
        tuple_put(&selections, index - first, selection_of(self, &frame->selections[index]));
    }
    return selections;
}

// Rows --------------------------------------------------------------------------------------------

static row_reading reading_of(
    const native_view *view, const blk_frame *frame, const blk_frame_row *row) {
    const uint8_t *text = &frame->text[row->text];
    return (row_reading){.view = view,
        .document = blk_bridge_editor_document(blk_bridge_view_editor(view->view)),
        .frame = frame,
        .text = text,
        .bytes = row->bytes,
        .is_plain = blk_bridge_count(text, row->bytes, BLK_BRIDGE_COUNTS_POINTS) == row->bytes};
}

static PyObject *row_of(const row_reading *self, const blk_frame_row *row, PyObject *selections) {
    const int64_t y = (int64_t)(row->top - self->frame->scroll_top);
    return TUPLE_OF(row_type, native_text(self->text, self->bytes),
        PyLong_FromUnsignedLong(row->line), PyBool_FromLong(row->row_in_line == 0),
        PyLong_FromLongLong(y), PyLong_FromUnsignedLong(row->height),
        native_units(self->view, row->start_width), native_units(self->view, row->width),
        pieces_of(self, row), marks_of(self, row), selections,
        PyLong_FromUnsignedLongLong(blk_bridge_row_stamp(self->view->view, row)));
}

static PyObject *rows_of(const native_view *view, const blk_frame *frame) {
    uint32_t selected = 0;
    PyObject *rows = PyTuple_New(frame->rows_count);
    for (uint32_t index = 0; rows != NULL && index < frame->rows_count; index += 1) {
        const blk_frame_row *one = &frame->rows[index];
        const row_reading reading = reading_of(view, frame, one);
        PyObject *row = row_of(&reading, one, selections_of(&reading, index, &selected));
        tuple_put(&rows, index, row);
    }
    return rows;
}

static PyObject *cursors_of(const native_view *view, const blk_frame *frame) {
    PyObject *cursors = PyTuple_New(frame->cursors_count);
    for (uint32_t index = 0; cursors != NULL && index < frame->cursors_count; index += 1) {
        const blk_frame_cursor *one = &frame->cursors[index];
        const row_reading reading = reading_of(view, frame, &frame->rows[one->row]);
        PyObject *cursor = TUPLE_OF(cursor_type, PyLong_FromUnsignedLong(one->row),
            place_of(&reading, one->at), PyBool_FromLong(one->selection == 0));
        tuple_put(&cursors, index, cursor);
    }
    return cursors;
}

PyObject *native_frame(const native_view *view, const blk_frame *frame) {
    PyObject *made = TUPLE_OF(frame_type, rows_of(view, frame), cursors_of(view, frame),
        PyBool_FromLong(frame->is_late != 0), PyLong_FromUnsignedLongLong(frame->scroll_top),
        PyLong_FromUnsignedLong(frame->scroll_left));
    // A number inside of a tuple may have had no memory.
    if (PyErr_Occurred() != NULL) Py_CLEAR(made);
    return made;
}

// The types ---------------------------------------------------------------------------------------

static PyStructSequence_Field frame_fields[] = {
    {"rows", "The ones on the screen, from the top."},
    {"cursors", "The ones on the screen, in the order of the text."},
    {"is_late", "Some colours are not the right ones yet: the next frames go on."},
    {"scroll_top", "Where the screen starts."},
    {"scroll_left", "What is hidden at its left."},
    {NULL, NULL},
};
static PyStructSequence_Field row_fields[] = {
    {"text", "Its letters."},
    {"line", "The number of its line, from zero."},
    {"is_first", "It is the first row of its line: the one that shows the number."},
    {"y", "Where it goes on the screen. The first one may start above it."},
    {"height", "How tall it is."},
    {"left", "The blanks before it, if its line goes on from the row before."},
    {"width", "Where its text ends."},
    {"pieces", "Its letters again, cut where the way to paint them changes."},
    {"marks", "What is painted behind its letters, the first one first."},
    {"selections", "What is selected in it."},
    {"stamp", "Another number only if something that is painted in it changed."},
    {NULL, NULL},
};
static PyStructSequence_Field piece_fields[] = {
    {"text", "Its letters."},
    {"start", "Where it starts in the text of its row."},
    {"colour", "What it is, as `keyword.python`, or nothing. A theme looks for its longest start."},
    {"looks", "The ones of the marks that change its letters."},
    {"level", "How many pairs are around it, up to 5 and then again, if it is a bracket."},
    {"is_alone", "It is a bracket without its pair."},
    {NULL, NULL},
};
static PyStructSequence_Field mark_fields[] = {
    {"start", "Where it starts in the text of the row."},
    {"end", "Where it ends."},
    {"look", "The number of the app, or one of the `LOOK_...`."},
    {"is_whole_line", "It is as wide as the screen."},
    {"starts", "It starts in this row, and not in one before."},
    {"ends", "It ends in this row."},
    {NULL, NULL},
};
static PyStructSequence_Field selection_fields[] = {
    {"start", "Where it starts in the text of the row."},
    {"end", "Where it ends."},
    {"is_main", "It is the one of the main cursor."},
    {"goes_on", "It goes on in the next row, so the line break is selected too."},
    {NULL, NULL},
};
static PyStructSequence_Field cursor_fields[] = {
    {"row", "Its place in the rows of the frame."},
    {"at", "Its place in the text of that row."},
    {"is_main", "It is the main one."},
    {NULL, NULL},
};

static bool tuple_start(PyObject *module, PyStructSequence_Desc description, PyTypeObject **type) {
    *type = PyStructSequence_NewType(&description);
    return *type != NULL && PyModule_AddType(module, *type) == 0;
}

bool native_frame_start(PyObject *module) {
    return tuple_start(module,
               (PyStructSequence_Desc){"blinky.Frame", "What is on the screen.", frame_fields, 5},
               &frame_type) &&
           tuple_start(module,
               (PyStructSequence_Desc){"blinky.Row", "A row of the screen.", row_fields, 11},
               &row_type) &&
           tuple_start(module,
               (PyStructSequence_Desc){
                   "blinky.Piece", "Letters that are painted in one way.", piece_fields, 6},
               &piece_type) &&
           tuple_start(module,
               (PyStructSequence_Desc){
                   "blinky.RowMark", "The part of a mark that is in a row.", mark_fields, 6},
               &mark_type) &&
           tuple_start(module,
               (PyStructSequence_Desc){"blinky.RowSelection",
                   "The part of a selection that is in a row.", selection_fields, 4},
               &selection_type) &&
           tuple_start(module,
               (PyStructSequence_Desc){
                   "blinky.Cursor", "A cursor on the screen.", cursor_fields, 3},
               &cursor_type);
}

// Reading a text, the one of a document or of a snapshot.
#include "native.h"

#include "bridge/bridge.h"

#include <blinky.h>

#include <stdint.h>

PyObject *native_text_size(const blk_bridge_text *text) {
    const blk_place end = blk_text_end(text->text);
    return Py_BuildValue("KK", (unsigned long long)blk_bridge_text_place(text, &end),
        (unsigned long long)end.line + 1U);
}

PyObject *native_text_read(const blk_bridge_text *text, PyObject *arguments) {
    uint64_t start = 0;
    uint64_t end = 0;
    blk_range range = {.start = 0};
    if (!PyArg_ParseTuple(arguments, "O&O&", native_place, &start, native_place, &end)) return NULL;
    if (!native_check(blk_bridge_text_range(text, start, end, &range))) return NULL;
    blk_bridge_bytes copy = {.used = 0};
    const uint64_t bytes = range.end - range.start;
    if (!blk_bridge_bytes_grow(&copy, bytes + 1U)) return PyErr_NoMemory();
    blk_bridge_text_copy(text, range, copy.items);
    PyObject *read = native_text(copy.items, bytes);
    blk_bridge_bytes_free(&copy);
    return read;
}

PyObject *native_text_line(const blk_bridge_text *text, PyObject *arguments) {
    uint64_t line = 0;
    blk_range places = {.start = 0};
    if (!PyArg_ParseTuple(arguments, "O&", native_place, &line)) return NULL;
    if (!native_check(blk_bridge_text_line(text, line, &places))) return NULL;
    return Py_BuildValue("KK", (unsigned long long)places.start, (unsigned long long)places.end);
}

PyObject *native_text_place(const blk_bridge_text *text, PyObject *arguments) {
    blk_position position = {.line = 0};
    unsigned int encoding = 0;
    uint64_t place = 0;
    if (!PyArg_ParseTuple(arguments, "O&O&I", native_place, &position.line, native_place,
            &position.column, &encoding)) {
        return NULL;
    }
    if (!native_check(blk_bridge_text_position_find(text, position, encoding, &place))) return NULL;
    return PyLong_FromUnsignedLongLong(place);
}

PyObject *native_text_position(const blk_bridge_text *text, PyObject *arguments) {
    blk_position position = {.line = 0};
    unsigned int encoding = 0;
    uint64_t byte = 0;
    uint64_t place = 0;
    if (!PyArg_ParseTuple(arguments, "O&I", native_place, &place, &encoding)) return NULL;
    if (!native_check(blk_bridge_text_byte(text, place, &byte))) return NULL;
    if (!native_check(blk_text_position_of(text->text, byte, encoding, &position))) return NULL;
    return Py_BuildValue(
        "KK", (unsigned long long)position.line, (unsigned long long)position.column);
}

PyObject *native_text_byte(const blk_bridge_text *text, PyObject *arguments) {
    uint64_t byte = 0;
    uint64_t place = 0;
    if (!PyArg_ParseTuple(arguments, "O&", native_place, &place)) return NULL;
    if (!native_check(blk_bridge_text_byte(text, place, &byte))) return NULL;
    return PyLong_FromUnsignedLongLong(byte);
}

PyObject *native_text_place_of_byte(const blk_bridge_text *text, PyObject *arguments) {
    uint64_t byte = 0;
    uint64_t place = 0;
    if (!PyArg_ParseTuple(arguments, "O&", native_place, &byte)) return NULL;
    if (!native_check(blk_bridge_text_count(text, byte, &place))) return NULL;
    return PyLong_FromUnsignedLongLong(place);
}

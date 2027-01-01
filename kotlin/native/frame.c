// A frame in one list of numbers, the letters of all its rows and the names of its colours. An
// object that C makes costs much more than one that Kotlin makes, so `Frame.kt` makes them. Both go
// in the same order, which is this one:
//
//     scroll_top (2), scroll_left, is_late, rows, cursors
//     each row: letters, line, is_first, y, height, left, width, stamp (2), pieces, marks,
//     selections
//         each piece: start, end, colour, level (-1 is none), is_alone, looks, and each one of them
//         each mark: start, end, look, is_whole_line, starts, ends
//         each selection: start, end, is_main, goes_on
//     each cursor: row, at, is_main
#include "native.h"

#include "bridge/bridge.h"

#include <blinky.h>
#include <jni.h>

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

typedef struct packing {
    const blk_bridge_view *view;
    const blk_frame *frame;
    const uint8_t *text; // Of the row.
    native_list list;
    float units;
    bool is_plain; // Each letter of the row has one byte.
    uint32_t selection;
    blk_bridge_bytes colours; // The token of each different one.
} packing;

static void at_put(packing *self, uint32_t byte) {
    native_put(&self->list,
        self->is_plain ? byte : blk_bridge_count(self->text, byte, BLK_BRIDGE_COUNTS_UNITS));
}

static bool is_of_brackets(uint32_t look) {
    return look >= BLK_BRIDGE_LOOK_BRACKET_ALONE &&
           look < BLK_BRIDGE_LOOK_BRACKET_FIRST + BLK_BRIDGE_LOOK_BRACKETS;
}

// The place of a colour in the list of names. A screen has some tens of different ones.
static uint32_t colour_find(packing *self, uint32_t token) {
    const uint32_t *tokens = (const uint32_t *)(const void *)self->colours.items;
    const uint32_t count = (uint32_t)(self->colours.used / sizeof(token));
    for (uint32_t index = 0; index < count; index += 1) {
        if (tokens[index] == token) return index;
    }
    if (blk_bridge_bytes_grow(&self->colours, sizeof(token))) {
        (void)memcpy(&self->colours.items[self->colours.used], &token, sizeof(token));
        self->colours.used += sizeof(token);
    } else {
        self->list.result = BLK_OUT_OF_MEMORY;
    }
    return count;
}

static void piece_put(packing *self, const blk_row_piece *piece) {
    const uint32_t *looks = &self->frame->looks[piece->looks];
    uint32_t level = UINT32_MAX;
    uint32_t is_alone = 0;
    uint32_t others = 0;
    for (uint32_t index = 0; index < piece->looks_count; index += 1) {
        if (!is_of_brackets(looks[index])) {
            others += 1;
        } else if (looks[index] == BLK_BRIDGE_LOOK_BRACKET_ALONE) {
            is_alone = 1;
        } else if (level == UINT32_MAX) {
            level = looks[index] - BLK_BRIDGE_LOOK_BRACKET_FIRST;
        }
    }
    at_put(self, piece->range.start);
    at_put(self, piece->range.end);
    native_put(&self->list, colour_find(self, piece->token));
    native_put(&self->list, level);
    native_put(&self->list, is_alone);
    native_put(&self->list, others);
    for (uint32_t index = 0; index < piece->looks_count; index += 1) {
        if (!is_of_brackets(looks[index])) native_put(&self->list, looks[index]);
    }
}

// The ones that only paint letters are in the pieces.
static bool is_seen(const blk_row_decoration *one) {
    return (one->row_flags & BLK_ROW_IS_HIDDEN) == 0 &&
           (one->decoration.paint & ~BLK_PAINT_TEXT) != 0;
}

static uint32_t is_on(uint32_t flags, uint32_t flag) {
    return (flags & flag) != 0 ? 1U : 0U;
}

static uint32_t marks_count(const blk_row_decoration *all, uint32_t count) {
    uint32_t seen = 0;
    for (uint32_t index = 0; index < count; index += 1) seen += is_seen(&all[index]) ? 1U : 0U;
    return seen;
}

static void marks_put(packing *self, const blk_row_decoration *all, uint32_t count) {
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_row_decoration *one = &all[index];
        if (!is_seen(one)) continue;
        at_put(self, one->range.start);
        at_put(self, one->range.end);
        native_put(&self->list, one->decoration.look);
        native_put(&self->list, is_on(one->decoration.flags, BLK_DECORATION_WHOLE_LINE));
        native_put(&self->list, is_on(one->row_flags, BLK_ROW_STARTS));
        native_put(&self->list, is_on(one->row_flags, BLK_ROW_ENDS));
    }
}

static void row_start(packing *self, const blk_frame_row *row) {
    self->text = &self->frame->text[row->text];
    self->is_plain = blk_bridge_count(self->text, row->bytes, BLK_BRIDGE_COUNTS_UNITS) ==
                     row->bytes;
}

// The selections are in the order of their rows, so each row goes on from the one before it.
static void row_put(packing *self, uint32_t index) {
    const blk_frame *frame = self->frame;
    const blk_frame_row *row = &frame->rows[index];
    const blk_row_decoration *decorations = &frame->decorations[row->decorations];
    const uint32_t first = self->selection;
    uint32_t end = first;
    while (end < frame->selections_count && frame->selections[end].row == index) end += 1;
    row_start(self, row);
    at_put(self, row->bytes);
    native_put(&self->list, row->line);
    native_put(&self->list, row->row_in_line == 0 ? 1U : 0U);
    native_put(&self->list, (uint32_t)(row->top - frame->scroll_top));
    native_put(&self->list, row->height);
    native_put_float(&self->list, (float)row->start_width / self->units);
    native_put_float(&self->list, (float)row->width / self->units);
    native_put_long(&self->list, blk_bridge_row_stamp(self->view, row));
    native_put(&self->list, row->pieces_count);
    native_put(&self->list, marks_count(decorations, row->decorations_count));
    native_put(&self->list, end - first);
    for (uint32_t at = 0; at < row->pieces_count; at += 1) {
        piece_put(self, &frame->pieces[row->pieces + at]);
    }
    marks_put(self, decorations, row->decorations_count);
    for (uint32_t at = first; at < end; at += 1) {
        const blk_frame_selection *one = &frame->selections[at];
        at_put(self, one->range.start);
        at_put(self, one->range.end);
        native_put(&self->list, one->selection == 0 ? 1U : 0U);
        native_put(&self->list, is_on(one->row_flags, BLK_ROW_ENDS) ^ 1U);
    }
    self->selection = end;
}

static jobjectArray colours_of(JNIEnv *env, const packing *self) {
    const blk_bridge_document *document = blk_bridge_editor_document(
        blk_bridge_view_editor(self->view));
    const uint32_t *tokens = (const uint32_t *)(const void *)self->colours.items;
    const uint32_t count = (uint32_t)(self->colours.used / sizeof(uint32_t));
    const jclass strings = (*env)->FindClass(env, "java/lang/String");
    if (strings == NULL) return NULL;
    const jobjectArray names = (*env)->NewObjectArray(env, (jsize)count, strings, NULL);
    for (uint32_t index = 0; names != NULL && index < count; index += 1) {
        const blk_piece name = blk_bridge_document_colour(document, tokens[index]);
        const jstring one = native_text(env, name.text, name.text_bytes);
        if (one == NULL) return NULL;
        (*env)->SetObjectArrayElement(env, names, (jsize)index, one);
        (*env)->DeleteLocalRef(env, one);
    }
    return names;
}

// The letters of all the rows, one after another.
static jstring letters_of(JNIEnv *env, const blk_frame *frame) {
    blk_bridge_bytes all = {.used = 0};
    jstring made = NULL;
    // No row has a letter that is not in the text of the frame, and none is there twice.
    if (native_check(env, blk_bridge_bytes_grow(&all, (uint64_t)frame->text_bytes + 1U)
                              ? BLK_OK
                              : BLK_OUT_OF_MEMORY)) {
        for (uint32_t index = 0; index < frame->rows_count; index += 1) {
            const blk_frame_row *row = &frame->rows[index];
            if (row->bytes == 0) continue;
            (void)memcpy(&all.items[all.used], &frame->text[row->text], row->bytes);
            all.used += row->bytes;
        }
        made = native_text(env, all.items, all.used);
    }
    blk_bridge_bytes_free(&all);
    return made;
}

static void frame_put(packing *self) {
    const blk_frame *frame = self->frame;
    native_put_long(&self->list, frame->scroll_top);
    native_put(&self->list, frame->scroll_left);
    native_put(&self->list, frame->is_late);
    native_put(&self->list, frame->rows_count);
    native_put(&self->list, frame->cursors_count);
    for (uint32_t index = 0; index < frame->rows_count; index += 1) row_put(self, index);
    for (uint32_t index = 0; index < frame->cursors_count; index += 1) {
        const blk_frame_cursor *one = &frame->cursors[index];
        row_start(self, &frame->rows[one->row]);
        native_put(&self->list, one->row);
        at_put(self, one->at);
        native_put(&self->list, one->selection == 0 ? 1U : 0U);
    }
}

jobjectArray native_frame(JNIEnv *env, const blk_bridge_view *view, const blk_frame *frame) {
    const native_view *context = blk_bridge_view_context(view);
    packing self = {.view = view, .frame = frame, .units = (float)context->units};
    frame_put(&self);
    const jintArray numbers = native_ints(env, &self.list);
    const jstring letters = numbers == NULL ? NULL : letters_of(env, frame);
    const jobjectArray colours = letters == NULL ? NULL : colours_of(env, &self);
    blk_bridge_bytes_free(&self.colours);
    const jclass objects = colours == NULL ? NULL : (*env)->FindClass(env, "java/lang/Object");
    const jobjectArray all = objects == NULL ? NULL : (*env)->NewObjectArray(env, 3, objects, NULL);
    if (all == NULL) return NULL;
    (*env)->SetObjectArrayElement(env, all, 0, numbers);
    (*env)->SetObjectArrayElement(env, all, 1, letters);
    (*env)->SetObjectArrayElement(env, all, 2, colours);
    return all;
}

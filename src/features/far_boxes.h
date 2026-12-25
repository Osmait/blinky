// What the small window has that shows an edit out of the screen: the first line that changes, or
// the one to go to, as much of it as fits. `far_place.h` says where the window goes.
#pragma once

#include "base/units.h"
#include "features/edit_boxes.h"
#include "features/edit_measure.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_far_boxes_question {
    const bk_edit_boxes_question *edit;
    uint32_t line; // Where the window goes, which is seen.
    bk_byte place; // With `is_place`, what it shows.
    bool is_place;
} bk_far_boxes_question;

/// False if the window does not fit.
bool bk_far_boxes_make(
    bk_edit_boxes *self, bk_edit_measure *measure, const bk_far_boxes_question *question);

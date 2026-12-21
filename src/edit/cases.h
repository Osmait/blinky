// The actions of Monaco that write text in another case: `editor.action.transformTo*`. Each one
// takes the text of a selection, or the word at an empty one, and writes it as JavaScript does
// with the regular expressions of `linesOperations`.
//
// Some take more than one step, as a few `replace` one after the other: each step reads the text
// that the one before wrote.
#pragma once

#include "edit/editor.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

/// How many steps a way takes.
uint32_t bk_case_steps(bk_case_way way);

/// One step of a way on a text of UTF-8. With `to` NULL it only counts; the answer is how many
/// bytes it writes.
uint32_t bk_case_write(bk_case_way way, uint32_t step, bk_name text, uint8_t *to);

/// Whether `toLowerCase` of JavaScript gives the same for both texts, which are UTF-8.
bool bk_case_is_same_lower(bk_name first, bk_name second);

/// Runs BK_DO_CASE.
bk_done bk_cases_do(bk_editor *editor, const bk_do *command);

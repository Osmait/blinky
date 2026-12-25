// Edits of the app through an editor, against a plain text that is edited by hand from its last
// edit to its first, and against an app that edits the document beside its editor.
#pragma once

#include <stdint.h>

void editor_edit_model_run(const uint8_t *data, uint32_t size_bytes);

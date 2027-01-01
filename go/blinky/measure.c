#include "measure.h"

#include <blinky.h>
#include <bridge/bridge.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bool measured(void *context, blk_letter_width *letters, uint32_t count) {
    return blinky_go_measure((uintptr_t)context, letters, count) != 0;
}

blk_result blinky_go_view_open(blk_bridge_editor *editor, const blk_view_settings *settings,
    uintptr_t view, blk_bridge_view **opened) {
    // Nobody reads through it: it is only the number that comes back.
    void *context = (void *)view; // NOLINT(performance-no-int-to-ptr): and it was never a pointer.
    const blk_bridge_view_options options = {
        .settings = settings, .measure = view == 0 ? NULL : measured, .context = context};
    return blk_bridge_view_open(editor, &options, opened);
}

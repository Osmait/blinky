#include "view/zone_place.h"

#include "text/marks.h"
#include "view/projection.h"
#include "view/vertical.h"

#include <stdint.h>

bk_box zone_place(bk_projection *projection, bk_mark zone) {
    uint64_t height = 0;
    while (height < bk_vertical_height(projection)) {
        const bk_vertical_spot spot = bk_vertical_at(projection, height);
        if (spot.zone == zone.index) return spot.box;
        height = spot.box.top + spot.box.height;
    }
    return (bk_box){.height = 0};
}

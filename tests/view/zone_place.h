// Where a zone is, for the tests.
#pragma once

#include "text/marks.h"
#include "view/projection.h"
#include "view/vertical.h"

/// It goes down from the first row until it finds it. The height is zero if it is not seen.
bk_box zone_place(bk_projection *projection, bk_mark zone);

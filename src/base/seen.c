#include "base/seen.h"

#ifdef BLK_SEEN
atomic_bool bk_seen[BK_SITUATIONS_COUNT];
#else
_Static_assert(BK_SITUATIONS_COUNT > 0, "The library has nothing of this, and not even a file");
#endif

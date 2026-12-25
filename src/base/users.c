#include "base/users.h"

#include "base/assert.h"

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void bk_users_open(bk_users *users) {
    BK_ASSERT(users != NULL);
    atomic_init(&users->count, 0U);
    BK_ASSERT(!bk_users_has_any(users));
}

bool bk_users_has_any(const bk_users *users) {
    BK_ASSERT(users != NULL);
    const uint32_t count = atomic_load_explicit(&users->count, memory_order_acquire);
    BK_ASSERT(count < UINT32_MAX);
    return count > 0;
}

void bk_users_use(bk_users **used, bk_users *now) {
    BK_ASSERT(used != NULL);
    bk_users *before = *used;
    if (now != NULL) {
        const uint32_t count = atomic_fetch_add_explicit(&now->count, 1U, memory_order_relaxed);
        BK_ASSERT(count < UINT32_MAX - 1U);
    }
    if (before != NULL) {
        const uint32_t count = atomic_fetch_sub_explicit(&before->count, 1U, memory_order_release);
        BK_ASSERT(count > 0);
    }
    *used = now;
}

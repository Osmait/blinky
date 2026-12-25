// How many objects use another one. An app that destroys something while others still use it finds
// out there, and not later, when they read memory that was given back.
//
// Whoever uses something keeps a pointer to its count, which is NULL while it uses nothing:
//
//     bk_users_use(&self->colours, &colours->users); // From now on, and not the ones before.
//     bk_users_use(&self->colours, NULL);            // Before it is destroyed.
//
// And what is used says so before it goes: BK_ASSERT(!bk_users_has_any(&colours->users)).
#pragma once

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

/// Languages are used from any thread, so the count is atomic.
typedef struct bk_users {
    _Atomic(uint32_t) count;
} bk_users;

/// Nobody uses it yet.
void bk_users_open(bk_users *users);

bool bk_users_has_any(const bk_users *users);

/// `*used` is what somebody uses, or NULL, and from now on it is `now`, or nothing with NULL.
void bk_users_use(bk_users **used, bk_users *now);

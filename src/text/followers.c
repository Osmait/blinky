#include "text/followers.h"

#include "base/assert.h"
#include "base/result.h"
#include "text/change.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_result bk_followers_add(bk_document *document, const bk_follower *follower) {
    bk_followers *followers = &document->followers;
    BK_ASSERT(follower->context != NULL);
    BK_ASSERT(follower->follow != NULL || follower->finish != NULL);
    for (uint32_t index = 0; index < followers->count; index += 1) {
        BK_ASSERT(followers->of[index].context != follower->context);
    }
    if (followers->count == BK_FOLLOWERS_MAX) return BK_LIMIT_REACHED;
    followers->of[followers->count] = *follower;
    followers->count += 1;
    return BK_OK;
}

void bk_followers_remove(bk_document *document, const void *context) {
    bk_followers *followers = &document->followers;
    BK_ASSERT(followers->count > 0);
    BK_ASSERT(followers->count <= BK_FOLLOWERS_MAX);
    uint32_t kept = 0;
    for (uint32_t index = 0; index < followers->count; index += 1) {
        if (followers->of[index].context == context) continue;
        followers->of[kept] = followers->of[index];
        kept += 1;
    }
    BK_ASSERT(kept + 1U == followers->count);
    followers->count = kept;
}

void bk_followers_own_add(bk_document *document, bk_follower_own *own) {
    BK_ASSERT(own->follower.context != NULL);
    BK_ASSERT(own->follower.follow != NULL);
    own->next = document->followers.own;
    document->followers.own = own;
}

void bk_followers_own_remove(bk_document *document, const bk_follower_own *own) {
    BK_ASSERT(own != NULL);
    bk_follower_own **at = &document->followers.own;
    while (*at != NULL && *at != own) at = &(*at)->next;
    BK_ASSERT(*at == own);
    *at = own->next;
}

void bk_followers_leave(bk_document *document, const bk_change *change, bool moves_all) {
    const bk_followers *followers = &document->followers;
    BK_ASSERT(followers->count <= BK_FOLLOWERS_MAX);
    if (followers->count == 0 && followers->own == NULL) return;
    const bk_reader reader = bk_document_reader(document);
    for (uint32_t index = 0; index < followers->count; index += 1) {
        const bk_follower *follower = &followers->of[index];
        if (follower->leave == NULL) continue;
        follower->leave(follower->context, &reader, change, moves_all);
    }
    for (const bk_follower_own *own = followers->own; own != NULL; own = own->next) {
        const bk_follower *follower = &own->follower;
        if (follower->leave == NULL) continue;
        follower->leave(follower->context, &reader, change, moves_all);
    }
}

void bk_followers_follow(bk_document *document, const bk_change *change) {
    const bk_followers *followers = &document->followers;
    BK_ASSERT(followers->count <= BK_FOLLOWERS_MAX);
    if (followers->count == 0 && followers->own == NULL) return;
    const bk_reader reader = bk_document_reader(document);
    for (uint32_t index = 0; index < followers->count; index += 1) {
        const bk_follower *follower = &followers->of[index];
        if (follower->follow != NULL) follower->follow(follower->context, &reader, change);
    }
    for (const bk_follower_own *own = followers->own; own != NULL; own = own->next) {
        own->follower.follow(own->follower.context, &reader, change);
    }
}

void bk_followers_finish(bk_document *document) {
    const bk_followers *followers = &document->followers;
    BK_ASSERT(followers->count <= BK_FOLLOWERS_MAX);
    if (followers->count == 0 && followers->own == NULL) return;
    const bk_reader reader = bk_document_reader(document);
    BK_ASSERT(reader.nodes != NULL);
    for (uint32_t index = 0; index < followers->count; index += 1) {
        const bk_follower *follower = &followers->of[index];
        if (follower->finish != NULL) follower->finish(follower->context, &reader);
    }
    for (const bk_follower_own *own = followers->own; own != NULL; own = own->next) {
        const bk_follower *follower = &own->follower;
        if (follower->finish != NULL) follower->finish(follower->context, &reader);
    }
}

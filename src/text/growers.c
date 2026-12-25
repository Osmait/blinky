#include "text/growers.h"

#include "base/assert.h"
#include "base/result.h"
#include "text/document.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void bk_growers_add(bk_document *document, bk_grower *grower) {
    BK_ASSERT(grower->prepare != NULL);
    BK_ASSERT(grower->finish != NULL);
    grower->next = document->growers;
    document->growers = grower;
}

void bk_growers_remove(bk_document *document, const bk_grower *grower) {
    BK_ASSERT(document != NULL);
    bk_grower **at = &document->growers;
    while (*at != NULL && *at != grower) at = &(*at)->next;
    BK_ASSERT(*at == grower);
    *at = grower->next;
}

bk_result bk_growers_prepare(const bk_document *document, uint64_t text_bytes_max) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(text_bytes_max > document->limits.text_bytes_max);
    bk_result result = BK_OK;
    for (const bk_grower *one = document->growers; one != NULL && result == BK_OK;
        one = one->next) {
        result = one->prepare(one->context, text_bytes_max);
    }
    if (result != BK_OK) bk_growers_finish(document, false);
    return result;
}

void bk_growers_finish(const bk_document *document, bool is_good) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(document->regions_count > 0);
    for (const bk_grower *one = document->growers; one != NULL; one = one->next) {
        one->finish(one->context, is_good);
    }
}

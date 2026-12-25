// Objects of the layers above that need more room when a document gets it: its colours, its
// brackets, how its lines start. `bk_document_reserve` tells them, because the text does not know
// what they are. ADR 0020 says why it is done so, and `docs/budgets/helpers.md` what it costs.
#pragma once

#include "base/result.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_document bk_document;

typedef struct bk_grower bk_grower;

struct bk_grower {
    void *context;
    /// Asks for all the memory that it needs with so many bytes of text, more than before, and
    /// changes nothing else.
    bk_result (*prepare)(void *context, uint64_t text_bytes_max);
    /// After everybody prepared, or somebody could not. With `is_good`, it uses its new room, and
    /// this cannot fail. If not, it gives back what it asked for, if it did.
    void (*finish)(void *context, bool is_good);
    bk_grower *next;
};

/// It stays where it is until it is removed, before the document goes.
void bk_growers_add(bk_document *document, bk_grower *grower);
void bk_growers_remove(bk_document *document, const bk_grower *grower);

/// If one cannot, the result is why, and nobody has anything left.
bk_result bk_growers_prepare(const bk_document *document, uint64_t text_bytes_max);
void bk_growers_finish(const bk_document *document, bool is_good);

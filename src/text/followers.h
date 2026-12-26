// Objects of the layers above that follow every change of a document, whoever makes it: an editor,
// the app, undo. Each one says what to do, because the text does not know what they are (D15).
#pragma once

#include "base/result.h"
#include "text/change.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_document bk_document;

/// Sixteen views, which are one each, and as many more for what the app has. `BLK_FOLLOWERS_MAX`
/// tells it to the app.
#define BK_FOLLOWERS_MAX 32U

typedef struct bk_follower {
    void *context; // It is also its name. Any of the others is NULL if there is nothing to do then.
    /// Before each change, while the old text can be read. `moves_all`: BLK_EDIT_MOVES_ANCHORS.
    void (*leave)(void *context, const bk_reader *reader, const bk_change *change, bool moves_all);
    /// After it, with the new text.
    void (*follow)(void *context, const bk_reader *reader, const bk_change *change);
    /// After the last change of a command, with the text that it leaves. Who does something for
    /// each line may do here at once what all the changes need. Nobody asks it anything before.
    void (*finish)(void *context, const bk_reader *reader);
} bk_follower;

typedef struct bk_followers {
    bk_follower of[BK_FOLLOWERS_MAX];
    uint32_t count;
} bk_followers;

/// Adds one, which lives until it is removed. They are called in the order that they came.
/// `BK_LIMIT_REACHED` if there are `BK_FOLLOWERS_MAX`.
bk_result bk_followers_add(bk_document *document, const bk_follower *follower);
void bk_followers_remove(bk_document *document, const void *context);

void bk_followers_leave(bk_document *document, const bk_change *change, bool moves_all);
void bk_followers_follow(bk_document *document, const bk_change *change);
void bk_followers_finish(bk_document *document);

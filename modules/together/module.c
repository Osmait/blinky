// Creates it, makes it larger, and destroys it. All the memory is one block, and a larger one
// takes its place. The struct that the app has is in another one, which never moves.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_together.h"

#include "base/app_memory.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "together/app_structs.h"
#include "together/edits.h"
#include "together/inbox.h"
#include "together/letters.h"
#include "together/objects.h"
#include "together/people.h"
#include "together/runs.h"
#include "together/wire.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FRESH_BYTES (256U * 1024U)
#define RUNS_USUAL 65536U
#define EDITS_USUAL 65536U
#define KEPT_BYTES_USUAL (1024U * 1024U)
#define INBOX_BYTES_USUAL (1024U * 1024U)
#define MESSAGES_USUAL 1024U
#define WRITES_USUAL 16384U
#define PEOPLE_USUAL 256U
#define PRESENT_USUAL 32U
#define SELECTIONS_USUAL 64U
/// Of any limit, so that no index is a special one.
#define LIMIT_MAX (UINT32_MAX / 2U)

_Static_assert(BLK_TOGETHER_FULL_RUNS == BK_FULL_RUNS, "the same numbers");
_Static_assert(BLK_TOGETHER_FULL_EDITS == BK_FULL_EDITS, "the same numbers");
_Static_assert(BLK_TOGETHER_FULL_KEPT == BK_FULL_KEPT, "the same numbers");
_Static_assert(BLK_TOGETHER_FULL_PEOPLE == BK_FULL_PEOPLE, "the same numbers");
_Static_assert(BLK_TOGETHER_FULL_INBOX == BK_FULL_INBOX, "the same numbers");
_Static_assert(BLK_TOGETHER_FULL_MESSAGES == BK_FULL_MESSAGES, "the same numbers");
_Static_assert(BLK_TOGETHER_FULL_WRITES == BK_FULL_WRITES, "the same numbers");
_Static_assert(BLK_TOGETHER_FULL_DOCUMENT == BK_FULL_DOCUMENT, "the same numbers");
_Static_assert(BLK_TOGETHER_FULL_COUNT == BK_FULL_COUNT, "the same numbers");
_Static_assert(BLK_TOGETHER_FULL_PRESENT == BK_FULL_PRESENT, "the same numbers");

static uint32_t module_limit(uint32_t given, uint32_t usual) {
    BK_ASSERT(usual > 0);
    BK_ASSERT(usual <= LIMIT_MAX);
    return given == 0 ? usual : given;
}

// What is zero in `given` is as in `usual`.
static bool module_limits(const blk_together_limits *given, const blk_together_limits *usual,
    blk_together_limits *limits) {
    *limits = (blk_together_limits){.runs_max = module_limit(given->runs_max, usual->runs_max),
        .edits_max = module_limit(given->edits_max, usual->edits_max),
        .kept_bytes_max = module_limit(given->kept_bytes_max, usual->kept_bytes_max),
        .inbox_bytes_max = module_limit(given->inbox_bytes_max, usual->inbox_bytes_max),
        .messages_max = module_limit(given->messages_max, usual->messages_max),
        .writes_max = module_limit(given->writes_max, usual->writes_max),
        .people_max = module_limit(given->people_max, usual->people_max),
        .present_max = module_limit(given->present_max, usual->present_max),
        .selections_max = module_limit(given->selections_max, usual->selections_max)};
    const uint32_t all[] = {limits->runs_max, limits->edits_max, limits->kept_bytes_max,
        limits->inbox_bytes_max, limits->messages_max, limits->writes_max, limits->present_max,
        limits->selections_max};
    bool are_good = limits->people_max <= BK_PEOPLE_MAX;
    for (uint32_t index = 0; index < sizeof(all) / sizeof(all[0]); index += 1) {
        BK_ASSERT(all[index] > 0);
        are_good = are_good && all[index] <= LIMIT_MAX;
    }
    // The selections of everybody are in one list.
    return are_good && (uint64_t)limits->present_max * limits->selections_max <= LIMIT_MAX;
}

// Everything that a limit says how large it is.
typedef struct module_rooms {
    bk_people people;
    bk_written letters;
    bk_edits edits;
    bk_inbox inbox;
    blk_edit *writes;
    bk_present *present;
} module_rooms;

static module_rooms module_layout(bk_arena *arena, const blk_together_limits *limits) {
    BK_ASSERT(limits->people_max > 0);
    BK_ASSERT(limits->present_max > 0);
    module_rooms rooms = {.people = bk_people_create(arena, limits->people_max)};
    rooms.letters = bk_written_create(
        arena, limits->runs_max, limits->kept_bytes_max, FRESH_BYTES, rooms.people.numbers);
    rooms.edits = bk_edits_create(arena, limits->edits_max);
    rooms.inbox = bk_inbox_create(arena, limits->inbox_bytes_max, limits->messages_max);
    rooms.writes = bk_arena_take(
        arena, sizeof(blk_edit) * (uint64_t)limits->writes_max, alignof(blk_edit));
    rooms.present = bk_arena_take(
        arena, sizeof(bk_present) * (uint64_t)limits->present_max, alignof(bk_present));
    const uint64_t names = 2U * (uint64_t)limits->present_max * limits->selections_max;
    bk_letter_name *all = bk_arena_take(
        arena, sizeof(bk_letter_name) * names, alignof(bk_letter_name));
    if (bk_arena_is_measuring(arena)) return rooms;
    for (uint32_t index = 0; index < limits->present_max; index += 1) {
        const uint64_t first = 2U * (uint64_t)index * limits->selections_max;
        rooms.present[index].names = &all[first];
    }
    return rooms;
}

static blk_result module_rooms_take(const blk_allocator *allocator,
    const blk_together_limits *limits, module_rooms *rooms, bk_arena *arena) {
    *arena = bk_arena_measure();
    (void)module_layout(arena, limits);
    const bk_result taken = bk_app_memory_take(allocator, arena);
    if (taken != BK_OK) return taken == BK_INVALID ? BLK_INVALID : BLK_OUT_OF_MEMORY;
    *rooms = module_layout(arena, limits);
    bk_arena_seal(arena);
    BK_ASSERT(arena->memory != NULL);
    BK_ASSERT(arena->size_bytes > 0);
    return BLK_OK;
}

static void module_rooms_set(blk_together *together, const module_rooms *rooms,
    const bk_arena *arena, const blk_together_limits *limits) {
    BK_ASSERT(rooms->letters.runs.numbers == rooms->people.numbers);
    BK_ASSERT(arena->memory != NULL);
    together->memory = arena->memory;
    together->memory_bytes = arena->size_bytes;
    together->limits = *limits;
    together->people = rooms->people;
    together->letters = rooms->letters;
    together->letters.document = together->document;
    together->edits = rooms->edits;
    together->inbox = rooms->inbox;
    together->writes = rooms->writes;
    together->present = rooms->present;
}

// Creating ---------------------------------------------------------------------------------------

static blk_result module_options_read(
    const blk_together_options *options, blk_together_options *given, blk_together_limits *limits) {
    blk_result known = bk_app_together_options_read(given, options);
    if (known != BLK_OK) return known;
    if ((given->flags & ~BLK_TOGETHER_STARTS) != 0) return BLK_UNSUPPORTED;
    if (given->document == NULL || given->person == 0) return BLK_INVALID;
    blk_together_limits asked = {.size = sizeof(asked)};
    if (given->limits != NULL) {
        known = bk_app_together_limits_read(&asked, given->limits);
        if (known != BLK_OK) return known;
    }
    const blk_together_limits usual = {.runs_max = RUNS_USUAL,
        .edits_max = EDITS_USUAL,
        .kept_bytes_max = KEPT_BYTES_USUAL,
        .inbox_bytes_max = INBOX_BYTES_USUAL,
        .messages_max = MESSAGES_USUAL,
        .writes_max = WRITES_USUAL,
        .people_max = PEOPLE_USUAL,
        .present_max = PRESENT_USUAL,
        .selections_max = SELECTIONS_USUAL};
    return module_limits(&asked, &usual, limits) ? BLK_OK : BLK_INVALID;
}

// The text that the document has already, and who writes in it from now on.
static blk_result module_start(blk_together *together, uint32_t flags) {
    const uint64_t text_bytes = blk_text_end(blk_document_text(together->document)).byte;
    if (text_bytes > 0 && (flags & BLK_TOGETHER_STARTS) == 0) return BLK_INVALID;
    if (text_bytes > UINT32_MAX) return BLK_LIMIT_REACHED;
    const blk_result started = bk_own_start(together, (uint32_t)text_bytes);
    if (started != BLK_OK) return started;
    BK_ASSERT(bk_runs_shown(&together->letters.runs) == text_bytes);
    const blk_author author = {.size = sizeof(author),
        .context = together,
        .fits = bk_own_fits,
        .change = bk_own_change,
        .undo = bk_own_undo};
    const blk_result set = blk_document_author_set(together->document, &author);
    if (set == BLK_OK) bk_saved_open(together, (flags & BLK_TOGETHER_STARTS) != 0);
    return set;
}

blk_result blk_together_create(const blk_together_options *options, blk_together **together) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(together != NULL);
    blk_together_options given;
    blk_together_limits limits;
    const blk_result known = module_options_read(options, &given, &limits);
    if (known != BLK_OK) return known;
    bk_arena own = bk_arena_measure();
    (void)bk_arena_take(&own, sizeof(blk_together), alignof(blk_together));
    const bk_result taken = bk_app_memory_take(&given.allocator, &own);
    if (taken != BK_OK) return taken == BK_INVALID ? BLK_INVALID : BLK_OUT_OF_MEMORY;
    blk_together *self = bk_arena_take(&own, sizeof(blk_together), alignof(blk_together));
    bk_arena_seal(&own);
    module_rooms rooms;
    bk_arena arena;
    blk_result result = module_rooms_take(&given.allocator, &limits, &rooms, &arena);
    if (result != BLK_OK) {
        bk_app_memory_release(&given.allocator, self, own.size_bytes);
        return result;
    }
    *self = (blk_together){.allocator = given.allocator,
        .size_bytes = own.size_bytes,
        .document = given.document,
        .session = given.session};
    module_rooms_set(self, &rooms, &arena, &limits);
    self->me = bk_people_add(&self->people, given.person);
    result = module_start(self, given.flags);
    if (result != BLK_OK) {
        bk_app_memory_release(&given.allocator, self->memory, self->memory_bytes);
        bk_app_memory_release(&given.allocator, self, self->size_bytes);
        return result;
    }
    *together = self;
    return BLK_OK;
}

blk_result blk_together_destroy(blk_together *together) {
    if (together == NULL) return BLK_OK;
    BK_ASSERT(together->memory != NULL);
    const blk_result result = blk_document_author_set(together->document, NULL);
    if (result != BLK_OK) return result;
    bk_app_memory_release(&together->allocator, together->memory, together->memory_bytes);
    const blk_allocator allocator = together->allocator;
    bk_app_memory_release(&allocator, together, together->size_bytes);
    return BLK_OK;
}

// Making it larger -------------------------------------------------------------------------------

static bool module_is_smaller(const blk_together_limits *now, const blk_together_limits *then) {
    BK_ASSERT(now->people_max > 0);
    BK_ASSERT(then->people_max > 0);
    return then->runs_max < now->runs_max || then->edits_max < now->edits_max ||
           then->kept_bytes_max < now->kept_bytes_max ||
           then->inbox_bytes_max < now->inbox_bytes_max || then->messages_max < now->messages_max ||
           then->writes_max < now->writes_max || then->people_max < now->people_max ||
           then->present_max < now->present_max || then->selections_max < now->selections_max;
}

static void module_copy(const blk_together *together, module_rooms *rooms) {
    const bk_written *from = &together->letters;
    bk_written *to = &rooms->letters;
    bk_people_copy(&rooms->people, &together->people);
    BK_ASSERT(from->runs.count <= to->runs.count_max);
    bk_memory_copy(to->runs.all, from->runs.all, sizeof(bk_run) * (uint64_t)from->runs.count);
    to->runs.count = from->runs.count;
    to->runs.roots[BK_RUNS_TEXT] = from->runs.roots[BK_RUNS_TEXT];
    to->runs.roots[BK_RUNS_NAMES] = from->runs.roots[BK_RUNS_NAMES];
    bk_memory_copy(to->kept, from->kept, from->kept_bytes);
    to->kept_bytes = from->kept_bytes;
    bk_memory_copy(to->fresh, from->fresh, from->fresh_bytes);
    to->fresh_bytes = from->fresh_bytes;
    to->total = from->total;
    BK_ASSERT(together->edits.count <= rooms->edits.count_max);
    bk_memory_copy(
        rooms->edits.all, together->edits.all, sizeof(bk_entry) * (uint64_t)together->edits.count);
    rooms->edits.count = together->edits.count;
    rooms->edits.added = together->edits.added;
    bk_inbox_copy(&rooms->inbox, &together->inbox);
    for (uint32_t index = 0; index < together->present_count; index += 1) {
        const bk_present *old = &together->present[index];
        bk_letter_name *names = rooms->present[index].names;
        rooms->present[index] = *old;
        rooms->present[index].names = names;
        bk_memory_copy(
            names, old->names, 2U * sizeof(bk_letter_name) * (uint64_t)old->selections_count);
    }
}

blk_result blk_together_reserve(blk_together *together, const blk_together_limits *limits) {
    BK_ASSERT(together != NULL);
    BK_ASSERT(limits != NULL);
    blk_together_limits given;
    const blk_result known = bk_app_together_limits_read(&given, limits);
    if (known != BLK_OK) return known;
    blk_together_limits then;
    if (!module_limits(&given, &together->limits, &then)) return BLK_INVALID;
    if (module_is_smaller(&together->limits, &then)) return BLK_INVALID;
    // Its author is asked in the middle of an undo.
    if (together->own.is_undoing) return BLK_BUSY;
    module_rooms rooms;
    bk_arena arena;
    const blk_result result = module_rooms_take(&together->allocator, &then, &rooms, &arena);
    if (result != BLK_OK) return result;
    module_copy(together, &rooms);
    bk_app_memory_release(&together->allocator, together->memory, together->memory_bytes);
    module_rooms_set(together, &rooms, &arena, &then);
    BK_ASSERT(together->people.count > 0);
    return BLK_OK;
}

blk_result blk_together_info_get(const blk_together *together, blk_together_info *info) {
    BK_ASSERT(together != NULL);
    BK_ASSERT(info != NULL);
    const blk_result known = bk_app_together_info_fits(info);
    if (known != BLK_OK) return known;
    const bool is_shown = bk_show_is_done(together) && !together->has_untold &&
                          !together->turn.is_on && bk_saved_is_shown(together);
    const bool is_sent = together->own.sent == together->people.all[together->me].seen &&
                         !bk_saved_is_unsent(together);
    blk_document_info document = {.size = sizeof(document)};
    const blk_result read = blk_document_info_get(together->document, &document);
    BK_ASSERT(read == BLK_OK);
    const blk_together_info answer = {.full = together->full,
        .runs = together->letters.runs.count,
        .runs_max = together->limits.runs_max,
        .edits = together->edits.count,
        .edits_max = together->limits.edits_max,
        .kept_bytes = together->letters.kept_bytes,
        .kept_bytes_max = together->limits.kept_bytes_max,
        .inbox_bytes = together->inbox.bytes_used,
        .inbox_bytes_max = together->limits.inbox_bytes_max,
        .messages = together->inbox.count,
        .messages_max = together->limits.messages_max,
        .people = together->people.count,
        .people_max = together->limits.people_max,
        .present = together->present_count,
        .present_max = together->limits.present_max,
        .has_unsent = is_sent ? 0U : 1U,
        .has_unseen = is_shown ? 0U : 1U,
        .reserved_bytes = together->size_bytes + together->memory_bytes,
        .newline = document.newline,
        .has_mark = together->saving.all[BK_WIRE_SAVING_MARK].value,
        .writes_max = together->limits.writes_max};
    bk_app_together_info_write(info, &answer);
    return BLK_OK;
}

// Plays the sessions of `oracle/completion-own.test.js` in an editor of ours, and compares what is
// seen after each step with what Monaco showed.
//
// Usage: completion_session_replay [FILE [all]]
#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/snippet_variables.h"
#include "edit/tokens.h"
#include "features/completion_accept.h"
#include "features/completion_list.h"
#include "features/completion_model.h"
#include "features/completion_picks.h"
#include "features/completion_session.h"
#include "features/completion_text.h"
#include "features/completion_world.h"
#include "json.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "test.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/end_of_line.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FILE_NAME TEST_PARITY_FOLDER "/recorded/completion-sessions.jsonl"
#define TEXTS_BYTES_MAX (1U << 21U)
#define LINE_BYTES_MAX (1U << 22U)
#define NODES_MAX (1U << 18U)
#define IDS_MAX 4096U
#define EDITS_MAX 8U
#define WRONG_SHOWN_MAX 5U

static const char *file_name = FILE_NAME;
static uint32_t shown_max = WRONG_SHOWN_MAX;

typedef struct replay {
    json record;
    completion_world world;
    uint32_t proposals[IDS_MAX]; // The node of each one.
    uint32_t edits[IDS_MAX];     // And the one with its other edits, that may have come late.
    bool is_late[IDS_MAX];       // They have not come.
    uint32_t last;               // The one that was accepted.
    char *texts;
    uint32_t texts_used;
    uint32_t request; // The number of the last one before the step.
    int64_t accepted;
    bool has_fallen_back;
    bool is_pair;
    const char *wrong; // What is not as in Monaco.
    bool is_over;      // From here on Monaco has another text (`docs/DIVERGENCES.md`).
    uint32_t overs;
    uint32_t accepts;
    uint32_t seen;
} replay;

static int64_t number_of(const replay *self, uint32_t list, uint32_t at) {
    int64_t value = 0;
    TEST_CHECK(json_integer(&self->record, json_item(&self->record, list, at), &value));
    return value;
}

static int64_t member_of(const replay *self, uint32_t object, const char *key) {
    int64_t value = 0;
    TEST_CHECK(json_integer(&self->record, json_member(&self->record, object, key), &value));
    return value;
}

static bool is_true(const replay *self, uint32_t object, const char *key) {
    const uint32_t node = json_member(&self->record, object, key);
    return node != JSON_NONE && self->record.nodes[node].kind == JSON_TRUE;
}

static bk_name text_of(replay *self, uint32_t node) {
    if (node == JSON_NONE || self->record.nodes[node].kind == JSON_NULL) {
        return (bk_name){.text = NULL};
    }
    char *to = &self->texts[self->texts_used];
    const uint32_t room = TEXTS_BYTES_MAX - self->texts_used;
    const uint32_t size = json_text(&self->record, node, to, room);
    TEST_CHECK(size < room);
    to[size] = '\0';
    self->texts_used += size + 1U;
    return (bk_name){.text = (const uint8_t *)to, .size = size};
}

static uint32_t choice_of(const replay *self, uint32_t object, const char *key,
    const char *const *names, uint32_t count) {
    const uint32_t node = json_member(&self->record, object, key);
    uint32_t at = 0;
    while (at < count && !json_is_text(&self->record, node, names[at])) at += 1;
    TEST_CHECK(at < count);
    return at;
}

static bk_completion_quick quick_of(const replay *self, uint32_t quick, const char *key) {
    static const char *const names[] = {"off", "on", "inline", "offWhenInlineCompletions"};
    const uint32_t choice = choice_of(self, quick, key, names, 4);
    return (bk_completion_quick)choice;
}

static void settings_read(replay *self) {
    static const char *const snippets[] = {"inline", "top", "bottom", "none"};
    static const char *const enters[] = {"off", "on", "smart"};
    static const char *const focuses[] = {
        "always", "never", "whenTriggerCharacter", "whenQuickSuggestion"};
    static const char *const selections[] = {"first", "recentlyUsed", "recentlyUsedByPrefix"};
    static const char *const modes[] = {"insert", "replace"};
    const json *record = &self->record;
    const uint32_t options = json_member(record, 0, "options");
    const uint32_t suggest = json_member(record, options, "suggest");
    const uint32_t quick = json_member(record, options, "quickSuggestions");
    bk_completion_settings *settings = &self->world.completion.settings;
    settings->quick_plain = quick_of(self, quick, "other");
    settings->quick_comments = quick_of(self, quick, "comments");
    settings->quick_strings = quick_of(self, quick, "strings");
    const uint32_t order = choice_of(self, options, "snippetSuggestions", snippets, 4);
    settings->snippets = (bk_completion_snippets)order;
    const uint32_t enter = choice_of(self, options, "acceptSuggestionOnEnter", enters, 3);
    settings->enter = (bk_completion_enter)enter;
    const uint32_t focus = choice_of(self, suggest, "selectionMode", focuses, 4);
    settings->focus = (bk_completion_focus)focus;
    settings->is_replacing = choice_of(self, suggest, "insertMode", modes, 2) == 1;
    settings->has_letters = is_true(self, options, "suggestOnTriggerCharacters");
    settings->has_commits = is_true(self, options, "acceptSuggestionOnCommitCharacter");
    settings->is_graceful = is_true(self, suggest, "filterGraceful");
    settings->is_weak_allowed = !is_true(self, suggest, "matchOnWordStartOnly");
    settings->is_reopening = is_true(self, suggest, "reopenOnDelete");
    settings->is_quiet_in_snippets = is_true(self, suggest, "snippetsPreventQuickSuggestions");
    settings->has_deprecated = is_true(self, suggest, "showDeprecated");
    settings->hidden_kinds = 0;
    if (!is_true(self, suggest, "showWords")) {
        settings->hidden_kinds |= 1U << (uint32_t)BK_COMPLETION_TEXT;
    }
    if (!is_true(self, suggest, "showSnippets")) {
        settings->hidden_kinds |= 1U << (uint32_t)BK_COMPLETION_SNIPPET;
    }
    const uint32_t selection = choice_of(self, options, "suggestSelection", selections, 3);
    bk_completion_picks_open(&self->world.picks, (bk_completion_selection)selection);
}

static bk_spot spot_of(const replay *self, int64_t line, int64_t column) {
    const bk_spot units = {.line = {(uint32_t)line}, .column = (uint32_t)column};
    return bk_editor_spot_of_units(&self->world.editor, units);
}

static uint32_t edits_of(replay *self, uint32_t list, bk_completion_edit *edits) {
    if (list == JSON_NONE || self->record.nodes[list].kind != JSON_ARRAY) return 0;
    const uint32_t count = self->record.nodes[list].count;
    TEST_CHECK(count <= EDITS_MAX);
    for (uint32_t at = 0; at < count; at += 1) {
        const uint32_t edit = json_item(&self->record, list, at);
        const uint32_t range = json_item(&self->record, edit, 0);
        edits[at] = (bk_completion_edit){.range = {.line = (uint32_t)number_of(self, range, 0),
                                             .start = (uint32_t)number_of(self, range, 1),
                                             .line_end = (uint32_t)number_of(self, range, 2),
                                             .end = (uint32_t)number_of(self, range, 3)},
            .text = text_of(self, json_item(&self->record, edit, 1))};
    }
    return count;
}

static void accept(replay *self, bk_completion_accept how) {
    static const bk_completion_edit none[1] = {{.text = {.text = NULL}}};
    bk_completion *completion = &self->world.completion;
    bk_completion_edit edits[EDITS_MAX] = {0};
    bk_snippet_values values = {.random = {1, 2}};
    if (how.at >= completion->model.shown_count) {
        self->wrong = "nothing to accept";
        return;
    }
    const uint32_t item = bk_completion_model_item(&completion->model, how.at);
    how.values = &values;
    if (completion->list.items[item].source != BK_COMPLETION_SOURCE_CHOICES) {
        const uint32_t id = completion->list.items[item].id;
        const uint32_t node = self->proposals[id];
        const uint32_t given = self->edits[id];
        how.is_late = self->is_late[id];
        self->last = id;
        how.edits_count = edits_of(self, given, edits);
        how.edits = given == JSON_NONE ? NULL : edits;
        if (how.edits_count == 0 && how.edits != NULL) how.edits = none;
        how.is_asking = is_true(self, node, "g");
    }
    const bk_completion_accepted accepted = bk_completion_accept_one(completion, &how);
    const bk_result result = accepted.done.result;
    // With cursors that would write over the same letters, neither Monaco nor the core writes.
    const bool is_known = result == BK_OK || result == BK_NOTHING_TO_DO || result == BK_INVALID;
    if (!is_known) self->wrong = "it did not fit";
    completion_world_tokens(&self->world);
    self->accepted = accepted.id;
    if (accepted.source == BK_COMPLETION_SOURCE_CHOICES) self->accepted = -1;
    self->accepts += 1;
}

static void type(replay *self, uint32_t step) {
    bk_completion *completion = &self->world.completion;
    const bk_name text = text_of(self, json_item(&self->record, step, 1));
    bk_name commits = {.text = NULL};
    if (completion->selected != BK_INDEX_NONE) {
        const uint32_t item = bk_completion_model_item(&completion->model, completion->selected);
        const bk_completion_item *one = &completion->list.items[item];
        if (one->source != BK_COMPLETION_SOURCE_CHOICES) {
            commits = text_of(self, json_member(&self->record, self->proposals[one->id], "c"));
        }
    }
    if (bk_completion_will_type(completion, text, commits)) {
        accept(self, (bk_completion_accept){.at = completion->selected, .is_commit = true});
    }
    completion_world_do(&self->world,
        (bk_do){
            .kind = BK_DO_TYPE, .text = text.text, .text_bytes = text.size, .is_keyboard = true},
        BK_COMPLETION_EVENT_TYPED);
}

static void select(replay *self, uint32_t list) {
    bk_selection selections[4] = {0};
    const uint32_t count = self->record.nodes[list].count;
    for (uint32_t at = 0; at < count; at += 1) {
        const uint32_t one = json_item(&self->record, list, at);
        selections[at] = (bk_selection){
            .anchor = spot_of(self, number_of(self, one, 0), number_of(self, one, 1)),
            .place = spot_of(self, number_of(self, one, 2), number_of(self, one, 3))};
    }
    (void)bk_editor_select(&self->world.editor, selections, count);
    bk_completion_did(&self->world.completion, BK_COMPLETION_EVENT_OTHER);
}

static void edit(replay *self, uint32_t list) {
    bk_completion_edit edits[EDITS_MAX] = {0};
    blk_edit places[EDITS_MAX] = {0};
    const uint32_t count = edits_of(self, list, edits);
    const bk_reader reader = bk_document_reader(self->world.document);
    for (uint32_t at = 0; at < count; at += 1) {
        const bk_completion_range *range = &edits[at].range;
        const bk_spot start = spot_of(self, range->line, range->start);
        const bk_spot end = spot_of(self, range->line_end, range->end);
        places[at] = (blk_edit){.start = bk_reader_line(&reader, start.line).start + start.column,
            .end = bk_reader_line(&reader, end.line).start + end.column,
            .text = edits[at].text.text,
            .text_bytes = edits[at].text.size,
            .flags = BLK_EDIT_MOVES_ANCHORS};
    }
    completion_world_do(&self->world,
        (bk_do){.kind = BK_DO_EDITS, .edits = places, .edits_count = count},
        BK_COMPLETION_EVENT_OTHER);
}

static bk_completion_range range_of(const replay *self, uint32_t list, uint32_t end) {
    return (bk_completion_range){.line = (uint32_t)number_of(self, list, 0),
        .start = (uint32_t)number_of(self, list, 1),
        .line_end = (uint32_t)number_of(self, list, 2),
        .end = (uint32_t)number_of(self, list, end)};
}

static bk_completion_proposal proposal_of(replay *self, uint32_t node) {
    const json *record = &self->record;
    const uint32_t range = json_member(record, node, "r");
    const uint32_t rules = json_member(record, node, "n");
    const int64_t flags = rules == JSON_NONE ? 0 : member_of(self, node, "n");
    const int64_t kind = member_of(self, node, "k");
    bk_completion_proposal proposal = {.label = text_of(self, json_member(record, node, "l")),
        .filter = text_of(self, json_member(record, node, "f")),
        .sort = text_of(self, json_member(record, node, "s")),
        .insert = text_of(self, json_member(record, node, "t")),
        .kind = (bk_completion_kind)kind,
        .id = (uint32_t)member_of(self, node, "i"),
        .has_range = range != JSON_NONE,
        .is_snippet = ((uint32_t)flags & 4U) != 0,
        .is_keeping_blanks = ((uint32_t)flags & 1U) != 0,
        .is_preselected = is_true(self, node, "p"),
        .is_deprecated = is_true(self, node, "d"),
        .has_edits = json_member(record, node, "e") != JSON_NONE};
    if (proposal.has_range) {
        proposal.range_insert = range_of(self, range, 3);
        proposal.range_replace = range_of(self, range, 4);
    }
    TEST_CHECK(proposal.id < IDS_MAX);
    self->proposals[proposal.id] = node;
    self->edits[proposal.id] = json_member(record, node, "e");
    self->is_late[proposal.id] = is_true(self, 0, "isLate");
    return proposal;
}

static void answer(replay *self, uint32_t answers) {
    bk_completion *completion = &self->world.completion;
    const uint32_t count = self->record.nodes[answers].count;
    uint64_t sources = 0;
    for (uint32_t at = 0; at < count; at += 1) {
        sources |= 1ULL << (uint32_t)number_of(self, json_item(&self->record, answers, at), 0);
    }
    if (!completion->request.is_waiting || completion->request.sources != sources) {
        self->wrong = "who answers";
        return;
    }
    TEST_CHECK(bk_completion_open(completion, completion->request.number));
    for (uint32_t at = 0; at < count; at += 1) {
        const uint32_t one = json_item(&self->record, answers, at);
        const uint32_t proposals = json_item(&self->record, one, 2);
        const bool is_incomplete = self->record.nodes[json_item(&self->record, one, 1)].kind ==
                                   JSON_TRUE;
        for (uint32_t index = 0; index < self->record.nodes[proposals].count; index += 1) {
            const bk_completion_proposal proposal = proposal_of(
                self, json_item(&self->record, proposals, index));
            const uint32_t missing = bk_completion_add_some(
                completion, (uint32_t)number_of(self, one, 0), is_incomplete, &proposal, 1);
            TEST_CHECK(missing == 0);
        }
    }
    bk_completion_show(completion, NULL, 0);
}

static void compose(replay *self, uint32_t step) {
    completion_world *world = &self->world;
    const bk_name text = text_of(self, json_item(&self->record, step, 1));
    static const uint8_t accent[] = {0xC2, 0xB4};
    completion_world_do(
        world, (bk_do){.kind = BK_DO_COMPOSE_START}, BK_COMPLETION_EVENT_COMPOSE_START);
    completion_world_do(world,
        (bk_do){.kind = BK_DO_COMPOSE, .text = accent, .text_bytes = 2, .is_keyboard = true},
        BK_COMPLETION_EVENT_CUT);
    completion_world_do(world,
        (bk_do){.kind = BK_DO_COMPOSE,
            .text = text.text,
            .text_bytes = text.size,
            .units_before = 1,
            .is_keyboard = true},
        BK_COMPLETION_EVENT_CUT);
    completion_world_do(world, (bk_do){.kind = BK_DO_COMPOSE_END, .is_keyboard = true},
        BK_COMPLETION_EVENT_COMPOSE_END);
}

static bool step_of_editor(replay *self, uint32_t step, uint32_t name) {
    static const bk_do_kind ways[] = {BK_DO_LEFT, BK_DO_RIGHT, BK_DO_LEFT, BK_DO_RIGHT, BK_DO_UP,
        BK_DO_DOWN, BK_DO_END, BK_DO_LEFT};
    completion_world *world = &self->world;
    const json *record = &self->record;
    if (json_is_text(record, name, "type")) {
        type(self, step);
    } else if (json_is_text(record, name, "left")) {
        completion_world_do(
            world, (bk_do){.kind = BK_DO_DELETE_LEFT}, BK_COMPLETION_EVENT_DELETED_LEFT);
    } else if (json_is_text(record, name, "right")) {
        completion_world_do(world, (bk_do){.kind = BK_DO_DELETE_RIGHT}, BK_COMPLETION_EVENT_EDITED);
    } else if (json_is_text(record, name, "move")) {
        const int64_t way = number_of(self, step, 1);
        completion_world_do(
            world, (bk_do){.kind = ways[way], .is_selecting = way == 7}, BK_COMPLETION_EVENT_MOVED);
    } else if (json_is_text(record, name, "select")) {
        select(self, json_item(record, step, 1));
    } else if (json_is_text(record, name, "undo")) {
        completion_world_do(world, (bk_do){.kind = BK_DO_UNDO}, BK_COMPLETION_EVENT_OTHER);
    } else if (json_is_text(record, name, "redo")) {
        completion_world_do(world, (bk_do){.kind = BK_DO_REDO}, BK_COMPLETION_EVENT_OTHER);
    } else if (json_is_text(record, name, "edits")) {
        edit(self, json_item(record, step, 1));
    } else if (json_is_text(record, name, "leave")) {
        completion_world_do(world, (bk_do){.kind = BK_DO_SNIPPET_LEAVE}, BK_COMPLETION_EVENT_OTHER);
    } else if (json_is_text(record, name, "compose")) {
        compose(self, step);
    } else if (json_is_text(record, name, "place")) {
        const bool is_next = record->nodes[json_item(record, step, 1)].kind == JSON_TRUE;
        completion_world_do(world,
            (bk_do){.kind = is_next ? BK_DO_SNIPPET_NEXT : BK_DO_SNIPPET_PREVIOUS},
            BK_COMPLETION_EVENT_OTHER);
    } else {
        return false;
    }
    return true;
}

// Monaco compares where each one starts with where a change ended, so one that starts or ends
// inside of what changed goes in there. Here none of them does.
static bool is_over_a_change(
    const bk_completion_late *late, const bk_completion_edit *edits, uint32_t count) {
    if (!late->is_on || !late->has_place) return false;
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_completion_range *range = &edits[index].range;
        if (range->line_end > late->line) return true;
        if (range->line_end == late->line && range->end > late->column) return true;
    }
    return false;
}

static void step_of_list(replay *self, uint32_t step, uint32_t name) {
    static const bk_completion_go ways[] = {BK_COMPLETION_GO_NEXT, BK_COMPLETION_GO_NEXT,
        BK_COMPLETION_GO_PREVIOUS, BK_COMPLETION_GO_FIRST, BK_COMPLETION_GO_LAST};
    bk_completion *completion = &self->world.completion;
    const json *record = &self->record;
    if (json_is_text(record, name, "ask")) {
        bk_completion_ask(completion);
    } else if (json_is_text(record, name, "best")) {
        bk_completion_best_ask(completion);
    } else if (json_is_text(record, name, "tick")) {
        bk_tokens_need need;
        TEST_CHECK(bk_completion_tick(completion, &need) != BK_NEEDS_TOKENS);
    } else if (json_is_text(record, name, "answer")) {
        answer(self, json_item(record, step, 1));
    } else if (json_is_text(record, name, "next")) {
        bk_completion_select(completion, ways[number_of(self, step, 1)]);
    } else if (json_is_text(record, name, "accept")) {
        const int64_t way = number_of(self, step, 1);
        accept(self,
            (bk_completion_accept){
                .at = completion->selected, .has_others = way == 0, .is_other_mode = way == 1});
    } else if (json_is_text(record, name, "other")) {
        const bool is_next = record->nodes[json_item(record, step, 1)].kind == JSON_TRUE;
        const uint32_t at = bk_completion_other(completion, is_next);
        accept(self, (bk_completion_accept){.at = at, .is_instead = true});
    } else if (json_is_text(record, name, "late")) {
        bk_completion_edit edits[EDITS_MAX] = {0};
        const uint32_t list = json_item(record, step, 1);
        const uint32_t count = edits_of(self, list, edits);
        const bool has_edits = record->nodes[list].kind == JSON_ARRAY;
        self->is_late[self->last] = false;
        self->edits[self->last] = has_edits ? list : JSON_NONE;
        const uint64_t content = self->world.document->content;
        self->is_over = has_edits && is_over_a_change(&completion->late, edits, count);
        const bk_done done = bk_completion_late_edits(completion, has_edits ? edits : NULL, count);
        if (self->is_over) TEST_CHECK(done.result == BK_NOTHING_TO_DO);
        if (self->is_over) TEST_CHECK(self->world.document->content == content);
        completion_world_tokens(&self->world);
    } else {
        TEST_CHECK(json_is_text(record, name, "cancel"));
        bk_completion_cancel(completion);
    }
}

// Comparing
// ----------------------------------------------------------------------------------------

static bool text_is_same(replay *self, uint32_t now) {
    static uint8_t mine[COMPLETION_WORLD_TEXT];
    const bk_reader reader = bk_document_reader(self->world.document);
    const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
    (void)bk_reader_copy(&reader, (bk_byte){0}, mine, size);
    const bk_name text = text_of(self, json_member(&self->record, now, "t"));
    uint32_t at = 0;
    for (uint32_t from = 0; from < text.size; from += 1) {
        if (text.text[from] == '\r') continue;
        if (at == size || mine[at] != text.text[from]) return false;
        at += 1;
    }
    return at == size;
}

static bool selections_are_same(const replay *self, uint32_t now) {
    const bk_cursors *cursors = &self->world.editor.cursors;
    const uint32_t list = json_member(&self->record, now, "s");
    if (self->record.nodes[list].count != cursors->count) return false;
    for (uint32_t at = 0; at < cursors->count; at += 1) {
        const uint32_t one = json_item(&self->record, list, at);
        const bk_selection mine = bk_cursor_selection(&cursors->cursors[at]);
        const bk_spot anchor = spot_of(self, number_of(self, one, 0), number_of(self, one, 1));
        const bk_spot place = spot_of(self, number_of(self, one, 2), number_of(self, one, 3));
        if (!bk_spot_is_same(mine.anchor, anchor)) return false;
        if (!bk_spot_is_same(mine.place, place)) return false;
    }
    return true;
}

static bool seen_are_same(replay *self, uint32_t now) {
    const bk_completion *completion = &self->world.completion;
    const uint32_t list = json_member(&self->record, now, "l");
    const uint32_t count = self->record.nodes[list].count;
    if (completion->seen < BK_COMPLETION_OPEN) return count == 0;
    // Until the answer comes, what is seen is what there was.
    if (count != completion->model.shown_count) return false;
    self->seen += 1;
    for (uint32_t at = 0; at < count; at += 1) {
        const uint32_t item = bk_completion_model_item(&completion->model, at);
        const uint32_t node = json_item(&self->record, list, at);
        int64_t id = 0;
        if (json_integer(&self->record, node, &id)) {
            if (completion->list.items[item].source == BK_COMPLETION_SOURCE_CHOICES) return false;
            if (completion->list.items[item].id != id) return false;
            continue;
        }
        const bk_name label = bk_completion_item_label(&completion->list, item);
        const bk_name wanted = text_of(self, node);
        TEST_CHECK(wanted.size > 0);
        const bk_name after = {.text = &wanted.text[1], .size = wanted.size - 1U};
        if (!bk_completion_text_is_same(after, label)) return false;
    }
    return true;
}

static bool calls_are_same(replay *self, uint32_t now) {
    const bk_completion_request *request = &self->world.completion.request;
    const uint32_t calls = json_member(&self->record, now, "c");
    const uint32_t count = self->record.nodes[calls].count;
    // Before the end, or before the options of a snippet, Monaco may ask for what nobody waits for.
    if (self->world.completion.mode == BK_COMPLETION_IDLE) return true;
    if (request->number == self->request) return count == 0;
    if ((request->sources >> BK_COMPLETION_SOURCE_CHOICES) != 0) return true;
    uint64_t left = request->sources;
    uint32_t at = count;
    // Only the last request matters: the ones before it have been cancelled.
    for (; left != 0 && at > 0; at -= 1) {
        const uint32_t call = json_item(&self->record, calls, at - 1U);
        const uint64_t source = 1ULL << (uint32_t)number_of(self, call, 0);
        if ((left & source) == 0) return false;
        left &= ~source;
        if (number_of(self, call, 1) != (int64_t)request->cause) return false;
        const bk_name letter = text_of(self, json_item(&self->record, call, 2));
        if ((letter.size > 0) != (request->letter != 0)) return false;
        if (letter.size > 0 && bk_completion_last_letter(letter) != request->letter) return false;
    }
    return left == 0;
}

static bool did_is_same(const replay *self, uint32_t now) {
    const uint32_t did = json_member(&self->record, now, "d");
    bool has_accepted = false;
    bool has_fallen_back = false;
    for (uint32_t at = 0; at < self->record.nodes[did].count; at += 1) {
        const uint32_t node = json_item(&self->record, did, at);
        char wanted[32] = "";
        (void)snprintf(wanted, sizeof(wanted), "accept %lld", (long long)self->accepted);
        if (json_is_text(&self->record, node, "tab")) has_fallen_back = true;
        if (json_is_text(&self->record, node, wanted)) has_accepted = true;
    }
    return has_fallen_back == self->has_fallen_back && has_accepted == (self->accepted != -2);
}

static void show(const replay *self) {
    static char mine[COMPLETION_WORLD_TEXT];
    const bk_reader reader = bk_document_reader(self->world.document);
    const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
    (void)bk_reader_copy(&reader, (bk_byte){0}, (uint8_t *)mine, size);
    const bk_completion *completion = &self->world.completion;
    (void)printf("text: %.*s\nseen: %u, mode %u, selected %d, source and number:", (int)size, mine,
        completion->seen, completion->mode, (int)completion->selected);
    for (uint32_t at = 0; at < completion->model.shown_count; at += 1) {
        const uint32_t item = bk_completion_model_item(&completion->model, at);
        const bk_completion_item *one = &completion->list.items[item];
        (void)printf(" %u:%u", one->source, one->id);
    }
    for (uint32_t at = 0; at < self->world.editor.cursors.count; at += 1) {
        const bk_selection one = bk_cursor_selection(&self->world.editor.cursors.cursors[at]);
        (void)printf(" [%u,%u,%u,%u]", one.anchor.line.at, one.anchor.column, one.place.line.at,
            one.place.column);
    }
    (void)printf(" (bytes)\n");
}

static void compare(replay *self, uint32_t now) {
    const bk_completion *completion = &self->world.completion;
    const int64_t selected = completion->selected == BK_INDEX_NONE ? -1
                                                                   : (int64_t)completion->selected;
    const int64_t edits = selected < 0 ? -1 : completion->is_edit;
    if (self->wrong != NULL) return;
    if (!text_is_same(self, now)) {
        self->wrong = "text";
    } else if (!selections_are_same(self, now)) {
        self->wrong = "selections";
    } else if (!did_is_same(self, now)) {
        self->wrong = "what was accepted";
    } else if (member_of(self, now, "m") != (int64_t)completion->mode) {
        self->wrong = "mode";
    } else if (member_of(self, now, "q") != completion->is_quick) {
        self->wrong = "waiting";
    } else if (!calls_are_same(self, now)) {
        self->wrong = "who is asked";
    } else if (member_of(self, now, "v") != (int64_t)completion->seen) {
        self->wrong = "seen";
    } else if (!seen_are_same(self, now)) {
        self->wrong = "list";
    } else if (member_of(self, now, "i") != selected) {
        self->wrong = "selected";
    } else if (member_of(self, now, "e") != edits) {
        self->wrong = "whether it edits";
    } else if (member_of(self, now, "o") != completion->others.is_on) {
        self->wrong = "others";
    } else {
        const int64_t is_end = member_of(self, now, "w");
        const bool is_mine = bk_completion_is_word_end(&self->world.completion);
        if (is_end >= 0 && is_end != is_mine) self->wrong = "end of word";
    }
}

static uint32_t session_play(replay *self) {
    static const uint8_t dot[] = ".";
    static const uint8_t two[] = ":\xF0\x9F\x98\x80";
    static const bk_name letters[] = {{.text = dot, .size = 1}, {.text = two, .size = 5}, {0}};
    const json *record = &self->record;
    self->texts_used = 0;
    self->wrong = NULL;
    self->is_over = false;
    self->is_pair = is_true(self, 0, "isPair");
    const bk_name text = text_of(self, json_member(record, 0, "text"));
    completion_world_open(&self->world, (const char *)text.text, &completion_world_limits);
    if (self->is_pair) end_of_line_set(self->world.document, true);
    completion_world_tokens(&self->world);
    bk_completion_did(&self->world.completion, BK_COMPLETION_EVENT_OTHER);
    static const uint8_t language[] = "ownCompletion";
    self->world.completion.language_name = (bk_name){.text = language, .size = 13};
    settings_read(self);
    TEST_CHECK(bk_completion_sources_set(&self->world.completion, letters, 3) == BK_OK);
    const uint32_t steps = json_member(record, 0, "steps");
    uint32_t at = 0;
    for (; at < record->nodes[steps].count && self->wrong == NULL && !self->is_over; at += 1) {
        const uint32_t step = json_item(record, steps, at);
        const uint32_t name = json_item(record, step, 0);
        bk_completion *completion = &self->world.completion;
        self->request = completion->request.number;
        self->accepted = -2;
        completion->task = BK_COMPLETION_TASK_NONE;
        if (!step_of_editor(self, step, name)) step_of_list(self, step, name);
        self->has_fallen_back = completion->task == BK_COMPLETION_TASK_FALL_BACK;
        if (completion->task == BK_COMPLETION_TASK_ACCEPT) {
            accept(self, (bk_completion_accept){.at = completion->best_at, .is_best = true});
        }
        const uint32_t now = json_item(record, step, record->nodes[step].count - 1U);
        // Monaco refuses nearly all of those too.
        self->is_over = self->is_over && !text_is_same(self, now);
        self->overs += self->is_over;
        if (self->is_over) continue;
        compare(self, now);
        if (self->wrong != NULL) show(self);
    }
    completion_world_close(&self->world);
    return at;
}

static void as_in_monaco(void) {
    static char line[LINE_BYTES_MAX];
    static json_node nodes[NODES_MAX];
    static char texts[TEXTS_BYTES_MAX];
    static replay self;
    self.texts = texts;
    FILE *file = fopen(file_name, "rb");
    TEST_CHECK(file != NULL);
    uint32_t played = 0;
    uint32_t steps = 0;
    uint32_t wrong = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        const size_t size = strlen(line);
        TEST_CHECK(line[size - 1U] == '\n');
        self.record = (json){
            .text = line, .text_bytes = (uint32_t)size, .nodes = nodes, .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&self.record));
        played += 1;
        const uint32_t step = session_play(&self);
        steps += step;
        if (self.wrong == NULL) continue;
        wrong += 1;
        if (wrong <= shown_max) (void)printf("%u, step %u: %s\n", played, step, self.wrong);
    }
    (void)printf("%u sessions with %u steps, %u wrong; %u times a list was seen, %u accepted\n",
        played, steps, wrong, self.seen, self.accepts);
    (void)printf("%u ended at a late edit that writes over a change\n", self.overs);
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(played > 0);
    TEST_CHECK(wrong == 0);
    TEST_CHECK(self.overs * 50U < played);
}

int main(int count, char **arguments) {
    static const test_case cases[] = {
        TEST_CASE(as_in_monaco),
    };
    if (count > 1) file_name = arguments[1];
    if (count > 2) shown_max = UINT32_MAX; // `all`.
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

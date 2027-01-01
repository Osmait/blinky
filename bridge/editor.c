// An editor of a document: its commands, its cursors, its folds, and what is left for later.
#include "bridge.h"
#include "check.h"
#include "inside.h"

#include <blinky.h>

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define BLANKS_MAX 128U         // Of indentation that a command writes in each line.
#define WRITTEN_MAX 1073741822U // The most that an editor takes.
#define WAITED_LINES 2000U      // That a command waits for, some milliseconds. Then it goes on.
#define REST_LINES 1000U
#define FOLD_LINES 100000U

// Making it ---------------------------------------------------------------------------------------

// Whether a file without any indentation yet starts with tabs: `make` does not run without them,
// and `gofmt` writes them.
static bool needs_tabs(uint32_t language) {
    static const char *const names[] = {"makefile", "go"};
    const blk_piece name = blk_bridge_language_name(language);
    for (uint32_t at = 0; at < sizeof(names) / sizeof(names[0]); at += 1) {
        const size_t bytes = strlen(names[at]);
        if (name.text_bytes == bytes && memcmp(name.text, names[at], bytes) == 0) return true;
    }
    return false;
}

blk_editor_settings blk_bridge_settings_of(blk_bridge_document *document) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(document));
    blk_editor_settings settings = {.size = sizeof(settings)};
    // The ones that the document has room for, also if they are more than the usual ones.
    settings.cursors_limit = document->cursors_max;
    uint32_t inserts_spaces = needs_tabs(document->language) ? 0 : 1U;
    settings.tab_size = BLK_BRIDGE_TAB_SIZE;
    blk_text_guess_indentation(
        blk_document_text(document->document), &settings.tab_size, &inserts_spaces);
    // Only the first one guesses it: the others have the one of the document.
    if (document->tab_size > 0) settings.tab_size = document->tab_size;
    if (inserts_spaces == 0) settings.flags |= BLK_SETTING_TABS;
    return settings;
}

// What one command may write besides what a person types or pastes: all of the text again, as in
// capitals or with other blanks before each line.
static uint32_t written_max(blk_bridge_document *owner) {
    const uint64_t bytes = blk_text_end(blk_document_text(owner->document)).byte;
    const uint64_t written = bytes + bytes / 4U + (uint64_t)owner->edits_max * BLANKS_MAX;
    return written < WRITTEN_MAX ? (uint32_t)written : WRITTEN_MAX;
}

static blk_result folds_open(blk_bridge_editor *self) {
    const blk_folds_options options = {
        .size = sizeof(options), .allocator = blk_bridge_allocator, .editor = self->editor};
    const blk_result result = blk_folds_create(&options, &self->folds);
    if (result != BLK_OK) self->folds = NULL;
    return result;
}

static blk_result editor_make(blk_bridge_editor *self, const blk_editor_settings *settings) {
    blk_bridge_document *owner = self->owner;
    const blk_editor_options options = {.size = sizeof(options),
        .cursors_max = owner->cursors_max,
        .allocator = blk_bridge_allocator,
        .document = owner->document,
        .edits_max = owner->edits_max,
        .text_bytes_max = written_max(owner),
        .settings = settings};
    blk_result result = blk_editor_create(&options, &self->editor);
    if (result != BLK_OK) {
        self->editor = NULL;
        return result;
    }
    result = blk_editor_language_set(self->editor, blk_bridge_languages(), owner->language);
    if (result == BLK_OK) result = blk_editor_colours_set(self->editor, owner->colours);
    if (result == BLK_OK) result = blk_editor_brackets_set(self->editor, owner->brackets);
    if (result == BLK_OK) result = blk_editor_indents_set(self->editor, owner->indents);
    return result == BLK_OK ? folds_open(self) : result;
}

void blk_bridge_editor_destroy(blk_bridge_editor *self) {
    if (self->view != NULL) blk_bridge_view_destroy(self->view);
    if (self->finding != NULL) blk_finding_destroy(self->finding);
    if (self->folds != NULL) blk_folds_destroy(self->folds);
    if (self->editor != NULL) {
        (void)blk_editor_indents_set(self->editor, NULL);
        (void)blk_editor_brackets_set(self->editor, NULL);
        (void)blk_editor_colours_set(self->editor, NULL);
        blk_editor_destroy(self->editor);
    }
    blk_bridge_give(self, sizeof(*self));
}

// What nobody said is what the document has room for.
static blk_editor_settings settings_own(
    const blk_bridge_document *owner, const blk_editor_settings *settings) {
    blk_editor_settings own = *settings;
    if (own.tab_size == 0) own.tab_size = BLK_BRIDGE_TAB_SIZE;
    if (own.cursors_limit == 0) own.cursors_limit = owner->cursors_max;
    return own;
}

blk_result blk_bridge_editor_open(blk_bridge_document *document,
    const blk_editor_settings *settings, blk_bridge_editor **editor) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(document));
    blk_bridge_editor *self = blk_bridge_new(sizeof(*self));
    if (self == NULL) return BLK_OUT_OF_MEMORY;
    self->owner = document;
    const blk_editor_settings own = settings_own(document, settings);
    blk_result result = editor_make(self, &own);
    self->next = document->editors;
    if (result == BLK_OK) document->editors = self;
    if (result == BLK_OK) result = blk_bridge_editor_settings_set(self, settings);
    // Who opens one is going to write in it. The pair of the cursor is only painted with it.
    if (result == BLK_OK) blk_bridge_editor_focus_set(self, true);
    if (result != BLK_OK) {
        document->editors = self->next;
        blk_bridge_editor_destroy(self);
        return result;
    }
    atomic_fetch_add(&document->uses, 1U);
    *editor = self;
    return BLK_OK;
}

blk_result blk_bridge_editor_close(blk_bridge_editor *self) {
    blk_bridge_document *owner = self->owner;
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(owner));
    if (self->view != NULL) return BLK_BUSY;
    blk_bridge_editor **link = &owner->editors;
    while (*link != NULL && *link != self) link = &(*link)->next;
    BLK_BRIDGE_CHECK(*link == self);
    *link = self->next;
    blk_bridge_editor_destroy(self);
    // The caller has the document too, so this is never the last one.
    blk_bridge_document_use_end(owner);
    return BLK_OK;
}

void blk_bridge_editor_leave(blk_bridge_editor *self) {
    blk_bridge_document *owner = self->owner;
    atomic_store(&self->is_left, true); // From here on it may be gone.
    atomic_store(&owner->has_left, true);
    blk_bridge_document_use_end(owner);
}

blk_bridge_document *blk_bridge_editor_document(const blk_bridge_editor *self) {
    return self->owner;
}

blk_editor *blk_bridge_editor_raw(const blk_bridge_editor *self) {
    return self->editor;
}

blk_bridge_view *blk_bridge_editor_view(const blk_bridge_editor *self) {
    return self->view;
}

// Settings ----------------------------------------------------------------------------------------

blk_editor_settings blk_bridge_editor_settings(const blk_bridge_editor *self) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self->owner));
    blk_editor_settings settings = {.size = sizeof(settings)};
    const blk_result result = blk_editor_settings_get(self->editor, &settings);
    BLK_BRIDGE_CHECK(result == BLK_OK);
    return settings;
}

// The brackets and the indentation of a document have one tab size, so all its editors have it too,
// as in Monaco.
blk_result blk_bridge_editor_settings_set(
    blk_bridge_editor *self, const blk_editor_settings *settings) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self->owner));
    const blk_editor_settings own = settings_own(self->owner, settings);
    const blk_result result = blk_editor_settings_set(self->editor, &own);
    if (result != BLK_OK || own.tab_size == self->owner->tab_size) return result;
    self->owner->tab_size = own.tab_size;
    for (blk_bridge_editor *one = self->owner->editors; one != NULL; one = one->next) {
        if (one == self) continue;
        blk_editor_settings others = blk_bridge_editor_settings(one);
        others.tab_size = own.tab_size;
        // What is right for one is right for all, and the rest was right before.
        const blk_result other = blk_editor_settings_set(one->editor, &others);
        BLK_BRIDGE_CHECK(other == BLK_OK);
    }
    return BLK_OK;
}

void blk_bridge_editor_focus_set(blk_bridge_editor *self, bool has_focus) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self->owner));
    blk_editor_focus_set(self->editor, has_focus ? 1U : 0U);
}

// Commands ----------------------------------------------------------------------------------------

// Colours some lines more for a command that lacks them. False if it has to go on without them.
static bool tokens_waited(blk_bridge_editor *self, uint32_t line_needed, bool has_waited) {
    if (has_waited) return false;
    if (blk_document_colours_run(self->owner->colours, WAITED_LINES) != 0) return true;
    blk_document_colours_info info = {.size = sizeof(info)};
    (void)blk_document_colours_info_get(self->owner->colours, &info);
    return info.lines_known > line_needed;
}

// Tries a command until it ends, and gives it what it asks for: widths, colours or memory. Each
// letter that is typed is a command, so after one that is refused only the others are left.
static blk_result command_run(
    blk_bridge_editor *self, blk_editor_command rest, blk_editor_answer *answer) {
    bool has_waited = false;
    uint32_t turns = 0;
    for (;;) {
        *answer = (blk_editor_answer){.size = sizeof(*answer)};
        const blk_result result = blk_editor_do(self->editor, &rest, answer);
        if (answer->text_done > 0) has_waited = false;
        const uint32_t next = blk_editor_command_next(&rest, result, answer);
        if (next == BLK_NEXT_WIDTHS) {
            if (!blk_bridge_widths_given(self->view, result, &turns)) return result;
        } else if (next == BLK_NEXT_COLOURS) {
            const bool is_ready = tokens_waited(self, answer->line_needed, has_waited);
            if (!is_ready) rest.flags |= BLK_HOW_WITHOUT_TOKENS;
            has_waited = true;
        } else if (next == BLK_NEXT_END ||
                   !blk_bridge_document_grow(self->owner, answer->missing_bytes)) {
            // It is full, or a snapshot holds what could be used again.
            return result;
        }
    }
}

// After anything that moved the cursors.
static void editor_moved(const blk_bridge_editor *self) {
    if (self->is_finding) (void)blk_finding_moved(self->finding);
}

blk_result blk_bridge_editor_run(blk_bridge_editor *self, const blk_editor_command *command) {
    const blk_bridge_text text = blk_bridge_document_text(self->owner);
    blk_editor_command rest = *command;
    blk_result result = blk_bridge_text_byte(&text, command->place, &rest.place);
    if (result == BLK_OK) result = blk_bridge_text_byte(&text, command->from, &rest.from);
    if (result != BLK_OK) return result;
    blk_editor_answer answer;
    result = command_run(self, rest, &answer);
    if (answer.is_almost_full != 0) blk_bridge_document_grow_ahead(self->owner);
    editor_moved(self);
    return result;
}

blk_result blk_bridge_editor_edit(blk_bridge_editor *self, blk_edit *edits, uint32_t count) {
    if (count == 0) return BLK_NOTHING_TO_DO;
    blk_result result = blk_bridge_edits_place(self->owner, edits, count);
    if (result != BLK_OK) return result;
    uint32_t turns = 0;
    for (;;) {
        blk_editor_answer answer = {.size = sizeof(answer)};
        result = blk_editor_edit(self->editor, edits, count, &answer);
        if (blk_bridge_widths_given(self->view, result, &turns)) continue;
        if (result == BLK_OK || answer.missing_bytes == 0) break;
        if (!blk_bridge_document_grow(self->owner, answer.missing_bytes)) break;
    }
    editor_moved(self);
    return result;
}

blk_result blk_bridge_editor_copied(blk_bridge_editor *self, blk_bridge_bytes *parts) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self->owner));
    const uint32_t count = blk_editor_copied(self->editor, NULL, 0);
    const uint64_t bytes = count * sizeof(blk_copied);
    if (!blk_bridge_bytes_grow(parts, bytes)) return BLK_OUT_OF_MEMORY;
    blk_copied *copied = (blk_copied *)(void *)&parts->items[parts->used];
    (void)blk_editor_copied(self->editor, copied, count);
    parts->used += bytes;
    return BLK_OK;
}

// Cursors -----------------------------------------------------------------------------------------

blk_result blk_bridge_editor_selections(blk_bridge_editor *self, blk_bridge_bytes *selections) {
    const blk_bridge_text text = blk_bridge_document_text(self->owner);
    const uint32_t count = blk_editor_selections(self->editor, NULL, 0);
    const uint64_t bytes = count * sizeof(blk_selection);
    if (!blk_bridge_bytes_grow(selections, bytes)) return BLK_OUT_OF_MEMORY;
    blk_selection *found = (blk_selection *)(void *)&selections->items[selections->used];
    (void)blk_editor_selections(self->editor, found, count);
    for (uint32_t index = 0; index < count; index += 1) {
        blk_result result = blk_bridge_text_count(&text, found[index].anchor, &found[index].anchor);
        if (result == BLK_OK) {
            result = blk_bridge_text_count(&text, found[index].cursor, &found[index].cursor);
        }
        if (result != BLK_OK) return result;
    }
    selections->used += bytes;
    return BLK_OK;
}

blk_result blk_bridge_editor_select(
    blk_bridge_editor *self, blk_selection *selections, uint32_t count) {
    const blk_bridge_text text = blk_bridge_document_text(self->owner);
    // The core says the same of too many as of a wrong one.
    blk_result result = count > self->owner->cursors_max ? BLK_LIMIT_REACHED : BLK_OK;
    for (uint32_t index = 0; index < count && result == BLK_OK; index += 1) {
        blk_selection *one = &selections[index];
        result = blk_bridge_text_byte(&text, one->anchor, &one->anchor);
        if (result == BLK_OK) result = blk_bridge_text_byte(&text, one->cursor, &one->cursor);
    }
    if (result != BLK_OK) return result;
    uint32_t turns = 0;
    do {
        result = blk_editor_select(self->editor, selections, count, NULL);
    } while (blk_bridge_widths_given(self->view, result, &turns));
    editor_moved(self);
    return result;
}

blk_result blk_bridge_editor_word(blk_bridge_editor *self, uint64_t place, blk_range *word) {
    const blk_bridge_text text = blk_bridge_document_text(self->owner);
    uint64_t byte = 0;
    blk_range found = {.start = 0};
    blk_result result = blk_bridge_text_byte(&text, place, &byte);
    if (result == BLK_OK) result = blk_editor_word(self->editor, byte, &found);
    if (result == BLK_OK) result = blk_bridge_text_count(&text, found.start, &word->start);
    return result == BLK_OK ? blk_bridge_text_count(&text, found.end, &word->end) : result;
}

// Folds -------------------------------------------------------------------------------------------

static bool folds_run(const blk_bridge_editor *self) {
    uint32_t state = BLK_FOLDS_DONE;
    if (blk_folds_step(self->folds, &state) != BLK_OK) return true;
    return state != BLK_FOLDS_MORE;
}

uint32_t blk_bridge_editor_fold_at(const blk_bridge_editor *self, uint32_t line) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self->owner));
    blk_fold fold = {.start_line = 0};
    if (blk_folds_at_line(self->folds, line, &fold) != BLK_OK) return BLK_BRIDGE_FOLD_NONE;
    return fold.is_collapsed != 0 ? BLK_BRIDGE_FOLD_CLOSED : BLK_BRIDGE_FOLD_OPEN;
}

blk_result blk_bridge_editor_fold(blk_bridge_editor *self, uint32_t kind, const uint32_t *line) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self->owner));
    // It needs all of them, as they are now.
    while (blk_document_indents_run(self->owner->indents, FOLD_LINES) == 0) continue;
    while (!folds_run(self)) continue;
    if (line != NULL && blk_bridge_editor_fold_at(self, *line) == BLK_BRIDGE_FOLD_NONE) {
        return BLK_NOTHING_TO_DO;
    }
    const blk_folds_command command = {.size = sizeof(command),
        .kind = kind,
        .lines_count = line == NULL ? 0U : 1U,
        .lines = line};
    return blk_folds_do(self->folds, &command);
}

// Later -------------------------------------------------------------------------------------------

bool blk_bridge_editor_rest(blk_bridge_editor *self) {
    const blk_bridge_document *owner = self->owner;
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(owner));
    blk_bridge_document_widen(self->owner);
    bool is_done = blk_document_colours_run(owner->colours, REST_LINES) != 0;
    is_done = blk_document_brackets_run(owner->brackets, REST_LINES) != 0 && is_done;
    const bool has_indents = blk_document_indents_run(owner->indents, REST_LINES) != 0;
    is_done = has_indents && folds_run(self) && is_done;
    is_done = blk_bridge_find_rest(self) && is_done;
    if (self->view == NULL) return is_done;
    if (blk_view_step(self->view->view) != 0) return is_done;
    // It does nothing while a letter has no width, and there may be no frame that asks for it.
    if (blk_view_widths_missing(self->view->view, NULL, 0) == 0) return false;
    uint32_t turns = 0;
    // One that nobody can measure would never end, and the rest does not wait for it.
    return !blk_bridge_widths_given(self->view, BLK_NEEDS_WIDTHS, &turns) && is_done;
}

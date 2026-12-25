// An editor of a document: its commands, its cursors, its folds, and what is left for later.
#include "module.h"

#include "check.h"
#include "web.h"

#include <blinky.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TAB_SIZE_USUAL 4U
#define BLANKS_MAX 128U         // Of indentation that a command writes in each line.
#define WRITTEN_MAX 1073741822U // The most that an editor takes.
#define LETTERS 64U             // Whose width is asked in one call to the page.
#define TURNS_MAX 1024U         // Of asking for something that is missing.
#define WAITED_LINES 2000U      // That a command waits for, some milliseconds. Then it goes on.
#define FRAME_LINES 200U        // That a frame colours. `web_editor_rest` goes on after it.
#define FIND_WORK 20000U        // Of each time, less than a millisecond.

// Making it ---------------------------------------------------------------------------------------

// The page gives the real sizes later, and until then none may be zero.
static void look_start(blk_view_settings *look) {
    *look = (blk_view_settings){.size = sizeof(*look)};
    (void)blk_view_settings_usual(look);
    look->width = 1;
    look->height = 1;
    look->row_height = 1;
    look->units = 1;
    look->narrow = 1;
    look->wide = 1;
    look->control = 1;
    look->colour_lines = FRAME_LINES;
}

static blk_result folds_open(web_editor *self) {
    blk_result result = blk_editor_indents_set(self->editor, self->owner->indents);
    if (result != BLK_OK || self->owner->indents == NULL) return result;
    const blk_folds_options options = {
        .size = sizeof(options), .allocator = web.allocator, .editor = self->editor};
    result = blk_folds_create(&options, &self->folds);
    if (result != BLK_OK) self->folds = NULL;
    return result;
}

static void saved_free(web_editor *self) {
    if (self->saved != NULL) {
        web_give(self->saved, self->saved_count * (uint32_t)sizeof(blk_fold_saved));
    }
    self->saved = NULL;
    self->saved_count = 0;
}

blk_result web_editor_parts_set(web_editor *self) {
    blk_result result = blk_editor_colours_set(self->editor, self->owner->colours);
    if (result == BLK_OK) result = blk_editor_brackets_set(self->editor, self->owner->brackets);
    if (result == BLK_OK) result = folds_open(self);
    if (result == BLK_OK && self->saved != NULL && self->folds != NULL) {
        // Some may have no room now, and the others are as they were.
        (void)blk_folds_restore(
            self->folds, self->saved, self->saved_count, self->has_folded_imports);
    }
    saved_free(self);
    return result;
}

static void folds_save(web_editor *self) {
    blk_folds_info info = {.size = sizeof(info)};
    (void)blk_folds_info_get(self->folds, &info);
    self->has_folded_imports = info.has_folded_imports;
    const uint32_t count = blk_folds_save(self->folds, NULL, 0);
    if (count == 0) return;
    self->saved = web_new(count * (uint64_t)sizeof(blk_fold_saved));
    if (self->saved == NULL) return; // Everything opens.
    self->saved_count = count;
    (void)blk_folds_save(self->folds, self->saved, count);
}

static void parts_leave(web_editor *self) {
    if (self->folds != NULL) blk_folds_destroy(self->folds);
    self->folds = NULL;
    (void)blk_editor_indents_set(self->editor, NULL);
    (void)blk_editor_brackets_set(self->editor, NULL);
    (void)blk_editor_colours_set(self->editor, NULL);
}

void web_editor_parts_leave(web_editor *self) {
    if (self->folds != NULL) folds_save(self);
    parts_leave(self);
}

// A pair is painted by how deep it is, and the pair of the cursor has a box.
static blk_result brackets_look(web_editor *self) {
    const blk_bracket_looks looks = {.size = sizeof(looks),
        .shows = BLK_BRACKETS_SHOW_ALWAYS,
        .match = {.look = WEB_LOOK_BRACKET_MATCH, .paint = BLK_PAINT_BACK},
        .look_first = WEB_LOOK_BRACKET_FIRST,
        .looks_count = WEB_LOOK_BRACKETS,
        .look_unexpected = WEB_LOOK_BRACKET_ALONE};
    return blk_view_brackets_set(self->view, &looks);
}

// What one command may write besides what a person types or pastes: all of the text again, as in
// capitals or with other blanks before each line.
static uint32_t written_max(const web_editor *self) {
    const uint64_t bytes = blk_text_end(blk_document_text(self->owner->document)).byte;
    const uint64_t blanks = (uint64_t)self->owner->edits_max * BLANKS_MAX;
    const uint64_t written = bytes + bytes / 4U + blanks;
    return written < WRITTEN_MAX ? (uint32_t)written : WRITTEN_MAX;
}

static blk_result editor_make(web_editor *self) {
    const blk_editor_options options = {.size = sizeof(options),
        .cursors_max = self->owner->cursors_max,
        .allocator = web.allocator,
        .document = self->owner->document,
        .edits_max = self->owner->edits_max,
        .text_bytes_max = written_max(self),
        .settings = &self->settings};
    blk_result result = blk_editor_create(&options, &self->editor);
    if (result != BLK_OK) {
        self->editor = NULL;
        return result;
    }
    result = blk_editor_language_set(self->editor, web.languages, self->owner->language);
    if (result == BLK_OK) result = web_editor_parts_set(self);
    if (result != BLK_OK) return result;
    const blk_view_options view = {.size = sizeof(view),
        .allocator = web.allocator,
        .editor = self->editor,
        .settings = &self->look};
    result = blk_view_create(&view, &self->view);
    if (result != BLK_OK) {
        self->view = NULL;
        return result;
    }
    result = blk_view_decorations_set(self->view, self->owner->marks);
    return result == BLK_OK ? brackets_look(self) : result;
}

static void editor_free(web_editor *self) {
    if (self->finding != NULL) {
        blk_view_finding_set(self->view, NULL);
        blk_finding_destroy(self->finding);
    }
    if (self->editor != NULL) parts_leave(self); // Nobody opens it again, so no fold is kept.
    saved_free(self);
    if (self->view != NULL) blk_view_destroy(self->view);
    if (self->editor != NULL) blk_editor_destroy(self->editor);
    web_give(self, sizeof(*self));
}

// Whether a file without any indentation yet starts with tabs: `make` does not run without them,
// and `gofmt` writes them.
static bool needs_tabs(uint32_t language) {
    static const char *const names[] = {"makefile", "go"};
    static const uint32_t names_bytes[] = {8, 2};
    const uint8_t *name = NULL;
    uint64_t name_bytes = 0;
    if (blk_language_name(web.languages, language, &name, &name_bytes) != BLK_OK) return false;
    for (uint32_t at = 0; at < sizeof(names) / sizeof(names[0]); at += 1) {
        if (name_bytes != names_bytes[at]) continue;
        if (__builtin_memcmp(name, names[at], names_bytes[at]) == 0) return true;
    }
    return false;
}

web_editor *WEB_EXPORT(web_editor_open)(web_document *document) {
    web_editor *self = web_new(sizeof(*self));
    web.numbers[0] = BLK_OUT_OF_MEMORY;
    if (self == NULL) return NULL;
    self->owner = document;
    look_start(&self->look);
    self->settings = (blk_editor_settings){.size = sizeof(self->settings)};
    // The ones that the document has room for, also if they are more than the usual ones.
    self->settings.cursors_limit = document->cursors_max;
    uint32_t inserts_spaces = needs_tabs(document->language) ? 0 : 1U;
    self->settings.tab_size = TAB_SIZE_USUAL;
    blk_text_guess_indentation(
        blk_document_text(document->document), &self->settings.tab_size, &inserts_spaces);
    // Only the first one guesses it: the others have the one of the document.
    if (document->tab_size > 0) self->settings.tab_size = document->tab_size;
    if (inserts_spaces == 0) self->settings.flags |= BLK_SETTING_TABS;
    const blk_result result = editor_make(self);
    web.numbers[0] = result;
    if (result != BLK_OK) {
        editor_free(self);
        return NULL;
    }
    document->tab_size = self->settings.tab_size;
    self->next = document->editors;
    document->editors = self;
    return self;
}

void WEB_EXPORT(web_editor_close)(web_editor *self) {
    web_editor **link = &self->owner->editors;
    while (*link != NULL && *link != self) link = &(*link)->next;
    WEB_CHECK(*link == self);
    *link = self->next;
    editor_free(self);
}

// Settings ----------------------------------------------------------------------------------------

bool web_widths_given(web_editor *self, blk_result result, uint32_t *turns) {
    static blk_letter_width letters[LETTERS];
    if (result != BLK_NEEDS_WIDTHS || *turns == TURNS_MAX) return false;
    *turns += 1U;
    uint32_t count = blk_view_widths_missing(self->view, letters, LETTERS);
    if (count == 0) blk_view_widths_clear(self->view); // There was no room for more.
    if (count > LETTERS) count = LETTERS;
    if (count > 0) web_measure(self, letters, count);
    return count == 0 || blk_view_widths_set(self->view, letters, count) == BLK_OK;
}

blk_editor_settings *WEB_EXPORT(web_editor_settings)(web_editor *self) {
    return &self->settings;
}

// The brackets and the indentation of a document have one tab size, so all its editors have it too,
// as in Monaco.
blk_result WEB_EXPORT(web_editor_settings_set)(web_editor *self) {
    const blk_result result = blk_editor_settings_set(self->editor, &self->settings);
    if (result != BLK_OK) return result;
    if (self->settings.tab_size == 0) self->settings.tab_size = TAB_SIZE_USUAL;
    if (self->settings.tab_size == self->owner->tab_size) return BLK_OK;
    self->owner->tab_size = self->settings.tab_size;
    for (web_editor *one = self->owner->editors; one != NULL; one = one->next) {
        if (one == self) continue;
        one->settings.tab_size = self->settings.tab_size;
        // What is right for one is right for all, and the rest was right before.
        const blk_result other = blk_editor_settings_set(one->editor, &one->settings);
        WEB_CHECK(other == BLK_OK);
    }
    return BLK_OK;
}

blk_view_settings *WEB_EXPORT(web_editor_look)(web_editor *self) {
    return &self->look;
}

blk_result WEB_EXPORT(web_editor_look_set)(web_editor *self, uint32_t is_other_font) {
    if (is_other_font != 0) blk_view_widths_clear(self->view);
    uint32_t turns = 0;
    blk_result result;
    do {
        result = blk_view_settings_set(self->view, &self->look);
    } while (web_widths_given(self, result, &turns));
    return result;
}

void WEB_EXPORT(web_editor_focus)(web_editor *self, uint32_t has_focus) {
    blk_editor_focus_set(self->editor, has_focus);
}

// Commands ----------------------------------------------------------------------------------------

blk_editor_command *WEB_EXPORT(web_editor_command)(web_editor *self) {
    self->command = (blk_editor_command){.size = sizeof(self->command)};
    return &self->command;
}

const blk_editor_answer *WEB_EXPORT(web_editor_answer)(const web_editor *self) {
    return &self->answer;
}

// Colours some lines more for a command that lacks them. False if it has to go on without them.
static bool tokens_waited(web_editor *self, bool has_waited) {
    if (has_waited || self->owner->colours == NULL) return false;
    if (blk_document_colours_run(self->owner->colours, WAITED_LINES) != 0) return true;
    blk_document_colours_info info = {.size = sizeof(info)};
    (void)blk_document_colours_info_get(self->owner->colours, &info);
    return info.lines_known > self->answer.line_needed;
}

// Tries a command until it ends, and gives it what it asks for: widths, colours or memory. Each
// letter that is typed is a command, so after one that is refused only the others are left.
static blk_result command_run(web_editor *self, blk_editor_command rest) {
    bool has_waited = false;
    uint32_t turns = 0;
    for (;;) {
        self->answer = (blk_editor_answer){.size = sizeof(self->answer)};
        const blk_result result = blk_editor_do(self->editor, &rest, &self->answer);
        if (self->answer.text_done > 0) {
            rest.text += self->answer.text_done;
            rest.text_bytes -= self->answer.text_done;
            has_waited = false;
        }
        if (web_widths_given(self, result, &turns)) continue;
        if (result == BLK_NEEDS_TOKENS && (rest.flags & BLK_HOW_WITHOUT_TOKENS) == 0) {
            if (self->answer.is_open != 0) {
                rest = (blk_editor_command){.size = sizeof(rest), .kind = BLK_DO_SEQUENCE_CONTINUE};
            }
            if (!tokens_waited(self, has_waited)) rest.flags |= BLK_HOW_WITHOUT_TOKENS;
            has_waited = true;
            continue;
        }
        // It is full, or a snapshot holds what could be used again.
        const bool is_short = result != BLK_OK && self->answer.missing_bytes > 0;
        if (!is_short || !web_document_grow(self->owner, self->answer.missing_bytes)) return result;
    }
}

blk_result WEB_EXPORT(web_editor_run)(web_editor *self) {
    const uint32_t content = web_document_info(self->owner)->content;
    const blk_result result = command_run(self, self->command);
    // Before a key has to forget the oldest undo.
    if (self->answer.is_almost_full != 0 && self->owner->room_bytes < WEB_ROOM_AHEAD_MAX) {
        (void)web_document_grow(self->owner, 0);
    }
    if (self->is_finding) (void)blk_finding_moved(self->finding);
    if (web_document_info(self->owner)->content != content) {
        web_document_changed(self->owner, NULL);
    }
    return result;
}

uint32_t WEB_EXPORT(web_editor_selections)(
    web_editor *self, blk_selection *selections, uint32_t count) {
    return blk_editor_selections(self->editor, selections, count);
}

blk_result WEB_EXPORT(web_editor_select)(
    web_editor *self, const blk_selection *selections, uint32_t count) {
    uint32_t turns = 0;
    blk_result result;
    do {
        self->answer = (blk_editor_answer){.size = sizeof(self->answer)};
        result = blk_editor_select(self->editor, selections, count, &self->answer);
    } while (web_widths_given(self, result, &turns));
    if (self->is_finding) (void)blk_finding_moved(self->finding);
    return result;
}

uint32_t WEB_EXPORT(web_editor_copied)(web_editor *self, blk_copied *copied, uint32_t count) {
    return blk_editor_copied(self->editor, copied, count);
}

blk_result WEB_EXPORT(web_editor_word)(web_editor *self, double place) {
    blk_range word = {.start = 0};
    const blk_result result = blk_editor_word(self->editor, web_place_of(place), &word);
    web.numbers[0] = (double)word.start;
    web.numbers[1] = (double)word.end;
    return result;
}

// Folds -------------------------------------------------------------------------------------------

static bool folds_run(web_editor *self) {
    uint32_t state = BLK_FOLDS_DONE;
    if (self->folds == NULL || blk_folds_step(self->folds, &state) != BLK_OK) return true;
    return state != BLK_FOLDS_MORE;
}

// A command of folds needs all of them, as they are now.
static void folds_end(web_editor *self) {
    while (blk_document_indents_run(self->owner->indents, 100000U) == 0) continue;
    while (!folds_run(self)) continue;
}

blk_result WEB_EXPORT(web_editor_fold)(web_editor *self, uint32_t kind, uint32_t levels) {
    if (self->folds == NULL) return BLK_NOTHING_TO_DO;
    folds_end(self);
    const blk_folds_command command = {.size = sizeof(command), .kind = kind, .levels = levels};
    return blk_folds_do(self->folds, &command);
}

blk_result WEB_EXPORT(web_editor_fold_press)(
    web_editor *self, uint32_t line, uint32_t is_recursive) {
    if (self->folds == NULL) return BLK_NOTHING_TO_DO;
    folds_end(self);
    const blk_folds_press press = {.size = sizeof(press),
        .line = line,
        .where = BLK_FOLDS_PRESS_ICON,
        .is_recursive = is_recursive};
    return blk_folds_press_do(self->folds, &press);
}

uint32_t WEB_EXPORT(web_editor_fold_of)(const web_editor *self, uint32_t line) {
    if (self->folds == NULL) return 0;
    blk_fold fold = {.start_line = 0};
    const uint32_t at = blk_folds_from(self->folds, line);
    if (blk_folds_get(self->folds, at, &fold) != BLK_OK || fold.start_line != line) return 0;
    // Its lines were deleted, and the next step of the folds takes it away.
    if (fold.end_line == fold.start_line) return 0;
    return fold.is_collapsed != 0 ? 2U : 1U;
}

// Find --------------------------------------------------------------------------------------------

static blk_result finding_make(web_editor *self) {
    const uint16_t paint = BLK_PAINT_BACK;
    const blk_finding_options options = {.size = sizeof(options),
        .allocator = web.allocator,
        .selections_max = self->owner->cursors_max,
        .looks = {.match = {.look = WEB_LOOK_MATCH, .paint = paint | BLK_PAINT_RULER},
            .current = {.look = WEB_LOOK_MATCH_CURRENT, .order = 1, .paint = paint},
            .scope = {.look = WEB_LOOK_SCOPE,
                .order = -1,
                .paint = paint,
                .flags = BLK_DECORATION_WHOLE_LINE}}};
    const blk_result result = blk_finding_create(&options, &self->finding);
    if (result != BLK_OK) self->finding = NULL;
    return result;
}

blk_result WEB_EXPORT(web_find_open)(web_editor *self) {
    if (self->is_finding) return BLK_NOTHING_TO_DO;
    blk_result result = self->finding == NULL ? finding_make(self) : BLK_OK;
    if (result == BLK_OK) result = blk_finding_open(self->finding, self->editor);
    if (result != BLK_OK) return result;
    blk_view_finding_set(self->view, self->finding);
    self->is_finding = true;
    return BLK_OK;
}

void WEB_EXPORT(web_find_close)(web_editor *self) {
    if (!self->is_finding) return;
    blk_view_finding_set(self->view, NULL);
    blk_finding_close(self->finding);
    self->is_finding = false;
    self->has_to_search = false;
    self->has_to_repeat = false;
    self->find_command = BLK_FINDING_SEARCH;
}

blk_result WEB_EXPORT(web_find_change)(web_editor *self, const blk_finding_asked *asked) {
    if (!self->is_finding) return BLK_NOTHING_TO_DO;
    if (self->has_to_repeat) return BLK_BUSY; // As in the middle of it.
    return blk_finding_change(self->finding, asked);
}

blk_result WEB_EXPORT(web_find_do)(web_editor *self, uint32_t command, uint32_t index) {
    if (!self->is_finding) return BLK_NOTHING_TO_DO;
    // Nor with the matches that there were before an edit.
    const bool is_waiting = self->has_to_repeat || self->has_to_search;
    if (is_waiting && command != BLK_FINDING_SEARCH) return BLK_BUSY;
    const blk_result result = blk_finding_do(self->finding, command, index);
    // One that is refused does not take the place of the one that goes on, and a search only starts
    // again the one that comes before it.
    if (result == BLK_OK && command != BLK_FINDING_SEARCH) {
        self->find_command = command;
        self->find_index = index;
    }
    return result;
}

const blk_finding_state *WEB_EXPORT(web_find_state)(web_editor *self) {
    self->found = (blk_finding_state){.size = sizeof(self->found)};
    if (!self->is_finding || blk_finding_get(self->finding, &self->found) != BLK_OK) return NULL;
    return &self->found;
}

uint32_t WEB_EXPORT(web_find_seed)(web_editor *self, uint32_t flags) {
    uint32_t bytes = 0;
    const blk_result result = blk_editor_seed(
        self->editor, flags, web_buffer(), WEB_BUFFER_BYTES, &bytes);
    return result == BLK_OK ? bytes : 0;
}

// Asks for the room that the last command lacked. The core searches again after a command that is
// refused, and until that ends the text is free, so what somebody types may not take its place.
static void find_room(web_editor *self) {
    const blk_finding_state *state = web_find_state(self);
    if (state == NULL || state->result != BLK_LIMIT_REACHED || state->missing_bytes == 0) return;
    if (self->has_to_repeat || self->find_command == BLK_FINDING_SEARCH) return;
    self->has_to_repeat = web_document_grow(self->owner, state->missing_bytes);
    // Without memory it stays refused, and the page is told.
    if (!self->has_to_repeat) self->find_command = BLK_FINDING_SEARCH;
}

// Goes on with a search or with what replaces all. It starts again if the document lacked room.
static bool find_run(web_editor *self) {
    if (!self->is_finding) return true;
    if (self->has_to_search && blk_finding_do(self->finding, BLK_FINDING_SEARCH, 0) == BLK_OK) {
        self->has_to_search = false;
    }
    const uint32_t content = web_document_info(self->owner)->content;
    const bool is_idle = blk_finding_step(self->finding, FIND_WORK) != 0;
    // It searches by itself after what it replaces, and the other ones have to be told.
    if (web_document_info(self->owner)->content != content) {
        web_document_changed(self->owner, self);
    }
    find_room(self);
    if (!is_idle || self->has_to_search) return false;
    if (!self->has_to_repeat) return true;
    self->has_to_repeat = false;
    return blk_finding_do(self->finding, self->find_command, self->find_index) != BLK_OK;
}

// Later -------------------------------------------------------------------------------------------

uint32_t WEB_EXPORT(web_editor_rest)(web_editor *self, uint32_t lines) {
    const web_document *owner = self->owner;
    (void)web_document_renew(self->owner);
    bool is_done = find_run(self);
    if (owner->colours != NULL) {
        is_done = blk_document_colours_run(owner->colours, lines) != 0 && is_done;
        is_done = blk_document_brackets_run(owner->brackets, lines) != 0 && is_done;
        const bool has_indents = blk_document_indents_run(owner->indents, lines) != 0;
        is_done = has_indents && folds_run(self) && is_done;
    }
    // It does nothing while a letter has no width, and there may be no frame that asks for it. Some
    // of them each time, so that the page says when to stop.
    const bool is_measured = blk_view_step(self->view) != 0;
    if (!is_measured && blk_view_widths_missing(self->view, NULL, 0) > 0) {
        uint32_t turns = 0;
        (void)web_widths_given(self, BLK_NEEDS_WIDTHS, &turns);
    }
    return is_done && is_measured ? 1U : 0U;
}

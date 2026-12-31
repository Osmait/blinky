// An app that folds, gives ranges as a server would, edits, and asks for the guides, with small
// limits and with a view that comes and goes, whose room the app may take. After each step that
// ends, the view hides just what is folded, or it has no room, and a command never hides a cursor
// that was seen. With little room, or with lines that the app hides, what the folds hide is still
// in one that is folded, and without them nothing is.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/objects.h"
#include "base/units.h"
#include "blinky_grammars.h"
#include "odd.h"
#include "test.h"
#include "text/app.h"
#include "view/projection.h"
#include "view/spans.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define CURSORS_MAX 4U
#define ROWS_MAX 24U
#define STEPS_MAX 150U
#define RANGES_MAX 8U
#define SAVED_MAX 32U
#define GUIDES_MAX 200U
#define LINES_MAX 2048U
#define ZONES_MAX 4U

typedef struct world {
    const uint8_t *data;
    size_t left;
    blk_allocator allocator;
    blk_document *document;
    blk_editor *editor;
    blk_view *view; // Or NULL.
    bool app_hides; // Some lines of the view.
    blk_document_colours *colours;
    blk_document_brackets *brackets;
    blk_document_indents *indents;
    blk_folds *folds;
    blk_fold_saved saved[SAVED_MAX];
    uint32_t saved_count;
} world;

static uint32_t take(world *self) {
    if (self->left == 0) return 0;
    self->left -= 1;
    self->data += 1;
    return self->data[-1];
}

static const char *const words[] = {"\n", "\n\n", "\n  ", "\n    ", "\n\t", "{", "}", "(", ")", "a",
    " ", "word ", "// #region\n", "// #endregion\n", "/*\n*/", "import a;\n",
    "a long line that has to wrap\n", "\xE4\xBD\xA0", "\t", "if (a) {\n  b();\n}\n"};

static blk_piece take_word(world *self) {
    const char *word = odd_word(words, sizeof(words) / sizeof(words[0]), take(self));
    return (blk_piece){.text = (const uint8_t *)word, .text_bytes = strlen(word)};
}

static uint64_t take_place(world *self) {
    const uint64_t any = ((uint64_t)take(self) << 8U) | take(self);
    const uint64_t end = blk_text_end(blk_document_text(self->document)).byte;
    uint64_t place = any % (end + 1U);
    blk_place found;
    while (blk_text_place(blk_document_text(self->document), place, &found) != BLK_OK) place -= 1;
    return place;
}

static uint32_t take_line(world *self) {
    const uint32_t any = take(self);
    return any == 0xFF ? UINT32_MAX : any % 40U;
}

static uint64_t version_of(const world *self) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(self->document, &info) == BLK_OK);
    return info.version;
}

static blk_folds_info info_of(const world *self) {
    blk_folds_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_folds_info_get(self->folds, &info) == BLK_OK);
    return info;
}

static uint32_t lines_of(const world *self) {
    const uint64_t lines = blk_text_end(blk_document_text(self->document)).line + 1U;
    TEST_CHECK(lines < UINT32_MAX);
    return (uint32_t)lines;
}

// The first one that starts at a line and hides something, looking at all of them.
static void at_line_check(const world *self, uint32_t line) {
    blk_fold wanted = {.start_line = 0};
    bool is_there = false;
    for (uint32_t at = 0; !is_there && blk_folds_get(self->folds, at, &wanted) == BLK_OK; at += 1) {
        is_there = wanted.start_line == line && wanted.end_line > line;
    }
    blk_fold fold;
    const blk_result result = blk_folds_at_line(self->folds, line, &fold);
    TEST_CHECK(result == (is_there ? BLK_OK : BLK_NOTHING_TO_DO));
    TEST_CHECK(!is_there || memcmp(&fold, &wanted, sizeof(fold)) == 0);
}

// What an app may read at any moment, also between an edit and the steps that look for the folds
// again. An edit may leave one with a single line, and some that are not in order any more.
static void folds_check(world *self) {
    const blk_folds_info info = info_of(self);
    const uint32_t lines = lines_of(self);
    uint32_t last = 0;
    for (uint32_t at = 0; at < info.count; at += 1) {
        blk_fold fold;
        TEST_CHECK(blk_folds_get(self->folds, at, &fold) == BLK_OK);
        TEST_CHECK(fold.start_line <= fold.end_line && fold.end_line < lines);
        TEST_CHECK(info.is_stale == 1 || at == 0 || fold.start_line > last);
        TEST_CHECK(info.is_stale == 1 || fold.start_line < fold.end_line);
        const uint32_t from = blk_folds_from(self->folds, fold.start_line);
        TEST_CHECK(from <= at && (info.is_stale == 1 || from == at));
        last = fold.start_line;
        at_line_check(self, fold.start_line);
        at_line_check(self, fold.end_line);
    }
    at_line_check(self, UINT32_MAX);
    blk_fold none;
    TEST_CHECK(blk_folds_get(self->folds, info.count, &none) == BLK_INVALID);
}

static bool is_hidden_by_folds(const world *self, uint32_t line) {
    const bk_projection *projection = bk_api_view_projection(self->view);
    TEST_CHECK(line < lines_of(self));
    return (bk_spans_at_line(&projection->spans, line).hidden_by & BK_HIDDEN_BY_FOLDS) != 0;
}

// The lines that are hidden, from the ranges that are folded.
static void hidden_check(world *self) {
    static bool hidden[LINES_MAX];
    const blk_folds_info info = info_of(self);
    const uint32_t lines = lines_of(self);
    if (lines > LINES_MAX || self->view == NULL) return;
    if (info.is_stale == 1) return;
    const bk_projection *projection = bk_api_view_projection(self->view);
    if (info.hidden_left_out > 0 && !self->app_hides) {
        // Two are kept for each zone, and a range asks for three at most.
        TEST_CHECK(!bk_spans_has_room(&projection->spans, (2U * ZONES_MAX) + 3U));
    }
    for (uint32_t line = 0; line < lines; line += 1) {
        hidden[line] = false;
    }
    blk_fold last = {.start_line = 0};
    for (uint32_t at = 0; at < info.count; at += 1) {
        blk_fold fold;
        TEST_CHECK(blk_folds_get(self->folds, at, &fold) == BLK_OK);
        TEST_CHECK(fold.start_line < fold.end_line && fold.end_line < lines);
        TEST_CHECK(at == 0 || fold.start_line > last.start_line);
        TEST_CHECK(blk_folds_from(self->folds, fold.start_line) == at);
        for (uint32_t line = fold.start_line + 1U; line <= fold.end_line; line += 1) {
            if (fold.is_collapsed == 1) hidden[line] = true;
        }
        last = fold;
    }
    for (uint32_t line = 0; line < lines; line += 1) {
        TEST_CHECK(hidden[line] || !is_hidden_by_folds(self, line));
        if (info.hidden_left_out > 0 || self->app_hides) continue;
        TEST_CHECK(bk_projection_is_seen(projection, (bk_line){line}) != hidden[line]);
    }
}

// Whether both ends of every selection are in lines that are seen. The folds take them to the line
// above, and do not know whether the app hides that one.
static bool cursors_are_seen(world *self) {
    if (self->view == NULL || self->app_hides) return false;
    const bk_projection *projection = bk_api_view_projection(self->view);
    const blk_text *text = blk_document_text(self->document);
    blk_selection selections[CURSORS_MAX];
    const uint32_t count = blk_editor_selections(self->editor, selections, CURSORS_MAX);
    for (uint32_t at = 0; at < count; at += 1) {
        blk_place cursor;
        blk_place anchor;
        TEST_CHECK(blk_text_place(text, selections[at].cursor, &cursor) == BLK_OK);
        TEST_CHECK(blk_text_place(text, selections[at].anchor, &anchor) == BLK_OK);
        if (!bk_projection_is_seen(projection, (bk_line){(uint32_t)cursor.line})) return false;
        if (!bk_projection_is_seen(projection, (bk_line){(uint32_t)anchor.line})) return false;
    }
    return true;
}

static void act_step(world *self) {
    const uint32_t steps = 1U + (take(self) % 8U);
    uint32_t state = BLK_FOLDS_MORE;
    for (uint32_t step = 0; step < steps && state == BLK_FOLDS_MORE; step += 1) {
        if (blk_folds_step(self->folds, &state) != BLK_OK) return;
    }
    if (state == BLK_FOLDS_DONE) hidden_check(self);
    if (state != BLK_FOLDS_NEEDS_RANGES) return;
    blk_fold_given ranges[RANGES_MAX];
    const uint32_t count = take(self) % (RANGES_MAX + 1U);
    for (uint32_t at = 0; at < count; at += 1) {
        const uint32_t start = take_line(self);
        ranges[at] = (blk_fold_given){
            .start_line = start, .end_line = start + (take(self) % 12U), .kind = take(self) % 6U};
    }
    const uint64_t version = version_of(self) + (take(self) % 8U == 0 ? 1U : 0U);
    (void)blk_folds_give(self->folds, version, count == 0 ? NULL : ranges, count);
}

static void act_command(world *self) {
    uint32_t lines[3] = {take_line(self), take_line(self), take_line(self)};
    const uint32_t shape = take(self);
    const uint32_t count = shape % 4U;
    const blk_folds_command command = {.size = sizeof(command),
        .kind = take(self) % (BLK_FOLDS_DO_GO_NEXT + 2U),
        .levels = shape >= 0xC0 ? BLK_FOLDS_ALL_LEVELS : (shape >> 2U) % 4U,
        .lines_count = count,
        .lines = count == 0 ? NULL : lines};
    const uint64_t version = info_of(self).version;
    const bool were_seen = cursors_are_seen(self);
    const blk_result result = blk_folds_do(self->folds, &command);
    TEST_CHECK((result == BLK_UNSUPPORTED) == (command.kind > BLK_FOLDS_DO_GO_NEXT));
    if (result == BLK_INVALID || result == BLK_BUSY || result == BLK_UNSUPPORTED) {
        TEST_CHECK(info_of(self).version == version);
        return;
    }
    TEST_CHECK(result == BLK_OK || result == BLK_NOTHING_TO_DO || result == BLK_LIMIT_REACHED);
    hidden_check(self);
    if (were_seen) TEST_CHECK(cursors_are_seen(self));
}

static void act_folds(world *self) {
    const uint32_t kind = take(self) % 6U;
    if (kind == 0) {
        const blk_folds_press press = {.size = sizeof(press),
            .line = take_line(self),
            .where = take(self) % 4U,
            .is_around = take(self) % 2U,
            .is_recursive = take(self) % 2U};
        const bool were_seen = cursors_are_seen(self);
        if (blk_folds_press_do(self->folds, &press) == BLK_OK) hidden_check(self);
        if (were_seen) TEST_CHECK(cursors_are_seen(self));
    }
    if (kind == 1) (void)blk_folds_reveal(self->folds);
    if (kind == 2) {
        const uint32_t count = blk_folds_save(self->folds, self->saved, SAVED_MAX);
        self->saved_count = count < SAVED_MAX ? count : SAVED_MAX;
    }
    if (kind == 3) {
        if (self->saved_count > 0 && take(self) % 4U == 0) {
            self->saved[take(self) % self->saved_count].end_line = take_line(self);
        }
        (void)blk_folds_restore(self->folds, self->saved, self->saved_count, take(self) % 2U);
    }
    if (kind == 4) (void)blk_folds_settings_set(self->folds, take(self) % 17U, take(self) % 24U);
    if (kind == 5) blk_folds_forget_given(self->folds);
}

static void act_guides(world *self) {
    static blk_guide found[GUIDES_MAX];
    if (self->view == NULL) return;
    blk_guides guides = {.size = sizeof(guides),
        .flags = ((take(self) << 8U) | take(self)) % 513U,
        .row_first = take(self) % 64U,
        .rows_count = take(self) % (ROWS_MAX + 2U),
        .guides = found,
        .guides_max = take(self) % GUIDES_MAX};
    if (blk_view_guides(self->view, &guides) != BLK_OK) return;
    TEST_CHECK(guides.guides_count <= guides.guides_max);
    // `blk_view_info_get` would measure the lines that are seen, and then there may be other rows.
    const uint32_t rows = bk_projection_rows(bk_api_view_projection(self->view));
    for (uint32_t at = 0; at < guides.guides_count; at += 1) {
        TEST_CHECK(found[at].row < rows && found[at].kind <= BLK_GUIDE_BOTTOM);
        TEST_CHECK(at == 0 || found[at].row >= found[at - 1U].row);
    }
}

static blk_view_settings take_settings(world *self) {
    blk_view_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_view_settings_usual(&settings) == BLK_OK);
    settings.width = 20U + take(self);
    settings.height = 10U + (take(self) % 200U);
    settings.row_height = 10;
    settings.units = 2;
    settings.narrow = 8;
    settings.wide = 16;
    settings.control = 8;
    settings.wrap = take(self) % 4U;
    settings.wrap_column = 4U + (take(self) % 30U);
    settings.wrap_indent = take(self) % 4U;
    return settings;
}

static void view_open(world *self) {
    const blk_view_settings settings = take_settings(self);
    const blk_view_options options = {.size = sizeof(options),
        .spans_max = take(self) % 2U == 0 ? 256U : 24U + (take(self) % 16U),
        .zones_max = ZONES_MAX,
        .tall_max = 4,
        .hints_max = 8,
        .hint_bytes_max = 256,
        .letters_max = 64,
        .rows_max = ROWS_MAX,
        .text_bytes_max = 4096,
        .row_bytes_max = 200,
        .pieces_max = 512,
        .tokens_max = 64,
        .decorations_max = 32,
        .selections_max = 32,
        .guides_max = 1U + (take(self) % 64U),
        .allocator = self->allocator,
        .editor = self->editor,
        .settings = &settings};
    TEST_CHECK(blk_view_create(&options, &self->view) == BLK_OK);
}

// The app hides some lines that are apart, which takes the room of the folds, or shows them all and
// goes on, as in its next frame.
static void act_room(world *self) {
    if (self->view == NULL) return;
    const uint32_t lines = lines_of(self);
    const uint32_t count = self->app_hides && take(self) % 2U == 0 ? 0U : 1U + (take(self) % 12U);
    const uint32_t first = take(self) % 8U;
    for (uint32_t index = 0; index < count && first < lines; index += 1) {
        const uint32_t line = first + (2U * index);
        if (line < lines) (void)blk_view_lines_hide(self->view, line, 1);
    }
    if (count > 0) {
        self->app_hides = true;
        return;
    }
    TEST_CHECK(blk_view_lines_show(self->view, 0, lines) == BLK_OK);
    self->app_hides = false;
    act_step(self);
}

static void act_view(world *self) {
    const uint32_t kind = take(self) % 6U;
    if (self->view == NULL) {
        view_open(self);
        return;
    }
    if (kind == 0) {
        blk_view_destroy(self->view);
        self->view = NULL;
        self->app_hides = false;
    }
    if (kind == 1) {
        const blk_view_settings settings = take_settings(self);
        TEST_CHECK(blk_view_settings_set(self->view, &settings) == BLK_OK);
    }
    if (kind == 2) {
        const uint64_t place = take_place(self);
        const blk_hint hint = {.size = sizeof(hint),
            .start = place,
            .end = place,
            .is_after = take(self) % 2U,
            .text = {.text = (const uint8_t *)": a hint", .text_bytes = 1U + (take(self) % 8U)}};
        blk_mark mark;
        (void)blk_view_hint_add(self->view, &hint, &mark);
    }
    if (kind == 3) (void)blk_view_scroll_set(self->view, (uint64_t)take(self) * 5U, 0);
    if (kind >= 4) {
        blk_frame frame = {.size = sizeof(frame)};
        TEST_CHECK(blk_view_frame(self->view, &frame) == BLK_OK);
    }
}

static void act_text(world *self) {
    static const uint32_t kinds[] = {BLK_DO_TYPE, BLK_DO_TYPE, BLK_DO_DOWN, BLK_DO_UNDO,
        BLK_DO_REDO, BLK_DO_BOTTOM, BLK_DO_TOP, BLK_DO_DELETE_LEFT};
    const uint32_t which = take(self);
    const blk_piece text = take_word(self);
    if (which % 4U == 0) {
        blk_selection selections[CURSORS_MAX];
        const uint32_t count = 1U + (take(self) % CURSORS_MAX);
        for (uint32_t at = 0; at < count; at += 1) {
            const uint64_t anchor = take_place(self);
            const uint64_t cursor = take(self) % 2U == 0 ? anchor : take_place(self);
            selections[at] = (blk_selection){.anchor = anchor, .cursor = cursor};
        }
        TEST_CHECK(blk_editor_select(self->editor, selections, count, NULL) == BLK_OK);
        return;
    }
    if (which % 4U == 1) {
        const uint64_t one = take_place(self);
        const uint64_t other = take_place(self);
        const blk_edit edit = {.start = one < other ? one : other,
            .end = one < other ? other : one,
            .text = text.text,
            .text_bytes = text.text_bytes};
        const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
        (void)blk_document_edit(self->document, &command, NULL);
        return;
    }
    // Some of them wait for the tokens in the middle, and then the folds do nothing.
    const uint32_t any = (which >> 2U) % 12U;
    const uint32_t others[] = {
        BLK_DO_PASTE, BLK_DO_SEQUENCE_CONTINUE, BLK_DO_SEQUENCE_CANCEL, BLK_DO_PASTE};
    const blk_editor_command command = {.size = sizeof(command),
        .kind = any < 8U ? kinds[any] : others[any - 8U],
        .flags = take(self) % 4U,
        .count = 1,
        .text = text.text,
        .text_bytes = text.text_bytes};
    (void)blk_editor_do(self->editor, &command, NULL);
}

static void act_rules(world *self) {
    const uint32_t kind = take(self) % 5U;
    if (kind == 0) {
        const blk_editor_settings settings = {.size = sizeof(settings),
            .tab_size = 1U + (take(self) % 8U),
            .indent_size = 1U + (take(self) % 8U)};
        TEST_CHECK(blk_editor_settings_set(self->editor, &settings) == BLK_OK);
    }
    if (kind == 1) {
        const uint32_t language = take(self) % 2U == 0 ? 0 : BLK_LANGUAGE_UNKNOWN;
        TEST_CHECK(blk_document_indents_language_set(self->indents, language) == BLK_OK);
    }
    if (kind == 2) (void)blk_document_colours_run(self->colours, take(self));
    if (kind == 3) (void)blk_document_brackets_run(self->brackets, take(self));
    if (kind == 4) (void)blk_document_indents_run(self->indents, 1);
}

// They never change, so every run has the same ones.
static const blk_languages *languages_get(void) {
    static app_memory memory;
    static blk_languages *languages;
    if (languages == NULL) {
        const blk_allocator allocator = app_allocator(&memory);
        const blk_grammar *const grammars[] = {blk_grammar_typescript()};
        TEST_CHECK(blk_languages_create(&allocator, grammars, 1, &languages) == BLK_OK);
    }
    return languages;
}

static void editor_open(world *self) {
    static const char text[] = "import a;\nimport b;\n\nif (a) {\n  b();\n  {\n    c\n  }\n}\n";
    const blk_document_options document = {.size = sizeof(document),
        .allocator = self->allocator,
        .text = (const uint8_t *)text,
        .text_bytes = take(self) % sizeof(text),
        .text_bytes_max = 8192};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    const blk_editor_options editor = {.size = sizeof(editor),
        .cursors_max = CURSORS_MAX,
        .allocator = self->allocator,
        .document = self->document,
        .edits_max = 64,
        .text_bytes_max = 1024,
        .undo_groups_max = 16,
        .undo_selections_max = 64,
        .line_bytes_max = 1024,
        .closed_max = 8,
        .sort_lines_max = 64};
    TEST_CHECK(blk_editor_create(&editor, &self->editor) == BLK_OK);
    blk_editor_focus_set(self->editor, 1);
    const blk_document_colours_options colours = {.size = sizeof(colours),
        .command_lines = 2,
        .allocator = self->allocator,
        .languages = languages_get(),
        .document = self->document};
    TEST_CHECK(blk_document_colours_create(&colours, &self->colours) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self->editor, languages_get(), 0) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(self->editor, self->colours) == BLK_OK);
    const blk_document_brackets_options brackets = {.size = sizeof(brackets),
        .brackets_max = 64,
        .allocator = self->allocator,
        .colours = self->colours,
        .document = self->document};
    TEST_CHECK(blk_document_brackets_create(&brackets, &self->brackets) == BLK_OK);
    TEST_CHECK(blk_editor_brackets_set(self->editor, self->brackets) == BLK_OK);
}

static void world_open(world *self) {
    editor_open(self);
    const uint32_t shape = take(self);
    const blk_document_indents_options indents = {.size = sizeof(indents),
        .lines_max = shape % 4U == 0 ? 16 : 0,
        .allocator = self->allocator,
        .document = self->document,
        .languages = languages_get()};
    TEST_CHECK(blk_document_indents_create(&indents, &self->indents) == BLK_OK);
    TEST_CHECK(blk_editor_indents_set(self->editor, self->indents) == BLK_OK);
    if ((shape & 16U) != 0) view_open(self);
    const blk_folds_options folds = {.size = sizeof(folds),
        .flags = take(self) % 16U,
        .limit = 4,
        .limit_max = 20,
        .kept_max = 1U + (take(self) % 8U),
        .allocator = self->allocator,
        .editor = self->editor};
    TEST_CHECK(blk_folds_create(&folds, &self->folds) == BLK_OK);
}

static void world_close(world *self) {
    if (self->view != NULL && self->saved_count % 2U == 0) {
        blk_view_destroy(self->view);
        self->view = NULL;
    }
    blk_folds_destroy(self->folds);
    for (uint32_t line = 0; self->view != NULL && line < lines_of(self); line += 1) {
        TEST_CHECK(!is_hidden_by_folds(self, line));
    }
    if (self->view != NULL) blk_view_destroy(self->view);
    blk_editor_destroy(self->editor);
    blk_document_indents_destroy(self->indents);
    blk_document_brackets_destroy(self->brackets);
    blk_document_colours_destroy(self->colours);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
}

// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    app_memory memory = {.allocations = 0};
    world self = {.data = data, .left = size, .allocator = app_allocator(&memory)};
    world_open(&self);
    for (uint32_t step = 0; step < STEPS_MAX && self.left > 0; step += 1) {
        const uint32_t which = take(&self) % 18U;
        if (which < 5) act_step(&self);
        if (which >= 5 && which < 8) act_command(&self);
        if (which == 8) act_folds(&self);
        if (which == 9) act_guides(&self);
        if (which == 10) act_view(&self);
        if (which == 11) act_rules(&self);
        if (which >= 12 && which < 16) act_text(&self);
        if (which >= 16) act_room(&self);
        folds_check(&self);
    }
    world_close(&self);
    TEST_CHECK(memory.alive == 0);
    return 0;
}

// Opens and closes what an app has: documents, editors, views and what helps them. The limits are
// small, so a run finds each one of them.
#include "simulator/simulator.h"

#include "api/convert.h"
#include "api/objects.h"
#include "base/units.h"
#include "blinky.h"
#include "blinky_grammars.h"
#include "blinky_vim.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "view/projection.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define COLUMN 8U
#define ROW 16U
#define RESERVED_MAX (UINT64_C(48) << 20U)

const blk_languages *sim_languages(void) {
    static app_memory memory;
    static blk_languages *languages;
    if (languages == NULL) {
        const blk_allocator allocator = app_allocator(&memory);
        const blk_grammar *const grammars[SIM_LANGUAGES] = {blk_grammar_typescript(),
            blk_grammar_cpp(), blk_grammar_python(), blk_grammar_html(), blk_grammar_markdown(),
            blk_grammar_ruby()};
        TEST_CHECK(blk_languages_create(&allocator, grammars, SIM_LANGUAGES, &languages) == BLK_OK);
    }
    return languages;
}

bool sim_gives_room(sim *self) {
    if (self->room == SIM_ROOM_NEVER) return false;
    return self->room == SIM_ROOM_ALWAYS || sim_choose(self, 2) == 0;
}

bool sim_reserve(sim *self, sim_document *of, uint64_t bytes) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(of->document, &info) == BLK_OK);
    if (bytes > RESERVED_MAX || info.reserved_bytes > RESERVED_MAX) return false;
    const blk_result done = blk_document_reserve(of->document, bytes);
    sim_say(self, "  reserve %u", (uint32_t)bytes);
    sim_did(self, "blk_document_reserve", done,
        SIM_BIT(BLK_OUT_OF_MEMORY) | SIM_BIT(BLK_LIMIT_REACHED) | SIM_BIT(BLK_BUSY));
    return done == BLK_OK;
}

// Documents ---------------------------------------------------------------------------------------

static blk_piece world_text(sim *self) {
    static const char *const texts[] = {"foo(bar, \"b\");\nif (foo) {\n  bar = [1];\n}\n", "",
        "one", "one two\n  three (a b)\n\nfour foo",
        "a(b{c}d) \"one\"\n\tif x\n\t\ty 9\n12 -7\n/* a\n b */\nfoo\n",
        "\xC3\xA9one e\xCC\x81 \xF0\x9F\x98\x80\nab\nabab\n\n<p>one <b>a</b></p>\n",
        "// #region a\nimport a;\nA {\n f() {\n  a;\n }\n\n g() {\n }\n}\n// #endregion\n",
        "def f(a):\n    if a:\n        return 1\n    # b\n\ndef g():\n    pass\n"};
    static char lines[16384];
    const uint32_t kind = sim_choose(self, 10);
    if (kind < sizeof(texts) / sizeof(texts[0])) return sim_piece(texts[kind]);
    const uint32_t count = 20U + sim_choose(self, 200);
    static const char *const parts[] = {"one two (three) foo", "  foo {", "    a \"b\" c", "  }",
        "", "a line that is long enough to take some rows of the screen when it wraps, foo",
        "\tx = 1;"};
    lines[0] = 0;
    for (uint32_t line = 0; line < count; line += 1) {
        test_text_add(lines, sizeof(lines), parts[(line * (kind - 6U)) % 7U]);
        test_text_add(lines, sizeof(lines), "\n");
    }
    return sim_piece(lines);
}

static void document_colours_open(sim *self, sim_document *of) {
    const blk_document_colours_options colours = {.size = sizeof(colours),
        .command_lines = 1U + sim_choose(self, 4),
        .language = of->language,
        .allocator = self->allocator,
        .languages = sim_languages(),
        .document = of->document};
    TEST_CHECK(blk_document_colours_create(&colours, &of->colours) == BLK_OK);
    if (sim_choose(self, 4) == 3) return;
    const blk_document_brackets_options brackets = {.size = sizeof(brackets),
        .brackets_max = sim_choose(self, 4) == 3 ? 8U : 0U,
        .allocator = self->allocator,
        .colours = of->colours,
        .document = of->document};
    TEST_CHECK(blk_document_brackets_create(&brackets, &of->brackets) == BLK_OK);
}

static void document_marks_open(sim *self, sim_document *of) {
    const blk_document_indents_options indents = {.size = sizeof(indents),
        .language = of->language,
        .allocator = self->allocator,
        .document = of->document,
        .languages = sim_languages()};
    TEST_CHECK(blk_document_indents_create(&indents, &of->indents) == BLK_OK);
    TEST_CHECK(
        blk_decorations_create(&self->allocator, of->document, 16, &of->decorations) == BLK_OK);
    const uint32_t flags = sim_choose(self, 2) * BLK_GIVEN_KEEPS_LINES;
    TEST_CHECK(blk_given_create(
                   &self->allocator, of->document, SIM_TOKENS_MAX, flags, &of->given) == BLK_OK);
    of->tokens_version = UINT64_MAX; // Nobody gave any.
}

void sim_document_open(sim *self, sim_document *of) {
    static uint8_t texts[SIM_DOCUMENTS_MAX][2][SIM_TEXT_MAX];
    const size_t place = (size_t)(of - self->documents);
    TEST_CHECK(of->document == NULL);
    (void)memset(of, 0, sizeof(*of));
    of->model.text = texts[place][0];
    of->model.first = texts[place][1];
    const blk_piece text = world_text(self);
    const uint64_t little = text.text_bytes + 16U + (128 * (uint64_t)sim_choose(self, 16));
    const uint64_t room = self->text_bytes_max > 0 ? self->text_bytes_max : little;
    const blk_document_options options = {.size = sizeof(options),
        .allocator = self->allocator,
        .text = text.text,
        .text_bytes = text.text_bytes,
        .text_bytes_max = room,
        .undo_steps_max = self->undo_steps_max,
        .edits_max = 64,
        .anchors_max = sim_choose(self, 4) == 3 ? 64U : 2048U};
    TEST_CHECK(blk_document_create(&options, &of->document) == BLK_OK);
    if (text.text_bytes % 2U == 0) {
        // As after so many edits that the numbers which an app sees start again a little later.
        bk_document *inside = bk_api_document(of->document);
        inside->content_count = UINT32_MAX - (text.text_bytes % 32U);
        inside->content = inside->content_count;
    }
    of->anchors_max = options.anchors_max;
    sim_choices_refill(self);
    of->number = sim_number(self);
    of->language = sim_choose(self, SIM_LANGUAGES);
    of->may_forget = self->text_bytes_max == 0 || self->undo_steps_max != 0;
    sim_say(self, "document %u: language %u, room for %u bytes and %u steps", of->number,
        of->language, (uint32_t)room, self->undo_steps_max);
    sim_say_piece(self, "text", text);
    sim_model_open(&of->model, of->document, text);
    if (sim_choose(self, 8) != 7) document_colours_open(self, of);
    document_marks_open(self, of);
    if (sim_choose(self, 2) == 0) sim_server_document_open(self, of);
}

/// With everything over it closed, only the app has anchors: there is room for all the others.
static void document_anchors_check(const sim_document *of) {
    uint32_t count = of->anchors_count;
    blk_anchor anchor;
    while (count <= of->anchors_max &&
           blk_anchor_add(of->document, 0, BLK_SIDE_BEFORE, &anchor) == BLK_OK) {
        count += 1;
    }
    TEST_CHECK(count == of->anchors_max);
}

void sim_document_close(sim *self, sim_document *of) {
    for (uint32_t index = 0; index < SIM_EDITORS_MAX; index += 1) {
        sim_editor *editor = &self->editors[index];
        if (editor->editor != NULL && editor->of == of) sim_editor_close(self, editor);
    }
    for (uint32_t index = 0; index < SIM_SNAPSHOTS_MAX; index += 1) {
        sim_snapshot *kept = &self->snapshots[index];
        if (kept->snapshot == NULL || kept->of != of) continue;
        TEST_CHECK(blk_document_destroy(of->document) == BLK_BUSY);
        blk_snapshot_release(kept->snapshot);
        kept->snapshot = NULL;
    }
    sim_server_document_close(self, of);
    blk_given_destroy(of->given);
    blk_decorations_destroy(of->decorations);
    blk_document_indents_destroy(of->indents);
    if (of->brackets != NULL) blk_document_brackets_destroy(of->brackets);
    if (of->colours != NULL) blk_document_colours_destroy(of->colours);
    document_anchors_check(of);
    TEST_CHECK(blk_document_destroy(of->document) == BLK_OK);
    of->document = NULL;
}

// Editors -----------------------------------------------------------------------------------------

blk_editor_settings sim_editor_settings(sim *self) {
    blk_editor_settings settings = {.size = sizeof(settings)};
    const uint32_t kind = sim_choose(self, 4);
    if (kind == 0) return settings;
    settings.flags = sim_choose(self, 1U << 14U);
    // Most of the time a person can write.
    if (kind != 1) settings.flags &= ~BLK_SETTING_READ_ONLY;
    settings.tab_size = sim_choose(self, 9);
    settings.indent_size = sim_choose(self, 5);
    settings.cursors_limit = sim_choose(self, 4) == 3 ? 3U : 0U;
    settings.auto_indent = sim_choose(self, 5);
    settings.close_brackets = sim_choose(self, 4);
    settings.close_quotes = sim_choose(self, 4);
    settings.surround = sim_choose(self, 4);
    settings.overtype_closed = sim_choose(self, 3);
    settings.delete_closed = sim_choose(self, 3);
    settings.multi_paste = sim_choose(self, 2);
    settings.match_mode = sim_choose(self, 3);
    return settings;
}

static void editor_completion_open(sim *self, sim_editor *editor) {
    const blk_completion_options completion = {.size = sizeof(completion),
        .items_max = 12,
        .text_bytes_max = 512,
        .near_max = 12,
        .insert_bytes_max = 256,
        .edits_max = 4,
        .typed_bytes_max = 64,
        .letters_max = 8,
        .allocator = self->allocator,
        .editor = editor->editor,
        .picks = self->picks};
    const blk_result done = blk_completion_create(&completion, &editor->completion);
    TEST_CHECK(done == BLK_OK || done == BLK_LIMIT_REACHED || editor->is_open);
    if (done != BLK_OK) return;
    const blk_piece letters[] = {sim_piece("."), sim_piece("(")};
    const blk_result set = blk_completion_sources_set(editor->completion, letters, 2);
    TEST_CHECK(set == BLK_OK || editor->is_open);
    editor->completion_asked = 0;
}

static void editor_proposals_open(sim *self, sim_editor *editor) {
    editor_completion_open(self, editor);
    const blk_suggestions_options suggestions = {.size = sizeof(suggestions),
        .mode = sim_choose(self, 3),
        .allocator = self->allocator,
        .editor = editor->editor,
        .count_max = 4,
        .text_bytes_max = 512,
        .parts_max = 16,
        .edits_max = 4,
        .proposal_bytes_max = 256};
    blk_result done = blk_suggestions_create(&suggestions, &editor->suggestions);
    TEST_CHECK(done == BLK_OK || done == BLK_LIMIT_REACHED);
    const blk_next_edit_options next_edit = {.size = sizeof(next_edit),
        .allocator = self->allocator,
        .editor = editor->editor,
        .pieces_max = 8,
        .text_bytes_max = 1024,
        .lines_max = 32,
        .boxes_max = 64,
        .lines_bytes_max = 1024};
    done = blk_next_edit_create(&next_edit, &editor->next_edit);
    TEST_CHECK(done == BLK_OK || done == BLK_LIMIT_REACHED);
}

static void editor_signatures_open(sim *self, sim_editor *editor) {
    const blk_signatures_options signatures = {.size = sizeof(signatures),
        .flags = BLK_SIGNATURES_AUTOMATIC | BLK_SIGNATURES_CYCLE,
        .allocator = self->allocator,
        .editor = editor->editor};
    const blk_result done = blk_signatures_create(&signatures, &editor->signatures);
    TEST_CHECK(done == (editor->is_open ? BLK_BUSY : BLK_OK));
    if (done != BLK_OK) return;
    TEST_CHECK(
        blk_signatures_letters_set(editor->signatures, sim_piece("(,"), sim_piece(")")) == BLK_OK);
    editor->signatures_asked = 0;
}

static void editor_formatting_open(sim *self, sim_editor *editor) {
    const blk_formatting_options formatting = {.size = sizeof(formatting),
        .flags = BLK_FORMATTING_ON_TYPE | BLK_FORMATTING_ON_PASTE,
        .allocator = self->allocator,
        .editor = editor->editor};
    const blk_result done = blk_formatting_create(&formatting, &editor->formatting);
    TEST_CHECK(done == BLK_OK || done == BLK_LIMIT_REACHED || editor->is_open);
    if (done != BLK_OK) return;
    TEST_CHECK(blk_formatting_letters_set(editor->formatting, sim_piece(";}\n")) == BLK_OK);
    editor->formatting_asked = 0;
}

void sim_helper_change(sim *self, sim_editor *editor) {
    const uint32_t which = sim_choose(self, 3);
    if (which == 0 && editor->signatures != NULL) {
        blk_signatures_destroy(editor->signatures);
        editor->signatures = NULL;
    } else if (which == 0) {
        editor_signatures_open(self, editor);
    } else if (which == 1 && editor->formatting != NULL) {
        blk_formatting_destroy(editor->formatting);
        editor->formatting = NULL;
    } else if (which == 1) {
        editor_formatting_open(self, editor);
    } else if (editor->completion != NULL) {
        blk_completion_destroy(editor->completion);
        editor->completion = NULL;
    } else {
        editor_completion_open(self, editor);
    }
    sim_done(self, "a helper goes away or comes back");
}

static void editor_helpers_open(sim *self, sim_editor *editor) {
    if (sim_choose(self, 4) != 3) editor_proposals_open(self, editor);
    editor_signatures_open(self, editor);
    editor_formatting_open(self, editor);
}

static void editor_window_open(sim *self, sim_editor *editor) {
    const blk_result done = blk_vim_window_open(
        self->vim, editor->of->document, editor->editor, editor->view, &editor->window);
    TEST_CHECK(done == BLK_OK);
}

void sim_editor_open(sim *self, sim_editor *editor, sim_document *of) {
    TEST_CHECK(editor->editor == NULL);
    (void)memset(editor, 0, sizeof(*editor));
    const blk_editor_settings settings = sim_editor_settings(self);
    const blk_editor_options options = {.size = sizeof(options),
        .cursors_max = SIM_CURSORS_MAX,
        .allocator = self->allocator,
        .document = of->document,
        .edits_max = 256,
        .text_bytes_max = 16384,
        .undo_groups_max = 32,
        .undo_selections_max = 256,
        .line_bytes_max = 1024,
        .closed_max = 32,
        .compose_bytes_max = 1024,
        .sort_lines_max = 256,
        .cursor_undo_selections_max = 128,
        .find_bytes_max = 128,
        .snippet_markers_max = 64,
        .snippet_bytes_max = 1024,
        .snippet_edits_max = 8,
        .linked_ranges_max = 8,
        .settings = &settings};
    TEST_CHECK(blk_editor_create(&options, &editor->editor) == BLK_OK);
    editor->of = of;
    editor->number = sim_number(self);
    sim_choices_refill(self);
    const uint32_t shape = sim_choose(self, 64);
    sim_say(self, "editor %u of document %u, shape %u, settings %u", editor->number, of->number,
        shape, settings.flags);
    TEST_CHECK(blk_editor_language_set(editor->editor, sim_languages(), of->language) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(editor->editor, of->colours) == BLK_OK);
    if (of->brackets != NULL) {
        TEST_CHECK(blk_editor_brackets_set(editor->editor, of->brackets) == BLK_OK);
    }
    TEST_CHECK(blk_editor_indents_set(editor->editor, of->indents) == BLK_OK);
    TEST_CHECK(blk_editor_growing_set(editor->editor, self->growing, shape % 4U) == BLK_OK);
    blk_editor_focus_set(editor->editor, 1);
    if (shape % 8U != 7) sim_view_open(self, editor);
    editor_helpers_open(self, editor);
    if (shape / 8U % 2U == 0) editor_window_open(self, editor);
}

static void editor_marks_close(sim *self, sim_editor *editor) {
    if (self->finding_at == editor) {
        blk_finding_close(self->finding);
        self->finding_at = NULL;
    }
    for (uint32_t index = 0; index < 2; index += 1) {
        if (self->echoes_at[index] != editor) continue;
        blk_echoes_close(self->echoes[index]);
        self->echoes_at[index] = NULL;
    }
}

void sim_editor_close(sim *self, sim_editor *editor) {
    sim_say(self, "editor %u is closed", editor->number);
    if (editor->window != 0) {
        TEST_CHECK(blk_vim_window_close(self->vim, editor->window) == BLK_OK);
    }
    editor->window = 0;
    editor_marks_close(self, editor);
    if (editor->next_edit != NULL) blk_next_edit_destroy(editor->next_edit);
    if (editor->suggestions != NULL) blk_suggestions_destroy(editor->suggestions);
    if (editor->formatting != NULL) blk_formatting_destroy(editor->formatting);
    if (editor->signatures != NULL) blk_signatures_destroy(editor->signatures);
    if (editor->completion != NULL) blk_completion_destroy(editor->completion);
    sim_view_close(self, editor);
    blk_editor_destroy(editor->editor);
    editor->editor = NULL;
}

// Views -------------------------------------------------------------------------------------------

blk_view_settings sim_view_settings(sim *self) {
    blk_view_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_view_settings_usual(&settings) == BLK_OK);
    const uint32_t kind = sim_choose(self, 4);
    settings.width = (COLUMN * (8U + sim_choose(self, 60))) + 2U;
    settings.height = ROW * (1U + sim_choose(self, 24));
    settings.row_height = ROW;
    settings.units = 1;
    settings.narrow = COLUMN;
    settings.wide = 2U * COLUMN;
    settings.control = 2U * COLUMN;
    settings.wrap = sim_choose(self, 2);
    if (kind != 0) return settings;
    settings.flags = sim_choose(self, 512);
    settings.wrap = sim_choose(self, 4);
    settings.wrap_column = 6U + sim_choose(self, 40);
    settings.wrap_indent = sim_choose(self, 4);
    settings.rows_around = sim_choose(self, 4);
    settings.whitespace = sim_choose(self, 5);
    settings.colour_lines = 1U + sim_choose(self, 100);
    settings.row_bytes_max = sim_choose(self, 4) == 3 ? 40U : 0U;
    return settings;
}

blk_view_settings sim_view_narrow(sim *self, const sim_editor *editor) {
    blk_view_settings settings = editor->settings;
    TEST_CHECK(settings.size == sizeof(settings));
    settings.width = COLUMN * (2U + sim_choose(self, 30));
    settings.height = ROW * (1U + sim_choose(self, 24));
    settings.wrap = BLK_WRAP_ON;
    return settings;
}

static void view_parts_open(sim *self, sim_editor *editor) {
    TEST_CHECK(blk_view_decorations_set(editor->view, editor->of->decorations) == BLK_OK);
    TEST_CHECK(blk_view_given_set(editor->view, 0, editor->of->given) == BLK_OK);
    TEST_CHECK(blk_view_echoes_set(editor->view, 0, self->echoes[0]) == BLK_OK);
    TEST_CHECK(blk_view_echoes_set(editor->view, 1, self->echoes[1]) == BLK_OK);
    blk_view_finding_set(editor->view, self->finding);
    const blk_bracket_looks looks = {.size = sizeof(looks),
        .shows = sim_choose(self, 3),
        .match = {.look = 9, .paint = BLK_PAINT_BACK},
        .look_first = 20,
        .looks_count = 3,
        .look_unexpected = 30};
    TEST_CHECK(blk_view_brackets_set(editor->view, &looks) == BLK_OK);
    if (sim_choose(self, 4) == 3) return;
    const blk_folds_options folds = {.size = sizeof(folds),
        .flags = sim_choose(self, 16) & ~BLK_FOLDS_OFF,
        .limit = 64,
        .kept_max = 8,
        .allocator = self->allocator,
        .editor = editor->editor};
    blk_result done = blk_folds_create(&folds, &editor->folds);
    TEST_CHECK(done == BLK_OK || done == BLK_LIMIT_REACHED);
    if (done != BLK_OK) return;
    const blk_sticky_options sticky = {
        .size = sizeof(sticky), .allocator = self->allocator, .view = editor->view};
    done = blk_sticky_create(&sticky, &editor->sticky);
    TEST_CHECK(done == BLK_OK || done == BLK_LIMIT_REACHED);
}

void sim_view_open(sim *self, sim_editor *editor) {
    sim_choices_refill(self);
    editor->settings = sim_view_settings(self);
    sim_choices_refill(self);
    const blk_view_options options = {.size = sizeof(options),
        .spans_max = 1024,
        .zones_max = 8,
        .tall_max = 8,
        .hints_max = 8,
        .hint_bytes_max = 512,
        .letters_max = sim_choose(self, 4) == 3 ? 16U : 256U,
        .rows_max = SIM_ROWS_MAX,
        .text_bytes_max = 16384,
        .row_bytes_max = 1000,
        .pieces_max = 2048,
        .tokens_max = 256,
        .decorations_max = 256,
        .selections_max = 128,
        .guides_max = 64,
        .allocator = self->allocator,
        .editor = editor->editor,
        .settings = &editor->settings,
        .bidi_bytes_max = sim_choose(self, 2) * 1000U};
    const blk_result done = blk_view_create(&options, &editor->view);
    TEST_CHECK(done == BLK_OK || done == BLK_LIMIT_REACHED);
    editor->rows_count = 0;
    editor->has_hints = false;
    sim_say(self, "  view of %u by %u, wrap %u, flags %u", editor->settings.width,
        editor->settings.height, editor->settings.wrap, editor->settings.flags);
    if (done == BLK_OK) view_parts_open(self, editor);
}

/// Without the folds, and with what the app hid, there is no line that nobody can read.
static void view_lines_look(const sim_editor *editor) {
    const uint64_t end = blk_text_end(blk_document_text(editor->of->document)).line;
    const uint32_t lines = (uint32_t)end + 1U;
    TEST_CHECK(blk_view_lines_show(editor->view, 0, lines) == BLK_OK);
    const bk_projection *projection = bk_api_view_projection(editor->view);
    for (uint32_t line = 0; line < lines; line += 1) {
        TEST_CHECK(bk_projection_is_seen(projection, (bk_line){line}));
    }
}

void sim_view_close(sim *self, sim_editor *editor) {
    (void)self;
    if (editor->sticky != NULL) blk_sticky_destroy(editor->sticky);
    if (editor->folds != NULL) blk_folds_destroy(editor->folds);
    if (editor->view != NULL) view_lines_look(editor);
    if (editor->view != NULL) blk_view_destroy(editor->view);
    editor->sticky = NULL;
    editor->folds = NULL;
    editor->view = NULL;
}

// Everything --------------------------------------------------------------------------------------

static void world_finding_open(sim *self) {
    const blk_decoration look = {.look = 2, .paint = BLK_PAINT_BACK};
    const blk_finding_options finding = {.size = sizeof(finding),
        .text_bytes_max = 128,
        .allocator = self->allocator,
        .matches_max = 1U + sim_choose(self, 64),
        .shown_max = 64,
        .scopes_max = 4,
        .edits_max = 1U + sim_choose(self, 16),
        .written_bytes_max = 1024,
        .selections_max = SIM_CURSORS_MAX,
        .looks = {.match = look, .current = look, .current_line = look, .scope = look}};
    TEST_CHECK(blk_finding_create(&finding, &self->finding) == BLK_OK);
    const blk_echoes_options echoes = {.size = sizeof(echoes),
        .text_bytes_max = 128,
        .matches_max = 16,
        .allocator = self->allocator,
        .looks = {look, look, look}};
    TEST_CHECK(blk_echoes_create(&echoes, &self->echoes[0]) == BLK_OK);
    TEST_CHECK(blk_echoes_create(&echoes, &self->echoes[1]) == BLK_OK);
    const blk_picks_options picks = {.size = sizeof(picks),
        .picks_max = 8,
        .text_bytes_max = 256,
        .selection = sim_choose(self, 3),
        .allocator = self->allocator};
    TEST_CHECK(blk_picks_create(&picks, &self->picks) == BLK_OK);
    TEST_CHECK(blk_growing_create(&self->allocator, SIM_CURSORS_MAX, &self->growing) == BLK_OK);
}

static void world_vim_open(sim *self) {
    const blk_vim_options options = {.size = sizeof(options),
        .work_bytes_max = 1U << (17U + sim_choose(self, 3)),
        .text_bytes_max = 1U << 16U,
        .keys_max = 1024,
        .repeat_keys_max = 1024,
        .mappings_max = 16,
        .mapping_keys_max = 256,
        .insert_bytes_max = 4096,
        .block_rows_max = 256,
        .windows_max = SIM_EDITORS_MAX,
        .events_max = 8U + (sim_choose(self, 2) * 56U),
        .event_bytes_max = 4096,
        .actions_max = 8,
        .commands_max = 8,
        .history_bytes_max = 2048,
        .flags = sim_choose(self, 4), // BLK_VIM_CLOSES_PAIRS and BLK_VIM_FINDS_LINES.
        .allocator = self->allocator};
    TEST_CHECK(blk_vim_create(&options, &self->vim) == BLK_OK);
    TEST_CHECK(blk_vim_action_define(self->vim, sim_piece("ask"),
                   BLK_VIM_ACTION_WAITS | BLK_VIM_ACTION_REPEATS, sim_piece("")) == BLK_OK);
    TEST_CHECK(blk_vim_action_define(self->vim, sim_piece("comment"),
                   BLK_VIM_ACTION_OPERATOR | BLK_VIM_ACTION_ENDS_VISUAL, sim_piece("")) == BLK_OK);
    TEST_CHECK(blk_vim_map(self->vim, BLK_VIM_MAP_NORMAL, sim_piece("ga"),
                   sim_piece("<Plug>(ask)")) == BLK_OK);
    TEST_CHECK(blk_vim_map(self->vim, BLK_VIM_MAP_NORMAL | BLK_VIM_MAP_VISUAL, sim_piece("gc"),
                   sim_piece("<Plug>(comment)")) == BLK_OK);
    TEST_CHECK(blk_vim_command_define(self->vim, sim_piece("Ask"), 3,
                   BLK_VIM_COMMAND_RANGE | BLK_VIM_COMMAND_BANG | BLK_VIM_COMMAND_ARGUMENTS |
                       BLK_VIM_COMMAND_WAITS) == BLK_OK);
}

void sim_open(sim *self, uint64_t setup) {
    static const uint32_t looks[] = {1, 1, 3, 10};
    static const uint32_t rooms[] = {1U << 20U, 0};
    static const uint32_t steps[] = {0, 0, 4, 32};
    const bool is_said = self->is_said;
    (void)memset(self, 0, sizeof(*self));
    self->is_said = is_said;
    sim_choices_set(self, setup, UINT64_MAX);
    self->allocator = app_allocator(&self->memory);
    self->time = 1000;
    self->look_every = looks[sim_choose(self, 4)];
    self->text_bytes_max = rooms[sim_choose(self, 2)];
    self->undo_steps_max = steps[sim_choose(self, 4)];
    self->room = sim_choose(self, 3);
    self->tell_every = 1U + (sim_choose(self, 3) / 2U * 4U);
    (void)memcpy(self->clipboard, "from\nafar", 9);
    self->clipboard_bytes = 9;
    world_finding_open(self);
    world_vim_open(self);
    self->server = sim_server_open(self);
    for (uint32_t index = 0; index < SIM_DOCUMENTS_MAX; index += 1) {
        sim_choices_refill(self);
        if (index == 0 || sim_choose(self, 2) == 1) {
            sim_document_open(self, &self->documents[index]);
        }
    }
    for (uint32_t index = 0; index < SIM_EDITORS_MAX; index += 1) {
        sim_choices_refill(self);
        if (index == 2 && sim_choose(self, 2) == 0) continue;
        sim_editor_open(self, &self->editors[index], sim_any_document(self));
    }
    sim_choices_set(self, 0, UINT64_MAX);
    sim_look(self);
}

void sim_close(sim *self) {
    self->memory.fails_at = 0;
    for (uint32_t index = 0; index < SIM_DOCUMENTS_MAX; index += 1) {
        if (self->documents[index].document != NULL) {
            sim_document_close(self, &self->documents[index]);
        }
    }
    sim_server_close(self);
    blk_vim_destroy(self->vim);
    blk_growing_destroy(self->growing);
    blk_picks_destroy(self->picks);
    blk_echoes_destroy(self->echoes[1]);
    blk_echoes_destroy(self->echoes[0]);
    blk_finding_destroy(self->finding);
    TEST_CHECK(self->memory.alive == 0);
}

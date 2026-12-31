#include "language/bracket_model.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/stretches.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "blinky.h"
#include "blinky_grammars.h"
#include "edit/brackets.h"
#include "edit/brackets_kept.h"
#include "edit/colours.h"
#include "edit/tokens.h"
#include "language/bracket_find.h"
#include "language/bracket_guides.h"
#include "language/bracket_pairs.h"
#include "language/bracket_tree.h"
#include "rules/bracket_kinds.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/line_edits.h"
#include "text/positions.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define MODEL_TEXT_MAX 12000U
#define MODEL_TOKENS_MAX 20000U
#define MODEL_FOUND_MAX 40U
#define MODEL_DEPTH_MAX 150U
#define MODEL_GUIDES_MAX 20000U
#define MODEL_NONE UINT32_MAX

typedef struct model_bracket {
    bk_bracket_at at;
    bool is_close;
    bool is_text;    // It opens where it is too deep.
    uint32_t other;  // The bracket of the same pair, or MODEL_NONE.
    uint32_t around; // The open bracket of the pair around it, or MODEL_NONE.
    uint32_t end;    // Of its pair, for one that opens.
    uint32_t level;
} model_bracket;

typedef struct model {
    app_memory memory;
    bk_languages *languages;
    uint32_t language;
    bk_document *document;
    void *place;
    uint64_t place_bytes;
    bk_colours colours;
    bk_colours again; // Opened for each check: it colours the text from its start.
    bk_brackets slow;
    bk_brackets fast; // It asks the tree.
    bk_bracket_pairs pairs;
    bk_tokens tokens;
    bk_token given[MODEL_TOKENS_MAX];
    uint32_t line_first[MODEL_TEXT_MAX + 2U];
    uint8_t text[MODEL_TEXT_MAX + 1U];
    uint32_t size;
    model_bracket list[MODEL_TEXT_MAX];
    uint32_t count;
    // What the brackets were when somebody looked at them last.
    uint64_t version;
    uint32_t version_hash;
    bool has_version;
} model;

typedef struct source {
    const uint8_t *bytes;
    uint32_t count;
    uint32_t at;
} source;

static uint32_t source_take(source *from, uint32_t limit) {
    const uint8_t byte = from->at < from->count ? from->bytes[from->at] : 0;
    from->at += 1;
    return byte % limit;
}

static uint32_t source_place(source *from, uint32_t limit) {
    const uint32_t high = source_take(from, 256);
    return ((high * 256U) + source_take(from, 256)) % limit;
}

// Opening ----------------------------------------------------------------------------------------

typedef struct model_options {
    uint32_t brackets_max;
    uint32_t lines_max; // Of the colours.
    uint32_t few;       // Lists of so many stretches, or zero for the usual ones.
} model_options;

static void model_make(model *self, bk_arena *arena, const model_options *options) {
    const bk_colours_limits limits = {.lines_max = options->lines_max,
        .tokens_max = 512,
        .command_lines = 1000,
        .kept_max = options->few};
    const bk_colours_limits all = {
        .lines_max = options->lines_max, .tokens_max = 512, .command_lines = MODEL_TEXT_MAX};
    self->colours = bk_colours_create(arena, self->languages, &limits);
    self->again = bk_colours_create(arena, self->languages, &all);
    self->slow = bk_brackets_create(arena, MODEL_TEXT_MAX);
    self->fast = bk_brackets_create(arena, MODEL_TEXT_MAX);
    self->pairs = bk_bracket_pairs_create(arena, self->languages, options->brackets_max);
    if (options->few > 0) self->pairs.pending.count_max = options->few;
}

static void model_given(model *self);

// One time for every run: a fuzzer has thousands of them, and to read six grammars takes longer
// than all the rest. Nobody changes them.
static bk_languages *model_languages(void) {
    static app_memory memory;
    static bk_languages *languages;
    if (languages != NULL) return languages;
    const blk_grammar *grammars[] = {blk_grammar_plaintext(), blk_grammar_typescript(),
        blk_grammar_html(), blk_grammar_vb(), blk_grammar_javascript(), blk_grammar_css()};
    const blk_allocator allocator = app_allocator(&memory);
    TEST_CHECK(bk_languages_create(&allocator, grammars, 6, &languages) == BK_OK);
    return languages;
}

static void model_open(model *self, source *from) {
    self->has_version = false;
    self->memory = (app_memory){.allocations = 0};
    self->languages = model_languages();
    self->document = app_document(&self->memory, "", MODEL_TEXT_MAX * 4U);
    self->language = source_take(from, 4);
    const uint32_t sizes[] = {MODEL_TEXT_MAX, MODEL_TEXT_MAX, MODEL_TEXT_MAX, 60};
    const uint32_t lines[] = {MODEL_TEXT_MAX * 2U, MODEL_TEXT_MAX * 2U, 40};
    const uint32_t few[] = {0, 0, 2, 3, 6};
    const model_options options = {.brackets_max = sizes[source_take(from, 4)],
        .lines_max = lines[source_take(from, 3)],
        .few = few[source_take(from, 5)]};
    bk_arena arena = bk_arena_measure();
    model_make(self, &arena, &options);
    self->place_bytes = arena.used_bytes;
    self->place = aligned_alloc(64, (size_t)((self->place_bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->place != NULL);
    arena = bk_arena_open(self->place, self->place_bytes);
    model_make(self, &arena, &options);
    bk_arena_seal(&arena);
    bk_colours_open(&self->colours, self->document, self->language);
    bk_brackets_language(&self->slow, self->languages, self->language);
    bk_brackets_language(&self->fast, self->languages, self->language);
    static const bk_tokens_source sources[] = {
        BK_TOKENS_NONE, BK_TOKENS_GIVEN, BK_TOKENS_COLOURS, BK_TOKENS_COLOURS};
    self->tokens = (bk_tokens){.source = sources[source_take(from, 4)]};
    self->tokens.colours = &self->colours;
    self->tokens.is_complete = true;
    self->size = 0;
    model_given(self);
    const bk_bracket_text_of text = {.document = self->document,
        .language = self->language,
        .tokens = &self->tokens,
        .tab_size = 4};
    TEST_CHECK(bk_bracket_pairs_open(&self->pairs, &text) == BK_OK);
    bk_brackets_index_set(&self->fast, &self->pairs.index);
}

static void model_close(model *self) {
    bk_bracket_pairs_close(&self->pairs);
    bk_memory_allow(self->place, self->place_bytes);
    free(self->place);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

// The parser --------------------------------------------------------------------------------------

static void model_read(model *self) {
    const bk_reader reader = bk_document_reader(self->document);
    self->size = bk_reader_end(&reader).of[BK_SUM_BYTES];
    TEST_CHECK(self->size <= MODEL_TEXT_MAX);
    TEST_CHECK(bk_reader_copy(&reader, (bk_byte){0}, self->text, self->size) == self->size);
    self->text[self->size] = '\n';
}

// Tokens of an app: each `"` starts a string or ends it, in its line. A line with a letter that is
// not ASCII has no tokens yet.
static void model_given(model *self) {
    if (self->tokens.source != BK_TOKENS_GIVEN) return;
    model_read(self);
    uint32_t count = 0;
    uint32_t line = 0;
    uint32_t start = 0;
    while (start <= self->size) {
        self->line_first[line] = count;
        bool is_string = false;
        bool is_ready = true;
        uint32_t end = start;
        for (uint32_t from = start; self->text[end] != '\n'; end += 1) {
            if (self->text[end] >= 0x80U) is_ready = false;
            if (self->text[end] != '"' && end > from) continue;
            if (self->text[end] == '"') is_string = !is_string;
            TEST_CHECK(count < MODEL_TOKENS_MAX);
            self->given[count] = (bk_token){.start = end - start,
                .language = BK_INDEX_NONE,
                .kind = is_string ? BK_CODE_STRING : BK_CODE_PLAIN,
                .has_brackets = true};
            count += 1;
        }
        if (count == self->line_first[line]) {
            self->given[count] = *bk_tokens_plain();
            count += 1;
        }
        if (!is_ready) count = self->line_first[line];
        start = end + 1U;
        line += 1;
    }
    self->line_first[line] = count;
    self->tokens.tokens = self->given;
    self->tokens.line_first = self->line_first;
    self->tokens.lines_count = line;
    self->tokens.version = self->document->version;
    const bk_tokens_bounds bounds = {
        .tokens_count = count, .languages_count = self->languages->count, .lines = line};
    TEST_CHECK(bk_tokens_check(&self->tokens, &bounds));
}

static const bk_token *model_tokens(model *self, uint32_t line, uint32_t *count) {
    const bk_token *first = bk_tokens_plain();
    *count = 1;
    if (self->tokens.source == BK_TOKENS_COLOURS) {
        uint32_t lines = UINT32_MAX;
        TEST_CHECK(bk_colours_line(&self->again, line, &lines, &first, count));
    } else if (self->tokens.source == BK_TOKENS_GIVEN) {
        const uint32_t own = self->line_first[line + 1U] - self->line_first[line];
        if (own > 0) first = &self->given[self->line_first[line]];
        if (own > 0) *count = own;
    }
    return first;
}

static const bk_bracket_kind *model_kind(const model *self, uint32_t index) {
    TEST_CHECK(index < self->count);
    return bk_bracket_kind_at(self->languages, self->list[index].at.kind);
}

// The brackets of the text, in the first `lines` lines, without looking at their pairs.
static void model_scan(model *self, uint32_t lines) {
    self->count = 0;
    uint32_t start = 0;
    for (uint32_t line = 0; line < lines; line += 1) {
        uint32_t size = 0;
        while (self->text[start + size] != '\n') size += 1;
        uint32_t count = 0;
        const bk_token *tokens = model_tokens(self, line, &count);
        for (uint32_t index = 0; index < count; index += 1) {
            if (tokens[index].kind != BK_CODE_PLAIN) continue;
            bk_bracket_part part = {.line = &self->text[start],
                .from = index == 0 ? 0U : tokens[index].start,
                .end = index + 1U < count ? tokens[index + 1U].start : size};
            uint32_t language = tokens[index].language;
            if (language == BK_INDEX_NONE) language = self->language;
            uint32_t at = 0;
            while (part.from < part.end) {
                const uint32_t kind = bk_bracket_next(self->languages, language, &part, &at);
                if (kind == BK_BRACKET_NONE) break;
                const uint32_t bytes = bk_bracket_kind_at(self->languages, kind)->size;
                self->list[self->count] = (model_bracket){
                    .at = {.start = start + at, .end = start + at + bytes, .kind = kind}};
                self->count += 1;
            }
        }
        start += size + 1U;
    }
}

static void model_parse(model *self) {
    uint32_t stack[MODEL_DEPTH_MAX];
    uint32_t depth = 0;
    for (uint32_t index = 0; index < self->count; index += 1) {
        model_bracket *own = &self->list[index];
        const bk_bracket_kind *kind = model_kind(self, index);
        own->is_close = kind->is_close;
        own->other = MODEL_NONE;
        own->around = depth > 0 ? stack[depth - 1U] : MODEL_NONE;
        own->level = depth;
        own->end = self->size;
        if (!kind->is_close) {
            own->is_text = depth == MODEL_DEPTH_MAX;
            if (own->is_text) continue;
            stack[depth] = index;
            depth += 1;
            continue;
        }
        uint32_t at = depth;
        while (at > 0 && !bk_bracket_closes(kind, model_kind(self, stack[at - 1U]))) at -= 1;
        if (at == 0) continue;
        for (uint32_t above = at; above < depth; above += 1) {
            self->list[stack[above]].end = own->at.start;
        }
        depth = at - 1U;
        const uint32_t open = stack[depth];
        own->other = open;
        own->around = self->list[open].around;
        own->level = depth;
        self->list[open].other = index;
        self->list[open].end = own->at.end;
    }
}

// Questions
// ----------------------------------------------------------------------------------------

static bool model_is_same(const bk_bracket_at *one, const bk_bracket_at *other) {
    return one->start == other->start && one->end == other->end && one->kind == other->kind;
}

static bool model_has_colour(const model *self, uint32_t open, bool only_coloured) {
    const uint32_t close = self->list[open].other;
    if (!only_coloured || close == MODEL_NONE) return true;
    return bk_bracket_closes_coloured(model_kind(self, close), model_kind(self, open));
}

// How many pairs are around one, and how many of those open with its text.
static void model_levels(
    const model *self, uint32_t open, bool only_coloured, uint32_t *level, uint32_t *same) {
    *level = 0;
    *same = 0;
    for (uint32_t at = self->list[open].around; at != MODEL_NONE; at = self->list[at].around) {
        if (!model_has_colour(self, at, only_coloured)) continue;
        *level += 1;
        if (model_kind(self, at)->name == model_kind(self, open)->name) *same += 1;
    }
}

static void model_check_marks(model *self, bk_bracket_range range, bool only_coloured) {
    bk_bracket_mark marks[MODEL_FOUND_MAX];
    bk_bracket_found_marks found = {.marks = marks, .max = MODEL_FOUND_MAX};
    bk_bracket_find_marks(&self->pairs, range, only_coloured, &found);
    uint32_t count = 0;
    for (uint32_t index = 0; index < self->count; index += 1) {
        const model_bracket *own = &self->list[index];
        if (own->is_text || own->at.end < range.start || own->at.start > range.end) continue;
        if (own->at.start == range.end && range.end > 0) {
            const model_bracket *before = index > 0 ? &self->list[index - 1U] : NULL;
            if (before == NULL || before->is_close || before->is_text) break;
            if (before->at.end != range.end) break;
            // The closing bracket of a pair around that one also closes it, where the range ends.
            if (own->is_close && own->other != MODEL_NONE && own->other + 1U != index) break;
        }
        const uint32_t open = own->is_close ? own->other : index;
        uint32_t level = 0;
        uint32_t same = 0;
        bool is_unexpected = own->other == MODEL_NONE;
        if (open != MODEL_NONE) {
            if (!model_has_colour(self, open, only_coloured)) continue;
            model_levels(self, open, only_coloured, &level, &same);
        } else {
            model_levels(self, index, only_coloured, &level, &same);
            level -= 1U;
            same = 0;
        }
        if (count == found.count) {
            TEST_CHECK(found.has_more && count == found.max);
            return;
        }
        TEST_CHECK(model_is_same(&marks[count].at, &own->at));
        TEST_CHECK(marks[count].level == (int32_t)level);
        TEST_CHECK(marks[count].level_same == same);
        TEST_CHECK(marks[count].is_unexpected == is_unexpected);
        count += 1;
    }
    TEST_CHECK(count == found.count);
    TEST_CHECK(!found.has_more);
}

static void model_check_pair(const model *self, const bk_bracket_pair *pair, uint32_t open) {
    const model_bracket *own = &self->list[open];
    uint32_t level = 0;
    uint32_t same = 0;
    model_levels(self, open, false, &level, &same);
    TEST_CHECK(model_is_same(&pair->open, &own->at));
    TEST_CHECK(pair->end == own->end);
    TEST_CHECK(pair->is_closed == (own->other != MODEL_NONE));
    TEST_CHECK(!pair->is_closed || model_is_same(&pair->close, &self->list[own->other].at));
    TEST_CHECK(pair->level == level);
    TEST_CHECK(pair->level_same == same);
}

static void model_check_pairs(model *self, bk_bracket_range range) {
    bk_bracket_pair pairs[MODEL_FOUND_MAX];
    bk_bracket_found_pairs found = {.pairs = pairs, .max = MODEL_FOUND_MAX};
    bk_bracket_find_pairs(&self->pairs, range, &found);
    uint32_t count = 0;
    for (uint32_t index = 0; index < self->count; index += 1) {
        const model_bracket *own = &self->list[index];
        if (own->is_text || own->is_close) continue;
        if (own->at.start > range.end || own->end < range.start) continue;
        if (count == found.count) {
            TEST_CHECK(found.has_more && count == found.max);
            return;
        }
        model_check_pair(self, &pairs[count], index);
        count += 1;
    }
    TEST_CHECK(count == found.count);
    TEST_CHECK(!found.has_more);
}

static void model_check_place(model *self, uint32_t place) {
    uint32_t match = MODEL_NONE;
    uint32_t match_start = 0;
    uint32_t enclosing = MODEL_NONE;
    uint32_t previous = MODEL_NONE;
    uint32_t next = MODEL_NONE;
    for (uint32_t index = 0; index < self->count; index += 1) {
        const model_bracket *own = &self->list[index];
        if (own->is_text || (own->is_close && own->other == MODEL_NONE)) continue;
        if (own->at.start < place) previous = index;
        if (own->at.end > place && next == MODEL_NONE) next = index;
        if (own->other == MODEL_NONE || own->is_close) continue;
        const model_bracket *close = &self->list[own->other];
        if (own->at.start < place && place < own->end) enclosing = index;
        const bool on_open = own->at.start <= place && place <= own->at.end;
        const bool on_close = close->at.start <= place && place <= close->at.end;
        if (!on_open && !on_close) continue;
        const uint32_t start = on_open ? own->at.start : close->at.start;
        if (match == MODEL_NONE || start >= match_start) {
            match = index;
            match_start = start;
        }
    }
    bk_bracket_pair pair;
    TEST_CHECK(bk_bracket_find_match(&self->pairs, place, &pair) == (match != MODEL_NONE));
    if (match != MODEL_NONE) model_check_pair(self, &pair, match);
    TEST_CHECK(bk_bracket_find_enclosing(&self->pairs, place, &pair) == (enclosing != MODEL_NONE));
    if (enclosing != MODEL_NONE) model_check_pair(self, &pair, enclosing);
    bk_bracket_at at;
    TEST_CHECK(bk_bracket_find_previous(&self->pairs, place, &at) == (previous != MODEL_NONE));
    if (previous != MODEL_NONE) TEST_CHECK(model_is_same(&at, &self->list[previous].at));
    TEST_CHECK(bk_bracket_find_next(&self->pairs, place, &at) == (next != MODEL_NONE));
    if (next != MODEL_NONE) TEST_CHECK(model_is_same(&at, &self->list[next].at));
}

// Lines ------------------------------------------------------------------------------------------

static uint32_t model_line(const model *self, uint32_t byte) {
    uint32_t line = 0;
    for (uint32_t at = 0; at < byte; at += 1) line += self->text[at] == '\n' ? 1U : 0U;
    return line;
}

static uint32_t model_line_start(const model *self, uint32_t line) {
    uint32_t start = 0;
    for (; line > 0; start += 1) line -= self->text[start] == '\n' ? 1U : 0U;
    return start;
}

// The visible column of a byte, from 1, or MODEL_NONE for the first letter of a blank line.
static uint32_t model_visible(const model *self, uint32_t line, uint32_t byte) {
    uint32_t visible = 0;
    for (uint32_t at = model_line_start(self, line); at < byte; at += 1) {
        const uint8_t letter = self->text[at];
        if (byte == MODEL_NONE && letter == '\n') return MODEL_NONE;
        if (byte == MODEL_NONE && letter != ' ' && letter != '\t') return visible + 1U;
        if (letter == '\t') {
            visible += self->pairs.tab_size - (visible % self->pairs.tab_size);
        } else if (letter < 0x80U || letter >= 0xC0U) {
            visible += 1;
        }
    }
    return visible + 1U;
}

typedef struct model_guides {
    bk_bracket_guide list[MODEL_GUIDES_MAX];
    uint32_t count;
} model_guides;

// Adds one after the ones of its line whose column is not greater.
static void model_guides_add(model_guides *guides, bk_bracket_guide guide) {
    TEST_CHECK(guides->count < MODEL_GUIDES_MAX);
    uint32_t at = guides->count;
    for (; at > 0; at -= 1) {
        const bk_bracket_guide *before = &guides->list[at - 1U];
        if (before->line < guide.line) break;
        if (before->line == guide.line && before->visible <= guide.visible) break;
        guides->list[at] = guides->list[at - 1U];
    }
    guides->list[at] = guide;
    guides->count += 1;
}

// `getLinesBracketGuides` as it is written.
static void model_guides_pair(const model *self, const bk_bracket_guides_options *options,
    uint32_t open, uint32_t active, model_guides *guides) {
    const model_bracket *own = &self->list[open];
    if (own->other == MODEL_NONE || (open != active && !options->has_inactive)) return;
    const model_bracket *close = &self->list[own->other];
    const uint32_t start = model_line(self, own->at.start);
    const uint32_t end = model_line(self, close->at.start);
    uint32_t level = 0;
    uint32_t same = 0;
    model_levels(self, open, false, &level, &same);
    const bk_bracket_guide plain = {.from = BK_INDEX_NONE,
        .to = BK_INDEX_NONE,
        .after = BK_INDEX_NONE,
        .before = BK_INDEX_NONE,
        .level = options->by_kind ? same : level,
        .is_active = options->highlights_active && open == active};
    const bool is_across = options->across == BK_BRACKET_ACROSS_ALL ||
                           (options->across == BK_BRACKET_ACROSS_ACTIVE && open == active);
    bk_bracket_guide guide = plain;
    guide.is_across = true;
    if (start == end) {
        guide.line = start;
        guide.from = own->at.end;
        guide.to = close->at.start;
        if (is_across) model_guides_add(guides, guide);
        return;
    }
    const uint32_t start_visible = model_visible(self, start, own->at.start);
    const uint32_t end_visible = model_visible(self, end, close->at.start);
    uint32_t visible = start_visible < end_visible ? start_visible : end_visible;
    for (uint32_t line = start + 1U; line <= end; line += 1) {
        const uint32_t lead = model_visible(self, line, MODEL_NONE);
        if (lead < visible) visible = lead;
    }
    const bool has_text = model_visible(self, end, MODEL_NONE) < end_visible;
    const uint32_t last = end < options->line_last ? end : options->line_last;
    for (uint32_t line = options->line_first; line < last + (has_text ? 1U : 0U); line += 1) {
        if (line < start) continue;
        bk_bracket_guide down = plain;
        down.line = line;
        down.visible = visible;
        if (line == start) down.after = own->at.start;
        if (line == end) down.before = close->at.start;
        model_guides_add(guides, down);
    }
    if (!is_across) return;
    guide.visible = visible;
    guide.line = start;
    guide.to = own->at.start;
    if (start >= options->line_first && start_visible > visible) model_guides_add(guides, guide);
    guide.line = end;
    guide.to = close->at.start;
    guide.is_top = !has_text;
    if (end <= options->line_last && end_visible > visible) model_guides_add(guides, guide);
}

static void model_check_guides(model *self, source *from, uint32_t place) {
    static bk_bracket_pair pairs[MODEL_TEXT_MAX];
    static bk_bracket_guide guides[MODEL_GUIDES_MAX];
    static model_guides expected;
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t lines = bk_line_count(&reader);
    const uint32_t first = source_place(from, lines);
    const uint32_t more = source_take(from, 30);
    const bk_bracket_across across[] = {
        BK_BRACKET_ACROSS_NONE, BK_BRACKET_ACROSS_ACTIVE, BK_BRACKET_ACROSS_ALL};
    const bk_bracket_guides_options options = {.line_first = first,
        .line_last = first + more < lines ? first + more : lines - 1U,
        .active = source_take(from, 4) == 0 ? BK_INDEX_NONE : place,
        .has_inactive = source_take(from, 4) != 0,
        .highlights_active = source_take(from, 2) == 0,
        .across = across[source_take(from, 3)],
        .by_kind = source_take(from, 2) == 0};
    uint32_t active = MODEL_NONE;
    for (uint32_t index = 0; index < self->count && options.active != BK_INDEX_NONE; index += 1) {
        const model_bracket *own = &self->list[index];
        if (own->is_text || own->is_close) continue;
        if (own->at.start < place && place < own->end) active = index;
    }
    bk_bracket_pair around;
    if (options.active != BK_INDEX_NONE) {
        const bool is_around = bk_bracket_find_around(&self->pairs, place, &around);
        TEST_CHECK(is_around == (active != MODEL_NONE));
        if (is_around) model_check_pair(self, &around, active);
    }
    const uint32_t start = model_line_start(self, options.line_first);
    uint32_t end = model_line_start(self, options.line_last);
    while (self->text[end] != '\n') end += 1;
    expected.count = 0;
    for (uint32_t index = 0; index < self->count; index += 1) {
        const model_bracket *own = &self->list[index];
        if (own->is_text || own->is_close || own->at.start > end || own->end < start) continue;
        model_guides_pair(self, &options, index, active, &expected);
    }
    bk_bracket_found_pairs room = {.pairs = pairs, .max = MODEL_TEXT_MAX};
    bk_bracket_found_guides found = {.guides = guides, .max = MODEL_GUIDES_MAX};
    bk_bracket_guides(&self->pairs, &options, &room, &found);
    TEST_CHECK(!found.has_more);
    TEST_CHECK(found.count == expected.count);
    for (uint32_t index = 0; index < found.count; index += 1) {
        const bk_bracket_guide *one = &guides[index];
        const bk_bracket_guide *other = &expected.list[index];
        TEST_CHECK(one->line == other->line && one->visible == other->visible);
        TEST_CHECK(one->from == other->from && one->to == other->to);
        TEST_CHECK(one->after == other->after && one->before == other->before);
        TEST_CHECK(one->level == other->level && one->is_active == other->is_active);
        TEST_CHECK(one->is_across == other->is_across && one->is_top == other->is_top);
    }
}

// The questions of typing, with the tree and without it, at any moment.
static void model_check_typing(model *self, uint32_t place, uint32_t which) {
    const bk_reader reader = bk_document_reader(self->document);
    place %= bk_reader_end(&reader).of[BK_SUM_BYTES] + 1U;
    if (!bk_reader_is_place(&reader, place)) return;
    const uint32_t kinds = self->languages->bracket_kinds.count - 1U;
    if (kinds == 0) return;
    const bk_bracket_kind *kind = bk_bracket_kind_at(self->languages, 1U + (which % kinds));
    bk_tokens_ask asks[2] = {{.tokens = &self->tokens, .document = self->document, .lines = 50},
        {.tokens = &self->tokens, .document = self->document, .lines = 50}};
    uint64_t opens[2] = {0, 0};
    bool answers[2];
    // The one with the tree goes first: the other one makes the colours go on.
    if (kind->is_close) {
        answers[0] = bk_brackets_open_of(
            &self->fast, &reader, &asks[0], kind->name, place, &opens[0]);
        answers[1] = bk_brackets_open_of(
            &self->slow, &reader, &asks[1], kind->name, place, &opens[1]);
    } else {
        answers[0] = bk_brackets_unmatched_after(&self->fast, &reader, &asks[0], kind->name, place,
            &(bk_brackets_last){.is_known = false});
        answers[1] = bk_brackets_unmatched_after(&self->slow, &reader, &asks[1], kind->name, place,
            &(bk_brackets_last){.is_known = false});
    }
    if (asks[0].has_need) return;
    TEST_CHECK(!asks[1].has_need);
    TEST_CHECK(answers[0] == answers[1]);
    if (answers[0]) TEST_CHECK(opens[0] == opens[1]);
}

// Steps
// --------------------------------------------------------------------------------------------

static const char *const model_snippets[] = {"(", ")", "[", "]", "{", "}", "<", ">", "\n", " ",
    "\t", "a", "\"", "/*", "*/", "<!--", "-->", "If ", "End If", "if", "<script>", "</script>",
    "({[", "]})", "a\n\tb\n", "()", "{\n  x\n}\n", "\n\n", "\xC3\xB1", "// (\n", "Sub a\nEnd Sub\n",
    "           "};

#define MODEL_EDITS_MAX 6U
#define MODEL_LINE_EDITS_MAX 90U // The document undoes 100.
#define MODEL_SNIPPET_BYTES 24U  // The longest one, and more.

static void model_edit(model *self, source *from) {
    static uint8_t text[4096];
    const uint32_t snippets = sizeof(model_snippets) / sizeof(model_snippets[0]);
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
    uint32_t start = source_place(from, size + 1U);
    uint32_t end = start;
    const uint32_t erases = source_take(from, 8);
    if (erases == 0) end = start + source_take(from, 6);
    if (erases == 1) end = start + source_place(from, 3000);
    if (end > size) end = size;
    while (!bk_reader_is_place(&reader, start)) start -= 1U;
    while (!bk_reader_is_place(&reader, end)) end += 1U;
    uint32_t written = 0;
    const uint32_t parts = source_take(from, 4);
    for (uint32_t part = 0; part < parts; part += 1) {
        const char *snippet = model_snippets[source_take(from, snippets)];
        const uint32_t bytes = (uint32_t)strlen(snippet);
        const uint32_t many = source_take(from, 16);
        const uint32_t times = many == 0 ? 1U + source_take(from, 250) : 1U + (many % 2U);
        for (uint32_t time = 0; time < times && written + bytes <= sizeof(text); time += 1) {
            for (uint32_t byte = 0; byte < bytes; byte += 1) {
                text[written + byte] = (uint8_t)snippet[byte];
            }
            written += bytes;
        }
    }
    // As several cursors do it, with some letters more.
    blk_edit edits[MODEL_EDITS_MAX] = {{.start = start, .end = end, .text = text}};
    uint32_t count = 1;
    const uint32_t others = source_take(from, 16);
    for (; others < MODEL_EDITS_MAX && count <= others; count += 1) {
        const char *snippet = model_snippets[source_take(from, snippets)];
        uint32_t next = end + source_place(from, size - end + 1U);
        while (!bk_reader_is_place(&reader, next)) next += 1U;
        edits[count] = (blk_edit){.start = next,
            .end = next,
            .text = (const uint8_t *)snippet,
            .text_bytes = strlen(snippet)};
        end = next;
    }
    if (size + written + (count * MODEL_SNIPPET_BYTES) > MODEL_TEXT_MAX) {
        written = 0;
        count = 1;
    }
    edits[0].text_bytes = written;
    const bk_edit_batch batch = {.edits = edits, .count = count, .forgets = true};
    bk_answer answer;
    TEST_CHECK(bk_document_edit(self->document, &batch, &answer) == BK_OK);
}

// A command over many lines, as an indent.
static void model_lines_edit(model *self, source *from) {
    blk_edit edits[MODEL_LINE_EDITS_MAX];
    test_random random = {.state = 1U + source_take(from, 65536U)};
    const uint32_t count = line_edits(self->document, &random, edits, MODEL_LINE_EDITS_MAX);
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
    if (size + (count * MODEL_SNIPPET_BYTES) > MODEL_TEXT_MAX) return;
    const bk_edit_batch batch = {.edits = edits, .count = count, .forgets = true};
    bk_answer answer;
    // Of more than `edits_max` there may not be room.
    const bk_result result = bk_document_edit(self->document, &batch, &answer);
    TEST_CHECK(result == BK_OK || result == BK_LIMIT_REACHED);
}

static void model_told(model *self, source *from) {
    if (self->tokens.source != BK_TOKENS_GIVEN) return;
    model_given(self);
    const uint32_t first = source_place(from, self->tokens.lines_count);
    uint32_t end = first + source_take(from, 4);
    if (end > self->tokens.lines_count) end = self->tokens.lines_count;
    bk_bracket_pairs_given(&self->pairs, (bk_stretch){.start = first, .end = end});
}

// The tree has the brackets of the lines that are known, and nothing else.
static void model_check_items(const model *self) {
    const bk_bracket_tree *tree = &self->pairs.tree;
    uint32_t index = 0;
    bk_bracket_path path = bk_bracket_tree_seek(tree, 1);
    while (!bk_bracket_path_is_end(tree, &path)) {
        const uint32_t item =
            bk_bracket_path_leaf(tree, &path)->of.leaf.items[path.at[tree->levels - 1U]];
        const uint32_t start = path.before + bk_bracket_item_gap(item) - 1U;
        bk_bracket_path_next(tree, &path);
        if (bk_bracket_item_kind(item) == BK_BRACKET_NONE) continue;
        TEST_CHECK(index < self->count);
        TEST_CHECK(self->list[index].at.start == start);
        TEST_CHECK(self->list[index].at.kind == bk_bracket_item_kind(item));
        index += 1;
    }
    TEST_CHECK(index == self->count);
}

static uint32_t model_mix(uint32_t hash, uint32_t value) {
    return (hash ^ value) * 16777619U;
}

// With the same version, there are the same brackets with the same pairs, wherever they are.
static void model_check_version(model *self) {
    uint32_t hash = model_mix(2166136261U, self->count);
    hash = model_mix(hash, bk_bracket_pairs_is_complete(&self->pairs) ? 1U : 0U);
    for (uint32_t index = 0; index < self->count; index += 1) {
        const model_bracket *own = &self->list[index];
        hash = model_mix(hash, own->at.kind);
        hash = model_mix(hash, own->other);
        hash = model_mix(hash, own->is_close ? 1U : 0U);
    }
    const uint64_t version = self->pairs.version;
    if (self->has_version && version == self->version) TEST_CHECK(hash == self->version_hash);
    self->version = version;
    self->version_hash = hash;
    self->has_version = true;
}

// Everything is known: each question has the answer of the model.
static void model_check(model *self, source *from) {
    if (self->tokens.version != self->document->version) model_told(self, from);
    uint32_t lines = UINT32_MAX;
    if (self->tokens.source == BK_TOKENS_COLOURS) {
        TEST_CHECK(bk_colours_run(&self->colours, &lines));
        bk_colours_open(&self->again, self->document, self->language);
    }
    lines = UINT32_MAX;
    const bool is_complete = bk_bracket_pairs_run(&self->pairs, &lines);
    TEST_CHECK(is_complete || self->pairs.is_full);
    model_read(self);
    model_scan(self, self->pairs.lines_known);
    model_parse(self);
    bk_bracket_pairs_ready(&self->pairs);
    model_check_items(self);
    model_check_version(self);
    if (!is_complete) return;
    for (uint32_t question = 0; question < 3U; question += 1) {
        const uint32_t start = source_place(from, self->size + 1U);
        const uint32_t wide = source_take(from, 4);
        uint32_t end = start +
                       (wide == 0 ? source_place(from, 3000) : source_take(from, 30) * wide);
        if (end > self->size) end = self->size;
        if (source_take(from, 6) == 0) end = start;
        const bk_bracket_range range = {.start = start, .end = end};
        model_check_marks(self, range, question != 1U);
        model_check_pairs(self, range);
        model_check_place(self, start);
        if (question == 0) model_check_guides(self, from, start);
        if (self->count == 0) continue;
        // And beside some bracket.
        const model_bracket *near = &self->list[source_place(from, self->count)];
        model_check_place(self, near->at.start);
        model_check_place(self, near->at.end);
        model_check_marks(
            self, (bk_bracket_range){.start = near->at.end, .end = near->at.end}, true);
    }
}

// How many lines are not read yet: the ones after the known ones, and the ones that wait.
static uint32_t model_left(const model *self) {
    const bk_bracket_pairs *pairs = &self->pairs;
    const uint64_t version = self->document->version;
    const bool is_told = self->tokens.source != BK_TOKENS_GIVEN || self->tokens.version == version;
    const bool is_partly = !is_told && pairs->version_read == version;
    const uint32_t end = is_partly ? pairs->lines_unread : pairs->lines;
    uint32_t left = is_told ? pairs->lines - pairs->lines_known : 0;
    for (uint32_t index = 0; index < bk_stretches_count(&pairs->pending); index += 1) {
        const bk_stretch one = bk_stretches_at(&pairs->pending, index);
        if (one.start < end) left += (one.end < end ? one.end : end) - one.start;
    }
    return left;
}

// No call reads more lines than it was told, whatever waits. If the colours went on, they took out
// the lines that did not change too.
static void model_run_some(model *self, uint32_t told) {
    const uint32_t before = model_left(self);
    const uint32_t coloured = self->colours.known;
    uint32_t lines = told;
    const bool is_complete = bk_bracket_pairs_run(&self->pairs, &lines);
    const uint32_t after = model_left(self);
    TEST_CHECK(lines <= told);
    if (is_complete) TEST_CHECK(after == 0);
    if (self->language == BK_INDEX_NONE || self->colours.known != coloured) return;
    TEST_CHECK(before <= after || before - after <= told);
}

void bracket_model_run(const uint8_t *bytes, uint32_t count) {
    static model self;
    source from = {.bytes = bytes, .count = count};
    model_open(&self, &from);
    while (from.at < from.count) {
        const uint32_t action = source_take(&from, 10);
        if (action < 4U) model_edit(&self, &from);
        if (action == 4U) model_lines_edit(&self, &from);
        if (action == 5U) {
            bk_answer answer;
            const bk_result result = bk_document_undo(self.document, &answer);
            TEST_CHECK(result == BK_OK || result == BK_NOTHING_TO_DO);
        }
        if (action == 6U) {
            model_run_some(&self, source_take(&from, 40));
            uint32_t lines = source_take(&from, 40);
            (void)bk_colours_run(&self.colours, &lines);
        }
        if (action == 7U) {
            bk_bracket_pairs_ready(&self.pairs);
            bk_bracket_pairs_tab_size(&self.pairs, 1U + source_take(&from, 8));
        }
        // The next question reads all that waits, so what the app calls comes before it: with old
        // tokens, and with the ones of now.
        if (action == 4U) model_run_some(&self, source_take(&from, 40));
        if (action != 7U) model_told(&self, &from);
        if (action == 4U) model_run_some(&self, source_take(&from, 40));
        model_check_typing(&self, source_place(&from, UINT32_MAX), source_take(&from, 256));
        if (action >= 8U) model_check(&self, &from);
    }
    model_check(&self, &from);
    model_close(&self);
}

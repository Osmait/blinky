// The steps about models: their text, how its lines end, their languages and their tokens.
#include "parity/cursor_play.h"

#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "base/utf8.h"
#include "blinky.h"
#include "edit/closing.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/occurrences.h"
#include "edit/reveals.h"
#include "edit/tokens.h"
#include "json.h"
#include "parity/grammar_record.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/end_of_line.h"
#include "text/marks.h"
#include "text/reader.h"
#include "text/room.h"
#include "view/projection.h"
#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void play_grammars_load(const char *path) {
    static char line[RECORD_BYTES_MAX];
    FILE *file = fopen(path, "r");
    TEST_CHECK(file != NULL);
    while (fgets(line, sizeof(line), file) != NULL) {
        json record = {.text = line,
            .text_bytes = (uint32_t)strlen(line),
            .nodes = play_nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        TEST_CHECK(play_grammars_count < GRAMMAR_RECORDS);
        grammar_record_read(&record, 0, play_grammars_count, &play_grammars[play_grammars_count]);
        char *name = play_grammar_names[play_grammars_count];
        const uint32_t size = json_text(&record, json_member(&record, 0, "name"), name, 63);
        TEST_CHECK(size < 63U);
        name[size] = '\0';
        play_grammars_count += 1;
    }
    TEST_CHECK(fclose(file) == 0);
}

void play_languages_open(const json *record, uint32_t steps) {
    const blk_grammar *registered[GRAMMAR_RECORDS];
    uint32_t count = 0;
    items each = play_items_of(record, steps);
    for (uint32_t step = play_items_next(record, &each); step != JSON_NONE;
        step = play_items_next(record, &each)) {
        if (!json_is_text(record, play_at(record, step, 0), "language")) continue;
        const int64_t index = play_number(record, play_at(record, step, 1));
        TEST_CHECK(index >= 0 && index < (int64_t)play_grammars_count);
        TEST_CHECK(count < GRAMMAR_RECORDS);
        registered[count] = &play_grammars[index];
        count += 1;
    }
    playing.languages = NULL;
    if (count == 0) return;
    playing.languages_memory = (app_memory){.allocations = 0};
    const blk_allocator allocator = play_replay_allocator(&playing.languages_memory);
    TEST_CHECK(bk_languages_create(&allocator, registered, count, &playing.languages) == BK_OK);
}

void play_languages_close(void) {
    if (playing.languages != NULL) bk_languages_destroy(playing.languages);
    playing.languages = NULL;
}

static uint32_t language_named(const json *record, uint32_t node) {
    static char name[256];
    if (playing.languages == NULL || play_is_null(record, node)) return BK_INDEX_NONE;
    const uint32_t size = json_text(record, node, name, sizeof(name));
    TEST_CHECK(size < sizeof(name));
    return bk_languages_find(
        playing.languages, (bk_name){.text = (const uint8_t *)name, .size = size});
}

void play_language_is_step(const json *record, uint32_t step) {
    char name[8];
    play_name_read(record, play_at(record, step, 1), name);
    const model *of = play_model_named(name);
    TEST_CHECK(of != NULL);
    if (language_named(record, play_at(record, step, 2)) != of->language) play_fail("language");
}

// The text of a model must be what Monaco's events made of it.
static void text_show(const char *name, const uint8_t *text, uint32_t size) {
    (void)fprintf(stderr, "    %s [", name);
    for (uint32_t play_at = 0; play_at < size; play_at += 1) {
        if (text[play_at] == '\n') {
            (void)fprintf(stderr, "\\n");
        } else if (text[play_at] == '\t') {
            (void)fprintf(stderr, "\\t");
        } else {
            (void)fputc(text[play_at], stderr);
        }
    }
    (void)fprintf(stderr, "]\n");
}

static uint8_t seen[TEXT_BYTES_MAX]; // Of the last model that was looked at.

static uint64_t seen_bytes;

// Whether the text is the one that the test said last.
static bool text_is(const model *of) {
    const bk_reader reader = bk_document_reader(of->document);
    seen_bytes = bk_reader_copy(&reader, (bk_byte){0}, seen, TEXT_BYTES_MAX);
    return seen_bytes == of->expected_bytes && memcmp(seen, of->expected, (size_t)seen_bytes) == 0;
}

void play_text_check(const model *of) {
    if (!text_is(of)) {
        const bool is_first = !playing.has_failed;
        play_fail("the text");
        // To look at a failure: both texts.
        if (is_first && getenv("BLINKY_REPLAY_SHOW") != NULL) {
            (void)fflush(stdout);
            text_show("want", (const uint8_t *)of->expected, of->expected_bytes);
            text_show("have", seen, (uint32_t)seen_bytes);
        }
    }
}

void play_text_step(const json *record, uint32_t step) {
    char name[8];
    play_name_read(record, play_at(record, step, 1), name);
    model *of = play_model_named(name);
    TEST_CHECK(of != NULL);
    const uint32_t start = (uint32_t)play_number(record, play_at(record, step, 2));
    const uint32_t removed = (uint32_t)play_number(record, play_at(record, step, 3));
    static char added[TEXT_BYTES_MAX];
    const uint32_t added_bytes = json_text(record, play_at(record, step, 4), added, TEXT_BYTES_MAX);
    TEST_CHECK(start + removed <= of->expected_bytes);
    TEST_CHECK(of->expected_bytes - removed + added_bytes < TEXT_BYTES_MAX);
    (void)memmove(of->expected + start + added_bytes, of->expected + start + removed,
        of->expected_bytes - start - removed);
    (void)memcpy(of->expected + start, added, added_bytes);
    of->expected_bytes = of->expected_bytes - removed + added_bytes;
    if (of->is_new) {
        TEST_CHECK(bk_document_destroy(of->document) == BK_OK);
        of->document = play_document_make(of->expected, of->expected_bytes, &of->memory);
        return;
    }
    play_text_check(of);
}

void play_indentation_step(const json *record, uint32_t step) {
    char name[8];
    play_name_read(record, play_at(record, step, 1), name);
    model *of = play_model_named(name);
    TEST_CHECK(of != NULL);
    of->tab_size = (uint32_t)play_number(record, play_at(record, step, 2));
    of->indent_size = (uint32_t)play_number(record, play_at(record, step, 3));
    of->is_inserting_spaces = record->nodes[play_at(record, step, 4)].kind == JSON_TRUE;
    for (uint32_t index = 0; index < EDITORS_MAX; index += 1) {
        editor_slot *slot = &playing.editors[index];
        if (slot->model != of) continue;
        slot->editor.settings.tab_size = of->tab_size;
        slot->editor.settings.indent_size = of->indent_size;
        slot->editor.settings.is_inserting_spaces = of->is_inserting_spaces;
    }
}

void play_model_step(const json *record, uint32_t step) {
    model *opened = play_model_named("");
    TEST_CHECK(opened != NULL);
    play_name_read(record, play_at(record, step, 1), opened->name);
    opened->document = play_document_make("", 0, &opened->memory);
    opened->expected_bytes = 0;
    opened->is_new = true;
    opened->tab_size = 4;
    opened->indent_size = 4;
    opened->is_inserting_spaces = true;
    opened->language = language_named(record, play_at(record, step, 3));
    opened->has_tokens = false;
    opened->tokens_lines = JSON_NONE;
    opened->has_complete_now = false;
    opened->read_count = 0;
    opened->inserted_count = 0;
    const uint32_t options = json_item(record, step, 4);
    const uint32_t trimming = play_is_null(record, options)
                                  ? JSON_NONE
                                  : json_member(record, options, "trimAutoWhitespace");
    opened->is_trimming = trimming == JSON_NONE || record->nodes[trimming].kind == JSON_TRUE;
}

void play_set_step(const json *record, uint32_t step) {
    static char text[TEXT_BYTES_MAX];
    char name[8];
    play_name_read(record, play_at(record, step, 1), name);
    model *of = play_model_named(name);
    TEST_CHECK(of != NULL);
    const uint32_t size = json_text(record, play_at(record, step, 2), text, TEXT_BYTES_MAX);
    TEST_CHECK(size <= TEXT_BYTES_MAX);
    bk_document *old = of->document;
    of->document = play_document_make(text, size, &of->memory);
    for (uint32_t index = 0; index < EDITORS_MAX; index += 1) {
        editor_slot *slot = &playing.editors[index];
        if (slot->name[0] == '\0' || slot->model != of) continue;
        const bk_editor_settings settings = slot->editor.settings;
        const bool has_focus = slot->editor.has_focus;
        const bool has_text_focus = slot->editor.has_text_focus;
        // Find keeps what it has; the session of occurrences ends, as the selections change.
        static char found[TEXT_BYTES_MAX];
        const bk_find find = slot->editor.find;
        if (find.text_bytes > 0) memcpy(found, find.text, find.text_bytes);
        bk_memory_allow(slot->memory, slot->memory_bytes);
        play_block_give(slot->memory, slot->memory_bytes);
        play_editor_open(slot, of, &settings);
        bk_editor_focus(&slot->editor, has_focus);
        bk_editor_text_focus(&slot->editor, has_text_focus);
        const bk_find_change change = {.fields = BK_FIND_ALL,
            .text = {.text = (const uint8_t *)found, .size = find.text_bytes},
            .is_revealed = find.is_revealed,
            .is_regex = find.is_regex,
            .is_whole_word = find.is_whole_word,
            .is_matching_case = find.is_matching_case};
        TEST_CHECK(bk_editor_find(&slot->editor, &change) == BK_OK);
    }
    TEST_CHECK(bk_document_destroy(old) == BK_OK);
}

void play_newline_step(const json *record, uint32_t step) {
    char name[8];
    play_name_read(record, play_at(record, step, 1), name);
    model *of = play_model_named(name);
    TEST_CHECK(of != NULL);
    const bool is_pair = record->nodes[play_at(record, step, 2)].kind == JSON_TRUE;
    if (record->nodes[play_at(record, step, 3)].kind != JSON_TRUE) {
        end_of_line_set(of->document, is_pair);
        return;
    }
    bk_answer answer;
    const bool continues = bk_document_group_is_open(of->document);
    TEST_CHECK(bk_document_newline_set(of->document, is_pair, continues, &answer) == BK_OK);
}

void play_newline_is_step(const json *record, uint32_t step) {
    char name[8];
    play_name_read(record, play_at(record, step, 1), name);
    model *of = play_model_named(name);
    TEST_CHECK(of != NULL);
    const bool is_pair = record->nodes[play_at(record, step, 2)].kind == JSON_TRUE;
    if (of->is_new) {
        end_of_line_set(of->document, is_pair);
    } else if (of->document->newline_is_pair != is_pair) {
        play_fail("how lines end");
    }
}

void play_model_undo_step(const json *record, uint32_t step, bool is_redo) {
    playing.did = is_redo ? BK_DO_REDO : BK_DO_UNDO;
    char name[8];
    play_name_read(record, play_at(record, step, 1), name);
    model *of = play_model_named(name);
    TEST_CHECK(of != NULL);
    bk_answer answer;
    const bk_result result = is_redo ? bk_document_redo(of->document, &answer)
                                     : bk_document_undo(of->document, &answer);
    TEST_CHECK(result == BK_OK || result == BK_NOTHING_TO_DO);
    // The editors of Monaco hear of each change when it happens.
    for (uint32_t index = 0; index < EDITORS_MAX; index += 1) {
        editor_slot *slot = &playing.editors[index];
        if (slot->memory == NULL || slot->model != of) continue;
        const uint32_t inside = slot->editor.snippets.inside_count;
        bk_editor_follow(&slot->editor);
        if (!is_redo) play_put_back_look(&slot->editor, inside);
        if (slot->editor.is_restored) slot->shown.what = BK_REVEAL_CURSORS;
        slot->editor.is_restored = false;
        // Monaco does nothing when the whole group leaves the text as it is (`DIVERGENCES.md`).
        if (result != BK_OK || !text_is(of)) continue;
        slot->shown.what = BK_REVEAL_NOTHING;
        slot->cursors = JSON_NONE;
    }
}

// One that the test did not register is the null language of Monaco.
static uint32_t language_inside(const json *record, uint32_t node) {
    const uint32_t language = language_named(record, node);
    if (language != BK_INDEX_NONE || playing.languages == NULL) return language;
    return play_is_null(record, node) ? BK_INDEX_NONE : BLK_LANGUAGE_UNKNOWN;
}

// The tokens of one line, at `first`. Answers how many.
static uint32_t tokens_line_read(
    const json *record, model *of, uint32_t line, uint32_t list, uint32_t first) {
    uint32_t count = first;
    items tokens = play_items_of(record, list);
    for (uint32_t token = play_items_next(record, &tokens); token != JSON_NONE;
        token = play_items_next(record, &tokens)) {
        TEST_CHECK(count < TOKENS_MAX);
        const int64_t units = play_number(record, play_at(record, token, 0));
        const int64_t kind = play_number(record, play_at(record, token, 1));
        TEST_CHECK(kind >= 0 && kind <= (int64_t)BK_CODE_REGEX);
        of->tokens[count] = (bk_token){
            .start = play_spot_in(of->document, (int64_t)line + 1, units + 1).column,
            .language = language_inside(record, play_at(record, token, 2)),
            .kind = (uint32_t)kind,
            .has_brackets = record->nodes[play_at(record, token, 3)].kind == JSON_TRUE,
        };
        count += 1;
    }
    return count - first;
}

void play_tokens_build(const json *record, model *of) {
    uint32_t count = 0;
    uint32_t line = 0;
    items lines = play_items_of(record, of->tokens_lines);
    for (uint32_t list = play_items_next(record, &lines); list != JSON_NONE;
        list = play_items_next(record, &lines)) {
        TEST_CHECK(line < TOKEN_LINES_MAX);
        uint32_t chosen = list;
        for (uint32_t index = 0; index < of->read_count; index += 1) {
            if (of->read_lines[index] == line) chosen = of->read_nodes[index];
        }
        of->line_first[line] = count;
        // A line that is too far to colour has no tokens: they are not ready.
        if (chosen != JSON_NONE) count += tokens_line_read(record, of, line, chosen, count);
        line += 1;
    }
    of->line_first[line] = count;
    of->lines_count = line;
}

void play_tokens_step(const json *record, uint32_t step) {
    char name[8];
    play_name_read(record, play_at(record, step, 1), name);
    model *of = play_model_named(name);
    TEST_CHECK(of != NULL);
    of->tokens_lines = play_at(record, step, 2);
    of->is_complete = record->nodes[play_at(record, step, 3)].kind == JSON_TRUE;
    of->has_tokens = true;
    play_tokens_build(record, of);
}

void play_complete_step(const json *record, uint32_t step) {
    char name[8];
    play_name_read(record, play_at(record, step, 1), name);
    model *of = play_model_named(name);
    TEST_CHECK(of != NULL && of->has_tokens);
    of->is_complete_now = record->nodes[play_at(record, step, 2)].kind == JSON_TRUE;
    of->has_complete_now = true;
}

void play_line_tokens_step(const json *record, uint32_t step) {
    char name[8];
    play_name_read(record, play_at(record, step, 1), name);
    model *of = play_model_named(name);
    TEST_CHECK(of != NULL && of->has_tokens);
    TEST_CHECK(of->read_count < READ_MAX);
    const int64_t line = play_number(record, play_at(record, step, 2));
    TEST_CHECK(line >= 1 && line <= (int64_t)of->lines_count);
    of->read_lines[of->read_count] = (uint32_t)(line - 1);
    of->read_nodes[of->read_count] = play_at(record, step, 3);
    of->read_count += 1;
    play_tokens_build(record, of);
}

void play_far_step(const json *record, uint32_t step) {
    char name[8];
    play_name_read(record, play_at(record, step, 1), name);
    model *of = play_model_named(name);
    TEST_CHECK(of != NULL && of->has_tokens);
    TEST_CHECK(of->read_count < READ_MAX);
    const int64_t line = play_number(record, play_at(record, step, 2));
    TEST_CHECK(line >= 1 && line <= (int64_t)of->lines_count);
    of->read_lines[of->read_count] = (uint32_t)(line - 1);
    of->read_nodes[of->read_count] = JSON_NONE;
    of->read_count += 1;
    playing.is_far = true;
    play_tokens_build(record, of);
}

void play_inserted_step(const json *record, uint32_t step) {
    static char letter[8];
    char name[8];
    play_name_read(record, play_at(record, step, 1), name);
    model *of = play_model_named(name);
    TEST_CHECK(of != NULL);
    TEST_CHECK(of->inserted_count < INSERTED_MAX);
    const uint32_t size = json_text(record, play_at(record, step, 4), letter, sizeof(letter));
    TEST_CHECK(size > 0 && size < sizeof(letter));
    const bk_spot spot = play_spot_in(of->document, play_number(record, play_at(record, step, 2)),
        play_number(record, play_at(record, step, 3)));
    const int64_t kind = play_number(record, play_at(record, step, 5));
    TEST_CHECK(kind >= 0 && kind <= (int64_t)BK_CODE_REGEX);
    of->inserted[of->inserted_count] = (bk_tokens_inserted){
        .line = spot.line.at,
        .column = spot.column,
        .letter = bk_utf8_point((const uint8_t *)letter),
        .kind = (uint32_t)kind,
    };
    of->inserted_count += 1;
}

void play_tokens_give(void) {
    for (uint32_t index = 0; index < EDITORS_MAX; index += 1) {
        editor_slot *slot = &playing.editors[index];
        if (slot->name[0] == '\0') continue;
        const model *of = slot->model;
        if (!of->has_tokens) {
            slot->editor.tokens = (bk_tokens){.source = BK_TOKENS_NONE};
            continue;
        }
        slot->editor.tokens = (bk_tokens){
            .source = BK_TOKENS_GIVEN,
            .version = of->document->version,
            .tokens = of->tokens,
            .line_first = of->line_first,
            .lines_count = of->lines_count,
            .inserted = of->inserted,
            .inserted_count = of->inserted_count,
            .is_complete = of->has_complete_now ? of->is_complete_now : of->is_complete,
        };
    }
}

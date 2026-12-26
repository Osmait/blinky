// What the keyboard typed and was refused is as if nobody had typed it, for all that looks at an
// editor. Only with `blinky.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define TEXT_MAX 24U

typedef struct refused_world {
    app_memory memory;
    blk_document *document;
    blk_editor *editor;
    blk_picks *picks;
    blk_completion *completion;
    blk_signatures *signatures;
    blk_formatting *formatting;
} refused_world;

// What an app sees of all of them.
typedef struct refused_seen {
    blk_completion_state completion;
    blk_signatures_state signatures;
    blk_formatting_state formatting;
    char text[TEXT_MAX + 1U];
} refused_seen;

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static void services_open(refused_world *self) {
    const blk_allocator allocator = app_allocator(&self->memory);
    const blk_picks_options picks = {
        .size = sizeof(picks), .selection = BLK_PICKS_RECENT, .allocator = allocator};
    TEST_CHECK(blk_picks_create(&picks, &self->picks) == BLK_OK);
    const blk_completion_options completion = {.size = sizeof(completion),
        .items_max = 100,
        .allocator = allocator,
        .editor = self->editor,
        .picks = self->picks};
    TEST_CHECK(blk_completion_create(&completion, &self->completion) == BLK_OK);
    const blk_piece letters = piece(";é");
    TEST_CHECK(blk_completion_sources_set(self->completion, &letters, 1) == BLK_OK);
    const blk_signatures_options signatures = {.size = sizeof(signatures),
        .flags = BLK_SIGNATURES_AUTOMATIC,
        .allocator = allocator,
        .editor = self->editor};
    TEST_CHECK(blk_signatures_create(&signatures, &self->signatures) == BLK_OK);
    TEST_CHECK(blk_signatures_letters_set(self->signatures, letters, piece("")) == BLK_OK);
    const blk_formatting_options formatting = {.size = sizeof(formatting),
        .flags = BLK_FORMATTING_ON_TYPE,
        .allocator = allocator,
        .editor = self->editor};
    TEST_CHECK(blk_formatting_create(&formatting, &self->formatting) == BLK_OK);
    TEST_CHECK(blk_formatting_letters_set(self->formatting, letters) == BLK_OK);
}

static void refused_open(refused_world *self, const char *text, uint64_t room, uint32_t flags) {
    *self = (refused_world){.memory = {.allocations = 0}};
    const blk_document_options document = {.size = sizeof(document),
        .allocator = app_allocator(&self->memory),
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text),
        .text_bytes_max = strlen(text) + room};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    const blk_editor_settings settings = {.size = sizeof(settings), .flags = flags};
    const blk_editor_options editor = {.size = sizeof(editor),
        .allocator = app_allocator(&self->memory),
        .document = self->document,
        .settings = &settings};
    TEST_CHECK(blk_editor_create(&editor, &self->editor) == BLK_OK);
    services_open(self);
    blk_editor_focus_set(self->editor, 1);
}

static void refused_close(refused_world *self) {
    blk_formatting_destroy(self->formatting);
    blk_signatures_destroy(self->signatures);
    blk_completion_destroy(self->completion);
    blk_picks_destroy(self->picks);
    blk_editor_destroy(self->editor);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

static void cursor_to(refused_world *self, uint64_t place) {
    const blk_selection one = {.anchor = place, .cursor = place};
    TEST_CHECK(blk_editor_select(self->editor, &one, 1, NULL) == BLK_OK);
}

// How many bytes went in.
static uint64_t type(refused_world *self, blk_piece text, blk_result *result) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = text.text,
        .text_bytes = text.text_bytes};
    blk_editor_answer answer = {.size = sizeof(answer)};
    *result = blk_editor_do(self->editor, &command, &answer);
    return *result == BLK_OK ? text.text_bytes : answer.text_done;
}

static refused_seen seen_of(refused_world *self) {
    refused_seen seen = {.completion = {.size = sizeof(seen.completion)},
        .signatures = {.size = sizeof(seen.signatures)},
        .formatting = {.size = sizeof(seen.formatting)}};
    TEST_CHECK(blk_completion_state_get(self->completion, &seen.completion) == BLK_OK);
    blk_signatures_tick(self->signatures);
    TEST_CHECK(blk_signatures_state_get(self->signatures, &seen.signatures) == BLK_OK);
    TEST_CHECK(blk_formatting_state_get(self->formatting, &seen.formatting) == BLK_OK);
    uint64_t size = 0;
    const blk_text *text = blk_document_text(self->document);
    TEST_CHECK(blk_text_read(text, 0, (uint8_t *)seen.text, TEXT_MAX, &size) == BLK_OK);
    TEST_CHECK(size < TEXT_MAX);
    return seen;
}

static void seen_is(const refused_seen *one, const refused_seen *other) {
    TEST_CHECK(strcmp(one->text, other->text) == 0);
    TEST_CHECK(one->completion.request == other->completion.request);
    TEST_CHECK(one->completion.cause == other->completion.cause);
    TEST_CHECK(one->completion.letter == other->completion.letter);
    TEST_CHECK(one->signatures.request == other->signatures.request);
    TEST_CHECK(one->signatures.cause == other->signatures.cause);
    TEST_CHECK(one->signatures.letter == other->signatures.letter);
    TEST_CHECK(one->formatting.request == other->formatting.request);
    TEST_CHECK(one->formatting.cause == other->formatting.cause);
    TEST_CHECK(one->formatting.letter == other->formatting.letter);
    TEST_CHECK(one->formatting.start == other->formatting.start);
    TEST_CHECK(one->formatting.end == other->formatting.end);
}

// Nothing goes in, and what was asked by hand stays.
static void when_it_is_read_only(void) {
    static refused_world self;
    refused_open(&self, "abc", 100, BLK_SETTING_READ_ONLY);
    cursor_to(&self, 2);
    TEST_CHECK(blk_formatting_ask(self.formatting, NULL) == BLK_OK);
    const refused_seen before = seen_of(&self);
    TEST_CHECK(before.formatting.request == 1);
    blk_result result = BLK_OK;
    TEST_CHECK(type(&self, piece(";"), &result) == 0);
    TEST_CHECK(result == BLK_NOTHING_TO_DO);
    const refused_seen after = seen_of(&self);
    seen_is(&before, &after);
    refused_close(&self);
}

static refused_seen type_with_room(const char *text, uint64_t room, uint64_t done) {
    static refused_world self;
    refused_open(&self, "abc", room, 0);
    cursor_to(&self, 2);
    blk_result result = BLK_OK;
    TEST_CHECK(type(&self, piece(text), &result) == done);
    TEST_CHECK(result == BLK_LIMIT_REACHED);
    const refused_seen seen = seen_of(&self);
    refused_close(&self);
    return seen;
}

// Only the letters that went in ask.
static void when_the_rest_does_not_fit(void) {
    const refused_seen without = type_with_room("a;", 1, 1);
    TEST_CHECK(strcmp(without.text, "abac") == 0);
    TEST_CHECK(without.formatting.request == 0);
    TEST_CHECK(without.signatures.request == 0);
    TEST_CHECK(without.completion.letter == 0);
    const refused_seen with = type_with_room("éa", 2, 2);
    TEST_CHECK(strcmp(with.text, "abéc") == 0);
    TEST_CHECK(with.formatting.letter == 0xE9U && with.formatting.start == 4);
    TEST_CHECK(with.signatures.letter == 0xE9U && with.signatures.unit == 3);
    TEST_CHECK(with.completion.letter == 0xE9U);
}

// The letter that closes a pair and is there already does not go in, but it is typed.
static void when_it_goes_over_a_letter(void) {
    static refused_world self;
    refused_open(&self, "a;", 100, 0);
    const blk_range pair = {.start = 0, .end = 2};
    cursor_to(&self, 1);
    TEST_CHECK(blk_editor_pair_closed(self.editor, 1, pair) == BLK_OK);
    blk_result result = BLK_OK;
    (void)type(&self, piece(";"), &result);
    TEST_CHECK(result == BLK_OK);
    const refused_seen seen = seen_of(&self);
    TEST_CHECK(seen.formatting.letter == ';');
    TEST_CHECK(seen.signatures.letter == ';');
    refused_close(&self);
}

// The same letters and the same room, once with all of the text and once with what went in.
static void as_if_nobody_typed_it(void) {
    static const char *const letters[] = {"a", ";", "é", " ", "\n", "b"};
    uint32_t refused = 0;
    for (uint64_t seed = 1; seed <= 300; seed += 1) {
        test_random random = {.state = seed};
        char text[TEXT_MAX] = {0};
        const uint32_t count = 1U + test_random_next(&random) % 4U;
        for (uint32_t index = 0; index < count; index += 1) {
            test_text_add(text, sizeof(text), letters[test_random_next(&random) % 6U]);
        }
        const uint64_t room = test_random_next(&random) % 7U;
        const uint32_t flags = test_random_next(&random) % 8U == 0 ? BLK_SETTING_READ_ONLY : 0;
        const bool is_asked = test_random_next(&random) % 2U == 0;
        refused_seen seen[2];
        blk_piece typed = piece(text);
        for (uint32_t run = 0; run < 2; run += 1) {
            static refused_world self;
            refused_open(&self, "ab c", room, flags);
            cursor_to(&self, 2);
            if (is_asked) TEST_CHECK(blk_formatting_ask(self.formatting, NULL) == BLK_OK);
            blk_result result = BLK_OK;
            if (typed.text_bytes > 0) typed.text_bytes = type(&self, typed, &result);
            TEST_CHECK(run == 0 || result == BLK_OK);
            if (result != BLK_OK) refused += 1;
            seen[run] = seen_of(&self);
            refused_close(&self);
        }
        seen_is(&seen[0], &seen[1]);
    }
    TEST_CHECK(refused > 100);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(when_it_is_read_only),
        TEST_CASE(when_the_rest_does_not_fit),
        TEST_CASE(when_it_goes_over_a_letter),
        TEST_CASE(as_if_nobody_typed_it),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

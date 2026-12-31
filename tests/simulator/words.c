// What a step takes from its numbers: a place, a text, a window.
#include "simulator/simulator.h"

#include "blinky.h"
#include "odd.h"
#include "test.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define LONG_BYTES_MAX 8192U

uint32_t sim_choose(sim *self, uint32_t count) {
    TEST_CHECK(count > 0);
    // A number that has ended is zero for ever, and the rest would be the first one of everything.
    if (self->choices_left < count) sim_choices_refill(self);
    const uint32_t chosen = (uint32_t)(self->choices % count);
    self->choices /= count;
    self->choices_left /= count;
    return chosen;
}

void sim_choices_set(sim *self, uint64_t choices, uint64_t choices_max) {
    TEST_CHECK(choices <= choices_max);
    self->choices = choices;
    self->choices_first = choices;
    self->choices_left = choices_max;
    self->refills = 0;
    self->texts_bytes = 0;
    self->given_count = 0;
}

void sim_choices_refill(sim *self) {
    if (self->choices_first == 0) return;
    self->refills += 1;
    test_random more = {.state = self->choices_first ^ (self->refills * 0xD1B54A32D192ED03U)};
    const uint64_t high = test_random_next(&more);
    self->choices = (high << 32U) | test_random_next(&more);
    self->choices_left = UINT64_MAX;
}

uint32_t sim_number(sim *self) {
    self->numbers += 1;
    return self->numbers;
}

uint64_t sim_place(sim *self, const sim_document *of) {
    const sim_model *model = &of->model;
    uint32_t place = sim_choose(self, model->text_bytes + 1U);
    while (place > 0 && place < model->text_bytes && (model->text[place] & 0xC0U) == 0x80U) {
        place -= 1;
    }
    return place;
}

blk_range sim_range(sim *self, const sim_document *of) {
    const uint32_t kind = sim_choose(self, 4);
    const uint64_t one = sim_place(self, of);
    if (kind == 0) return (blk_range){.start = one, .end = one};
    if (kind == 1) return (blk_range){.start = 0, .end = one};
    const uint64_t other = sim_place(self, of);
    return (blk_range){.start = one < other ? one : other, .end = one < other ? other : one};
}

blk_piece sim_piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

blk_piece sim_word(sim *self) {
    static const char *const words[] = {"a", "foo", "(", ")", "{", "}", "\"", "'", " ", "\t", ".",
        ",", "one", "ab", "\xC3\xA9", "e\xCC\x81", "\xF0\x9F\x98\x80", "\xE4\xBD\xA0", "[", "]",
        "/", "*", "<", ">", "  ", "x", "1", "\x01", "\xD7\x90"};
    return sim_piece(words[sim_choose(self, sizeof(words) / sizeof(words[0]))]);
}

/// Many lines, or a long one. Each one has its own place until the step ends, as an edit has
/// several texts at once.
static blk_piece words_long(sim *self) {
    static const char *const lines[] = {"one (two)\n", "  if (a) {\n", "}\n", "\n",
        "a long line that wraps, with foo and some more words in it ", "\tfoo \"b\" \xC3\xA9\r\n"};
    const uint32_t count = 1U + sim_choose(self, 120);
    const uint32_t first = sim_choose(self, 6);
    const uint32_t step = sim_choose(self, 6);
    char *text = &self->texts[self->texts_bytes];
    const size_t left = sizeof(self->texts) - self->texts_bytes;
    const size_t room = left < LONG_BYTES_MAX ? left : LONG_BYTES_MAX;
    size_t size = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_piece line = sim_piece(lines[(first + (index * step)) % 6U]);
        if (size + line.text_bytes > room) break;
        (void)memcpy(&text[size], line.text, (size_t)line.text_bytes);
        size += (size_t)line.text_bytes;
    }
    self->texts_bytes += (uint32_t)size;
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = size};
}

/// What a call was given is what was printed, whatever was made after it.
static blk_piece words_keep(sim *self, blk_piece text) {
    if (self->given_count == SIM_GIVEN_MAX) return text;
    self->given[self->given_count].text = text;
    self->given[self->given_count].hash = sim_hash(text.text, text.text_bytes);
    self->given_count += 1;
    return text;
}

void sim_words_check(const sim *self) {
    for (uint32_t index = 0; index < self->given_count; index += 1) {
        const blk_piece text = self->given[index].text;
        TEST_CHECK(sim_hash(text.text, text.text_bytes) == self->given[index].hash);
    }
}

blk_piece sim_words_long(sim *self) {
    return words_keep(self, words_long(self));
}

blk_piece sim_words(sim *self) {
    static const char *const words[] = {"\n", "foo\n", "a\nb", "{\n", "}\n", "\n\n\n", "foo(bar)",
        "/* a", "*/", "// b\n", "\r\n", "if (a) {\n  b();\n}\n", "<p>a</p>", "```\n", "\"a\" + 'b'",
        "foo foo foo\n", "\xE2\x80\xA8", "x\ty\n", "", "#region\n", "  foo\n    bar\n", "o\r"};
    const uint32_t kind = sim_choose(self, 16);
    const uint32_t count = sizeof(words) / sizeof(words[0]);
    if (kind == 15) return sim_words_long(self);
    if (kind < 6) return sim_word(self);
    return sim_piece(odd_word(words, count, sim_choose(self, count + odd_texts_count)));
}

sim_document *sim_any_document(sim *self) {
    const uint32_t first = sim_choose(self, SIM_DOCUMENTS_MAX);
    for (uint32_t index = 0; index < SIM_DOCUMENTS_MAX; index += 1) {
        sim_document *of = &self->documents[(first + index) % SIM_DOCUMENTS_MAX];
        if (of->document != NULL) return of;
    }
    TEST_CHECK(self->documents[0].document != NULL);
    return NULL;
}

sim_editor *sim_any_editor(sim *self) {
    const uint32_t first = sim_choose(self, SIM_EDITORS_MAX);
    for (uint32_t index = 0; index < SIM_EDITORS_MAX; index += 1) {
        sim_editor *editor = &self->editors[(first + index) % SIM_EDITORS_MAX];
        if (editor->editor != NULL) return editor;
    }
    return NULL;
}

sim_editor *sim_editor_of(sim *self, uint32_t number) {
    for (uint32_t index = 0; index < SIM_EDITORS_MAX; index += 1) {
        sim_editor *editor = &self->editors[index];
        if (editor->editor != NULL && editor->number == number) return editor;
    }
    return NULL;
}

sim_document *sim_document_of(sim *self, uint32_t number) {
    for (uint32_t index = 0; index < SIM_DOCUMENTS_MAX; index += 1) {
        sim_document *of = &self->documents[index];
        if (of->document != NULL && of->number == number) return of;
    }
    return NULL;
}

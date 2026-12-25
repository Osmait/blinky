#include "together/letters_model.h"

#include "test.h"
#include "together/wire.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static uint32_t model_person(letters_model *model, uint64_t number) {
    uint32_t person = 0;
    while (person < model->people && model->numbers[person] != number) person += 1;
    if (person < model->people) return person;
    TEST_CHECK(person < MODEL_PEOPLE_MAX);
    model->numbers[person] = number;
    model->people += 1;
    return person;
}

static uint32_t model_letter_find(const letters_model *model, uint32_t person, uint32_t count) {
    TEST_CHECK(count < model->counts[person]);
    const model_thing *thing = &model->things[person][count];
    TEST_CHECK(thing->kind == BK_WIRE_WRITE);
    return thing->letter;
}

static bool model_is_equal(const model_thing *a, const model_thing *b) {
    return a->kind == b->kind && a->byte == b->byte && a->starts == b->starts &&
           a->letter == b->letter && a->first == b->first && a->end == b->end;
}

static void model_letter_check(const model_letter *a, const model_letter *b) {
    TEST_CHECK(a->person == b->person && a->count == b->count);
    TEST_CHECK(a->key == b->key && a->before == b->before);
}

// The next thing of a person, or one that is known.
static void model_add(letters_model *model, uint32_t person, uint32_t count, model_thing thing,
    const model_letter *letter) {
    const bool is_known = count < model->counts[person];
    TEST_CHECK(count <= model->counts[person]);
    TEST_CHECK(count < MODEL_THINGS_MAX);
    if (letter != NULL && is_known) {
        thing.letter = model->things[person][count].letter;
        model_letter_check(&model->letters[thing.letter], letter);
    } else if (letter != NULL) {
        TEST_CHECK(model->letters_count < MODEL_LETTERS_MAX);
        thing.letter = model->letters_count;
        model->letters[thing.letter] = *letter;
        model->letters_count += 1;
        model->is_sorted = false;
    }
    if (is_known) {
        TEST_CHECK(model_is_equal(&model->things[person][count], &thing));
        return;
    }
    model->things[person][count] = thing;
    model->counts[person] += 1;
}

static void model_write(
    letters_model *model, const bk_wire_edit *edit, uint32_t person, uint32_t other) {
    uint32_t before = UINT32_MAX;
    uint32_t key = edit->key;
    if (edit->other != BK_WIRE_NOBODY) {
        before = model_letter_find(model, other, edit->other_count);
        if (edit->is_after_own) key = model->letters[before].key + 1U;
        TEST_CHECK(key > model->letters[before].key);
    }
    for (uint32_t index = 0; index < edit->size; index += 1) {
        const model_letter letter = {
            .person = person, .count = edit->count + index, .key = key + index, .before = before};
        model_add(model, person, edit->count + index,
            (model_thing){.kind = BK_WIRE_WRITE,
                .byte = edit->text[index],
                .starts = index == 0 && edit->starts},
            &letter);
        before = model->things[person][edit->count + index].letter;
    }
}

void letters_model_learn(letters_model *model, const uint8_t *message, uint32_t size) {
    const bk_wire_head head = bk_wire_head_read(message, size);
    TEST_CHECK(head.kind == BK_WIRE_EDITS);
    bk_wire_reader reader = {.bytes = message, .size = size, .at = head.body_at};
    while (reader.at < size) {
        const bk_wire_edit edit = bk_wire_read_edit(&reader);
        const uint32_t person = model_person(model, bk_wire_person(message, &head, edit.person));
        const uint32_t other = edit.other == BK_WIRE_NOBODY
                                   ? 0
                                   : model_person(
                                         model, bk_wire_person(message, &head, edit.other));
        if (edit.kind == BK_WIRE_WRITE) {
            model_write(model, &edit, person, other);
        } else if (edit.kind == BK_WIRE_DELETE) {
            for (uint32_t index = 0; index < edit.size; index += 1) {
                model_add(model, person, edit.count + index,
                    (model_thing){.kind = BK_WIRE_DELETE,
                        .starts = index == 0 && edit.starts,
                        .letter = model_letter_find(model, other, edit.other_count + index)},
                    NULL);
            }
        } else {
            model_add(model, person, edit.count,
                (model_thing){.kind = (uint8_t)edit.kind,
                    .starts = edit.starts,
                    .first = edit.other_count,
                    .end = edit.other_count + edit.size},
                NULL);
        }
    }
}

model_seen letters_model_seen(const letters_model *model, const uint8_t *message, uint32_t size) {
    model_seen seen = {.counts = {0}};
    const bk_wire_head head = bk_wire_head_read(message, size);
    TEST_CHECK(head.kind == BK_WIRE_SEEN);
    bk_wire_reader reader = {.bytes = message, .size = size, .at = head.body_at};
    for (uint32_t index = 0; index < head.people_count; index += 1) {
        const uint64_t number = bk_wire_person(message, &head, index);
        const uint32_t count = bk_wire_read(&reader);
        uint32_t person = 0;
        while (person < model->people && model->numbers[person] != number) person += 1;
        TEST_CHECK(count == 0 || person < model->people);
        if (count > 0) seen.counts[person] = count;
    }
    return seen;
}

// The least key first, and then the least person. One that goes after another has a larger key, so
// when it comes everything that it goes before of is already there.
static bool model_is_less(const letters_model *model, uint32_t a, uint32_t b) {
    const model_letter *left = &model->letters[a];
    const model_letter *right = &model->letters[b];
    if (left->key != right->key) return left->key < right->key;
    return model->numbers[left->person] < model->numbers[right->person];
}

static void model_sort(letters_model *model) {
    static uint32_t keys[MODEL_LETTERS_MAX];
    if (model->is_sorted) return;
    model->is_sorted = true;
    const uint32_t count = model->letters_count;
    for (uint32_t index = 0; index < count; index += 1) {
        uint32_t at = index;
        while (at > 0 && model_is_less(model, index, keys[at - 1U])) at -= 1;
        memmove(&keys[at + 1U], &keys[at], sizeof(keys[0]) * (index - at));
        keys[at] = index;
    }
    for (uint32_t index = 0; index < count; index += 1) {
        uint32_t at = 0;
        const uint32_t before = model->letters[keys[index]].before;
        if (before != UINT32_MAX) {
            while (model->order[at] != before) {
                at += 1;
                TEST_CHECK(at < index);
            }
            at += 1;
        }
        memmove(&model->order[at + 1U], &model->order[at], sizeof(keys[0]) * (index - at));
        model->order[at] = keys[index];
    }
}

// What a person undid. The last undo or redo of a thing is the one that says.
static void model_offs(const model_thing *things, uint32_t count, bool *is_off) {
    memset(is_off, 0, MODEL_THINGS_MAX);
    for (uint32_t at = 0; at < count; at += 1) {
        if (things[at].kind < BK_WIRE_OFF) continue;
        for (uint32_t thing = things[at].first; thing < things[at].end; thing += 1) {
            is_off[thing] = things[at].kind == BK_WIRE_OFF;
        }
    }
}

static void model_hide_by(
    const letters_model *model, uint32_t person, uint32_t count, uint8_t kind, bool *is_hidden) {
    static bool is_off[MODEL_THINGS_MAX];
    const model_thing *things = model->things[person];
    TEST_CHECK(count <= model->counts[person]);
    model_offs(things, count, is_off);
    for (uint32_t at = 0; at < count; at += 1) {
        if (things[at].kind != kind) continue;
        if (kind == BK_WIRE_WRITE) is_hidden[things[at].letter] = is_off[at];
        if (kind == BK_WIRE_DELETE && !is_off[at]) is_hidden[things[at].letter] = true;
    }
}

static void model_hide(const letters_model *model, const model_seen *seen, bool *is_hidden) {
    memset(is_hidden, 1, MODEL_LETTERS_MAX);
    // First what is written, and then what is deleted.
    for (uint32_t person = 0; person < model->people; person += 1) {
        model_hide_by(model, person, seen->counts[person], BK_WIRE_WRITE, is_hidden);
    }
    for (uint32_t person = 0; person < model->people; person += 1) {
        model_hide_by(model, person, seen->counts[person], BK_WIRE_DELETE, is_hidden);
    }
}

uint32_t letters_model_text(letters_model *model, const model_seen *seen, uint8_t *text) {
    static bool is_hidden[MODEL_LETTERS_MAX];
    model_sort(model);
    model_hide(model, seen, is_hidden);
    uint32_t size = 0;
    for (uint32_t at = 0; at < model->letters_count; at += 1) {
        const model_letter *letter = &model->letters[model->order[at]];
        if (is_hidden[model->order[at]]) continue;
        text[size] = model->things[letter->person][letter->count].byte;
        size += 1;
    }
    return size;
}

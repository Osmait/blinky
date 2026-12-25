// The slow way to join what several people write: one letter in each place of an array. It learns
// what each one did from the messages, and says the text of anybody by how much they have seen.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define MODEL_PEOPLE_MAX 16U
#define MODEL_THINGS_MAX 3000U // Of each person.
#define MODEL_LETTERS_MAX 4000U

// One thing that somebody did.
typedef struct model_thing {
    uint8_t kind; // BK_WIRE_...
    uint8_t byte;
    bool starts;
    uint32_t letter; // The one that is written or deleted.
    uint32_t first;  // Of an undo.
    uint32_t end;
} model_thing;

typedef struct model_letter {
    uint32_t person;
    uint32_t count;
    uint32_t key;
    uint32_t before; // A letter, or UINT32_MAX.
} model_letter;

typedef struct letters_model {
    uint64_t numbers[MODEL_PEOPLE_MAX];
    uint32_t counts[MODEL_PEOPLE_MAX];
    model_thing things[MODEL_PEOPLE_MAX][MODEL_THINGS_MAX];
    model_letter letters[MODEL_LETTERS_MAX];
    uint32_t order[MODEL_LETTERS_MAX]; // All of the letters, as they go in the text.
    uint32_t people;
    uint32_t letters_count;
    bool is_sorted;
} letters_model;

/// What each one did, as far as somebody has seen.
typedef struct model_seen {
    uint32_t counts[MODEL_PEOPLE_MAX];
} model_seen;

/// A message that a copy wrote. What was known already has to be the same.
void letters_model_learn(letters_model *model, const uint8_t *message, uint32_t size);
/// A message with how much somebody has seen.
model_seen letters_model_seen(const letters_model *model, const uint8_t *message, uint32_t size);
/// The text for them. `text` has room for MODEL_LETTERS_MAX bytes.
uint32_t letters_model_text(letters_model *model, const model_seen *seen, uint8_t *text);

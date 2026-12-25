// What a model of the view did, kept up to date while it plays. So who runs it knows how much was
// compared, and in which step it was when something failed.
#pragma once

#include <stdint.h>

#define MODEL_COUNTS_MAX 48U

typedef struct model_counts {
    uint64_t steps;   // Of this run, also the one that is being played.
    uint64_t rebuilt; // The steps with something compared with the same made from nothing.
    uint32_t names_count;
    const char *names[MODEL_COUNTS_MAX];
    uint64_t counts[MODEL_COUNTS_MAX];
} model_counts;

/// All of them do nothing with NULL, which is for who only wants to know whether it fails.
void model_counts_step(model_counts *self);
void model_counts_rebuilt(model_counts *self);
/// `name` is a text of the program: it is kept, and not copied.
void model_counts_add(model_counts *self, const char *name, uint64_t added);
/// Zero for a name that nobody added to.
uint64_t model_counts_of(const model_counts *self, const char *name);

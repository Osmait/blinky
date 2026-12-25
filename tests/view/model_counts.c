#include "view/model_counts.h"

#include "test.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

void model_counts_step(model_counts *self) {
    if (self != NULL) self->steps += 1;
}

void model_counts_rebuilt(model_counts *self) {
    if (self != NULL) self->rebuilt += 1;
}

void model_counts_add(model_counts *self, const char *name, uint64_t added) {
    if (self == NULL) return;
    uint32_t index = 0;
    while (index < self->names_count && strcmp(self->names[index], name) != 0) index += 1;
    if (index == self->names_count) {
        TEST_CHECK(self->names_count < MODEL_COUNTS_MAX);
        self->names[index] = name;
        self->names_count += 1;
    }
    self->counts[index] += added;
}

uint64_t model_counts_of(const model_counts *self, const char *name) {
    for (uint32_t index = 0; index < self->names_count; index += 1) {
        if (strcmp(self->names[index], name) == 0) return self->counts[index];
    }
    return 0;
}

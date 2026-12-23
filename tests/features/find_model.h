// The same search in the slow and simple way: each line is a text apart, as in Monaco, and the
// pattern runs over it without any hint.
#pragma once

#include "rules/workshop.h"

#include <stdbool.h>
#include <stdint.h>

#define FIND_MODEL_MATCHES_MAX 8192U

typedef struct find_model_text {
    const char *text;
    uint32_t size;
    const char *separators; // NULL if any match is good.
    bool is_by_lines;
} find_model_text;

typedef struct find_model {
    uint32_t starts[FIND_MODEL_MATCHES_MAX];
    uint32_t ends[FIND_MODEL_MATCHES_MAX];
    uint32_t count;
    bool has_given_up; // It took too long, and nobody knows.
} find_model;

void find_model_run(find_model *self, bk_pattern_room *room, const bk_pattern *pattern,
    const find_model_text *text);

// Some letters that a language server wants to know about when they are typed.
#pragma once

#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

/// The language servers that we know have fewer than ten.
#define BK_TRIGGER_LETTERS_MAX 64U

typedef struct bk_trigger_letters {
    uint32_t points[BK_TRIGGER_LETTERS_MAX];
    uint32_t count;
} bk_trigger_letters;

/// Adds the ones of a text, once each. False if they do not fit, and then only some are there.
bool bk_trigger_letters_add(bk_trigger_letters *letters, bk_name text);

/// The letter is not zero.
bool bk_trigger_letters_have(const bk_trigger_letters *letters, uint32_t point);

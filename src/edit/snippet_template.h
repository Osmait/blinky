// From a tree back to a template of TextMate, as `toTextmateString` of Monaco.
#pragma once

#include "edit/snippet.h"
#include "rules/names.h"

#include <stdint.h>

/// `toTextmateString`: a template with the same tree. With `to` NULL it only counts the bytes.
uint32_t bk_snippet_template(const bk_snippet_room *room, uint32_t root, uint8_t *to);

/// `SnippetParser.escape`: a template of only this text. With `to` NULL it only counts.
uint32_t bk_snippet_escape(bk_name text, uint8_t *to);

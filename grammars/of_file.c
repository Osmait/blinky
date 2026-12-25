// The grammars that a file needs, before any is loaded. The core chooses the same language when it
// has all of them: `tests/api/grammars_test.c` compares both.
#include "blinky_grammars.h"
#include "files.h"

#include <blinky.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NAME_BYTES_MAX 256U // Only the end matters of a longer one.
#define LANGUAGES_MAX 256U
#define NONE UINT32_MAX

// An app may have no libc, as in a web page.
static bool is_equal(const uint8_t *text, const char *word, uint32_t size) {
    for (uint32_t index = 0; index < size; index += 1) {
        if (text[index] != (uint8_t)word[index]) return false;
    }
    return true;
}

typedef struct piece {
    const uint8_t *text;
    uint64_t size;
} piece;

static bool is_slash(uint8_t byte) {
    return byte == '/' || byte == '\\';
}

static uint8_t lower(uint8_t byte) {
    return byte >= 'A' && byte <= 'Z' ? (uint8_t)(byte + ('a' - 'A')) : byte;
}

static bool is_word(uint8_t byte) {
    const uint8_t small = lower(byte);
    return (small >= 'a' && small <= 'z') || (byte >= '0' && byte <= '9') || byte == '_';
}

// The whole name is better than an ending, and a long ending is better than a short one. If two are
// the same, the last one.
static uint32_t find_by_name(piece path) {
    while (path.size > 0 && is_slash(path.text[path.size - 1U])) path.size -= 1;
    uint8_t name[NAME_BYTES_MAX];
    uint32_t size = 0; // It is written from its end.
    while (size < NAME_BYTES_MAX && size < path.size) {
        const uint8_t byte = path.text[path.size - 1U - size];
        if (is_slash(byte)) break;
        size += 1;
        name[NAME_BYTES_MAX - size] = lower(byte);
    }
    uint32_t best = NONE;
    uint32_t best_size = 0;
    for (uint32_t left = bk_grammar_files_count; left > 0; left -= 1) {
        const grammar_file *file = &bk_grammar_files[left - 1U];
        if (file->text_bytes > size) continue;
        if (!is_equal(&name[NAME_BYTES_MAX - file->text_bytes], file->text, file->text_bytes)) {
            continue;
        }
        if (file->is_name != 0 && file->text_bytes == size) return file->grammar;
        if (file->is_name != 0 || file->text_bytes <= best_size) continue;
        best = file->grammar;
        best_size = file->text_bytes;
    }
    return best;
}

static bool has_at(piece line, uint64_t at, const char *word, uint32_t size) {
    return at <= line.size && size <= line.size - at && is_equal(&line.text[at], word, size);
}

static bool is_word_at(piece line, uint64_t at) {
    return at < line.size && is_word(line.text[at]);
}

// The blanks of Unicode are not looked for, nor its ends of line: nobody writes them there.
static bool is_blank_at(piece line, uint64_t at) {
    return at < line.size &&
           (line.text[at] == ' ' || (line.text[at] >= '\t' && line.text[at] <= '\r'));
}

// Whether a line has a whole word from a place on. `is_free` is for what only has to start there,
// and `has_version` for one that may have a version glued to it, as `python3.13`.
static bool has_word(piece line, uint64_t from, const char *word, bool is_free, bool has_version) {
    uint32_t size = 0;
    while (word[size] != '\0') size += 1;
    for (uint64_t at = from; at < line.size; at += 1) {
        if (line.text[at] == '\n' || line.text[at] == '\r') return false;
        if (is_word_at(line, at - 1U) || !has_at(line, at, word, size)) continue;
        if (is_free) return true;
        uint64_t end = at + size;
        while (true) {
            if (is_word(line.text[end - 1U]) != is_word_at(line, end)) return true;
            if (!has_version || end == line.size) break;
            const uint8_t byte = line.text[end];
            if ((byte < '0' || byte > '9') && byte != '.' && byte != '-') break;
            end += 1;
        }
    }
    return false;
}

static bool is_xml(piece line) {
    if (has_at(line, 0, "<?xml", 5)) return true;
    for (uint64_t at = 0; at < line.size; at += 1) {
        if (line.text[at] != '<') continue;
        if (has_at(line, at, "<svg", 4)) return true;
        if (!has_at(line, at, "<!doctype", 9)) continue;
        uint64_t end = at + 9U;
        while (is_blank_at(line, end)) end += 1;
        if (end > at + 9U && has_at(line, end, "svg", 3)) return true;
    }
    return false;
}

static bool is_shell(piece line) {
    static const char *const names[] = {"sh", "bash", "dash", "ksh", "zsh"};
    for (uint32_t index = 0; index < sizeof(names) / sizeof(names[0]); index += 1) {
        if (has_word(line, 2, names[index], false, false)) return true;
    }
    return false;
}

// The last language of the list that knows the line, as the core does.
static uint32_t find_by_line(piece line) {
    const bool is_script = has_at(line, 0, "#!", 2);
    uint64_t at = 2;
    while (is_script && is_blank_at(line, at)) at += 1;
    if (is_script && has_at(line, at, "/", 1) && has_word(line, at + 1U, "make", false, false)) {
        return bk_grammar_lines.makefile;
    }
    if (is_xml(line)) return bk_grammar_lines.xml;
    if (!is_script) return NONE;
    if (is_shell(line)) return bk_grammar_lines.shell;
    if (has_at(line, 2, "/", 1) && has_word(line, 3, "python", false, true)) {
        return bk_grammar_lines.python;
    }
    return has_word(line, 2, "node", true, false) ? bk_grammar_lines.javascript : NONE;
}

typedef struct list {
    const blk_grammar **grammars;
    uint32_t grammars_max;
    uint32_t count;
    bool has[LANGUAGES_MAX];
} list;

static void list_add(list *to, const blk_grammar *const *all, uint32_t grammar) {
    if (to->has[grammar]) return;
    to->has[grammar] = true;
    if (to->count < to->grammars_max) to->grammars[to->count] = all[grammar];
    to->count += 1;
}

uint32_t blk_grammars_of_file(const uint8_t *path, uint64_t path_bytes, const uint8_t *first_line,
    uint64_t first_line_bytes, const blk_grammar **grammars, uint32_t grammars_max) {
    const piece name = {.text = path, .size = path == NULL ? 0U : path_bytes};
    const piece line = {.text = first_line, .size = first_line == NULL ? 0U : first_line_bytes};
    uint32_t own = find_by_name(name);
    if (own == NONE) own = find_by_line(line);
    if (own == NONE) return 0;
    const blk_grammar *all[LANGUAGES_MAX];
    const uint32_t all_count = blk_grammars_all(all, LANGUAGES_MAX);
    if (all_count > LANGUAGES_MAX) return 0;
    list found = {.grammars = grammars, .grammars_max = grammars == NULL ? 0U : grammars_max};
    list_add(&found, all, own);
    for (uint32_t index = 0; index < bk_grammar_insides_count; index += 1) {
        const grammar_inside *inside = &bk_grammar_insides[index];
        if (inside->outer == own) list_add(&found, all, inside->inner);
    }
    for (uint32_t open = 0; open < bk_grammars_open_count; open += 1) {
        if (bk_grammars_open[open] != own) continue;
        for (uint32_t index = 0; index < all_count; index += 1) list_add(&found, all, index);
    }
    return found.count;
}

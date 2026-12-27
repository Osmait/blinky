// The classes of letters of a pattern: `\s`, `\<` and `[a-z]`.
#define BLK_UNSTABLE
#include "vim/patterns_read.h"

#include "base/assert.h"

#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LETTER_LAST 0x10FFFFU

void bk_vim_reading_letter(bk_vim_build *out, uint32_t letter) {
    BK_ASSERT(letter <= LETTER_LAST);
    BK_ASSERT(out->scratch != NULL);
    if (letter < ' ' || letter == 0x7FU) {
        bk_vim_reading_class_letter(out, letter);
        return;
    }
    const bk_vim_text signs = BK_VIM_TEXT("^$\\.*+?()[]{}|/");
    const bool is_sign = letter < 0x80U && bk_vim_text_find(signs, 0, (uint8_t)letter) < signs.size;
    if (is_sign) bk_vim_build_letter(out, '\\');
    bk_vim_build_letter(out, letter);
}

void bk_vim_reading_class_letter(bk_vim_build *out, uint32_t letter) {
    BK_ASSERT(letter <= LETTER_LAST);
    BK_ASSERT(out->scratch != NULL);
    if (bk_vim_is_alpha(letter) || bk_vim_is_digit(letter)) {
        bk_vim_build_letter(out, letter);
        return;
    }
    bk_vim_build_add(out, BK_VIM_TEXT("\\u{"));
    bk_vim_build_number(out, letter, 16);
    bk_vim_build_letter(out, '}');
}

static void patterns_class_range(bk_vim_build *out, uint32_t first, uint32_t last) {
    BK_ASSERT(first <= last);
    BK_ASSERT(last <= LETTER_LAST);
    bk_vim_reading_class_letter(out, first);
    if (first == last) return;
    bk_vim_build_letter(out, '-');
    bk_vim_reading_class_letter(out, last);
}

/// All the letters of a word.
static void patterns_class_words(bk_vim_build *out, const bk_vim_keywords *keywords) {
    uint32_t first = 0;
    uint32_t last = 0;
    uint32_t from = 0;
    BK_ASSERT(keywords != NULL);
    while (bk_vim_keywords_run(keywords, from, &first, &last)) {
        BK_ASSERT(first >= from);
        patterns_class_range(out, first, last);
        if (last == LETTER_LAST) break;
        from = last + 1U;
    }
}

typedef struct patterns_class_known {
    char letter;
    char inside[27];
} patterns_class_known;

/// The ones whose capital letter is all the others.
static const patterns_class_known patterns_class_turned[] = {{'s', " \\t"}, {'d', "0-9"},
    {'w', "0-9A-Z_a-z"}, {'a', "A-Za-z"}, {'l', "a-z"}, {'u', "A-Z"}, {'x', "0-9A-Fa-f"},
    {'o', "0-7"}, {'h', "A-Z_a-z"}};

/// The ones whose capital letter only leaves the digits out. The one of `k` is of `'iskeyword'`.
static const patterns_class_known patterns_class_others[] = {
    {'i', "0-9A-Z_a-z\\xC0-\\xFF"}, {'f', "0-9A-Za-z/.\\-_+,#$%~="}, {'p', " -~"}, {'k', "_"}};

/// A string that ends with a zero.
static void patterns_class_add(bk_vim_build *out, const char *letters) {
    BK_ASSERT(letters[0] != 0);
    BK_ASSERT(out->scratch != NULL);
    for (uint32_t at = 0; letters[at] != 0; at += 1) {
        bk_vim_build_fill(out, (uint8_t)letters[at], 1);
    }
}

/// Writes what goes between the brackets. False if it is not one of the ones with digits.
static bool patterns_class_other(bk_vim_reading *read, uint32_t lower) {
    const uint32_t count = sizeof(patterns_class_others) / sizeof(patterns_class_others[0]);
    uint32_t index = 0;
    BK_ASSERT(count > 0);
    while (index < count && (uint32_t)patterns_class_others[index].letter != lower) index += 1;
    if (index == count) return false;
    bk_vim_build *out = &read->out;
    if (lower == 'k') {
        patterns_class_words(out, read->how->keywords);
        return true;
    }
    patterns_class_add(out, patterns_class_others[index].inside);
    if (lower == 'f') patterns_class_range(out, 0x80, LETTER_LAST);
    if (lower == 'p') patterns_class_range(out, 0xA0, LETTER_LAST);
    BK_ASSERT(index < count);
    return true;
}

static void patterns_class_done(bk_vim_reading *read, uint32_t first, bk_vim_atom atom) {
    BK_ASSERT(first <= read->out.size);
    BK_ASSERT(atom != BK_VIM_ATOM_NONE);
    read->atom_first = first;
    read->atom = atom;
    read->at_start = false;
    read->at_break = false;
}

bool bk_vim_reading_class(bk_vim_reading *read, uint32_t letter, bool has_break) {
    const uint32_t lower = letter < 0x80U ? bk_vim_lower(letter) : 0U;
    const bool is_capital = letter != lower;
    const uint32_t count = sizeof(patterns_class_turned) / sizeof(patterns_class_turned[0]);
    const uint32_t first = read->out.size;
    bk_vim_build *out = &read->out;
    uint32_t index = 0;
    while (index < count && (uint32_t)patterns_class_turned[index].letter != lower) index += 1;
    // The case of the letters counts in all of them, also with `'ignorecase'`.
    bk_vim_build_add(out, read->folds ? BK_VIM_TEXT("(?-i:") : BK_VIM_TEXT("(?:"));
    if (index < count) {
        const char *inside = patterns_class_turned[index].inside;
        bk_vim_build_add(out, is_capital ? BK_VIM_TEXT("[^") : BK_VIM_TEXT("["));
        patterns_class_add(out, inside);
        if (is_capital != has_break) bk_vim_build_add(out, BK_VIM_TEXT("\\n"));
    } else {
        if (is_capital) bk_vim_build_add(out, BK_VIM_TEXT("(?![0-9])"));
        bk_vim_build_letter(out, '[');
        if (!patterns_class_other(read, lower)) {
            out->size = first;
            return false;
        }
        if (has_break) bk_vim_build_add(out, BK_VIM_TEXT("\\n"));
    }
    bk_vim_build_add(out, BK_VIM_TEXT("])"));
    BK_ASSERT(first <= out->size);
    patterns_class_done(read, first, BK_VIM_ATOM_LETTERS);
    return true;
}

/// A look at the letter before or after the place: `(?<=[` and the letters of a kind. Kind 2 is any
/// letter of a word here.
static void patterns_class_look(bk_vim_reading *read, const char *look, uint32_t kind) {
    bk_vim_build *out = &read->out;
    uint32_t first = 0;
    uint32_t last = 0;
    uint32_t from = 0;
    BK_ASSERT(kind >= 2U);
    patterns_class_add(out, look);
    if (kind == 2U) patterns_class_words(out, read->how->keywords);
    while (kind > 2U && bk_vim_kind_run(kind, from, &first, &last)) {
        BK_ASSERT(first >= from);
        patterns_class_range(out, first, last);
        if (last == LETTER_LAST) break;
        from = last + 1U;
    }
    bk_vim_build_add(out, BK_VIM_TEXT("])"));
}

/// `\<` and `\>`: a word also starts and ends where the kind of its letters changes, as `w` sees
/// it. The first way is the border of all words. The others are of the letters of the scripts,
/// which are all from U+0100 on, so in most of a text one look is enough to leave them.
void bk_vim_reading_word(bk_vim_reading *read, bool is_start) {
    bk_vim_build *out = &read->out;
    const uint32_t first = out->size;
    // The letter of the word, and the one at the other side.
    const char *const has = is_start ? "(?=[" : "(?<=[";
    const char *const other_has = is_start ? "(?<=[" : "(?=[";
    BK_ASSERT(read->how->keywords != NULL);
    bk_vim_build_add(out, read->folds ? BK_VIM_TEXT("(?-i:") : BK_VIM_TEXT("(?:"));
    patterns_class_look(read, is_start ? "(?<![" : "(?<=[", 2);
    patterns_class_look(read, is_start ? "(?=[" : "(?![", 2);
    // Of a script, with a letter of any other kind beside, or with none.
    bk_vim_build_letter(out, '|');
    patterns_class_add(out, has);
    patterns_class_range(out, 0x100U, LETTER_LAST);
    bk_vim_build_add(out, BK_VIM_TEXT("])(?:"));
    for (uint32_t kind = bk_vim_kind_after(2); kind != BK_VIM_NOWHERE;
        kind = bk_vim_kind_after(kind)) {
        if (kind != bk_vim_kind_after(2)) bk_vim_build_letter(out, '|');
        patterns_class_look(read, has, kind);
        patterns_class_look(read, is_start ? "(?<![" : "(?![", kind);
    }
    // Of none, beside one that is.
    bk_vim_build_add(out, BK_VIM_TEXT(")|"));
    patterns_class_look(read, other_has, BK_VIM_KIND_SCRIPTS);
    patterns_class_look(read, has, 2);
    patterns_class_look(read, is_start ? "(?![" : "(?<![", BK_VIM_KIND_SCRIPTS);
    bk_vim_build_letter(out, ')');
    patterns_class_done(read, first, BK_VIM_ATOM_PLACE);
    BK_ASSERT(first <= out->size);
}

uint32_t bk_vim_reading_code(bk_vim_reading *read, uint32_t kind) {
    const uint32_t base = kind == 'd' ? 10U : kind == 'o' ? 8U : 16U;
    const uint32_t digits_max = kind == 'x' ? 2U : kind == 'u' ? 4U : kind == 'U' ? 8U : 11U;
    const bk_vim_text source = read->source;
    uint32_t digits = 0;
    uint64_t value = 0;
    BK_ASSERT(read->at <= source.size);
    while (digits < digits_max && read->at < source.size) {
        const uint32_t letter = source.bytes[read->at];
        if (!bk_vim_is_hex(letter) || bk_vim_digit(letter) >= base) break;
        value = (value * base) + bk_vim_digit(letter);
        if (value > LETTER_LAST) return BK_VIM_NOWHERE;
        read->at += 1;
        digits += 1;
    }
    const bool is_half = value >= 0xD800U && value <= 0xDFFFU;
    BK_ASSERT(value <= LETTER_LAST);
    return digits == 0 || is_half ? BK_VIM_NOWHERE : (uint32_t)value;
}

// `[...]` -----------------------------------------------------------------------------------------

typedef struct patterns_class_named {
    char name[10];
    char inside[27];
} patterns_class_named;

static const patterns_class_named patterns_class_names[] = {{"alpha", "A-Za-z"}, {"digit", "0-9"},
    {"alnum", "0-9A-Za-z"},
    // The letters that have a capital one, or a small one. The others of the list are of ASCII.
    {"lower", "\\p{CWU}"}, {"upper", "\\p{CWL}"}, {"punct", "!-\\/:-@\\[-`{-~"},
    {"space", " \\t\\v\\f\\r"}, {"blank", " \\t"}, {"xdigit", "0-9A-Fa-f"},
    {"cntrl", "\\0-\\x1F\\x7F"}, {"print", " -~\\xA0-\\u{10FFFF}"}, {"graph", "!-~"},
    {"return", "\\r"}, {"tab", "\\t"}, {"escape", "\\x1B"}, {"backspace", "\\x08"}};

/// `[:name:]`. False if it is not one of them, and then it is just letters.
static bool patterns_class_name(bk_vim_reading *read) {
    const bk_vim_text rest = bk_vim_text_part(read->source, read->at, read->source.size);
    BK_ASSERT(read->at <= read->source.size);
    if (!bk_vim_text_starts(rest, BK_VIM_TEXT("[:"))) return false;
    const uint32_t end = bk_vim_text_find(rest, 2, ':');
    if (end + 1U >= rest.size || rest.bytes[end + 1U] != ']') return false;
    const bk_vim_text name = bk_vim_text_part(rest, 2, end);
    for (uint32_t index = 0; index < sizeof(patterns_class_names) / sizeof(patterns_class_named);
        index += 1) {
        const patterns_class_named *known = &patterns_class_names[index];
        uint32_t size = 0;
        while (known->name[size] != 0) size += 1;
        if (!bk_vim_text_is(
                name, (bk_vim_text){.bytes = (const uint8_t *)known->name, .size = size})) {
            continue;
        }
        patterns_class_add(&read->out, known->inside);
        read->at += end + 2U;
        return true;
    }
    const uint32_t letter = bk_vim_text_is(name, BK_VIM_TEXT("ident"))     ? 'i'
                            : bk_vim_text_is(name, BK_VIM_TEXT("keyword")) ? 'k'
                            : bk_vim_text_is(name, BK_VIM_TEXT("fname"))   ? 'f'
                                                                           : 0U;
    if (letter == 0) return false;
    const bool is_written = patterns_class_other(read, letter);
    BK_ASSERT(is_written);
    read->at += end + 2U;
    return is_written;
}

/// A letter inside of the brackets, which may have a backslash. BK_VIM_NOWHERE if a number of a
/// letter is of none.
static uint32_t patterns_class_one(bk_vim_reading *read) {
    const bk_vim_text source = read->source;
    const uint32_t letter = bk_vim_letter_in(source, read->at);
    const uint32_t first = read->at;
    read->at = bk_vim_step_after(source, read->at);
    if (letter != '\\' || read->at >= source.size) return letter;
    const uint32_t next = source.bytes[read->at];
    BK_ASSERT(read->at > first);
    read->at += 1;
    if (next == 'e') return 0x1B;
    if (next == 't') return '\t';
    if (next == 'r') return '\r';
    if (next == 'b') return 0x08;
    if (next == '\\' || next == ']' || next == '^' || next == '-') return next;
    const uint32_t base = next == 'd'                                 ? 10U
                          : next == 'o'                               ? 8U
                          : next == 'x' || next == 'u' || next == 'U' ? 16U
                                                                      : 0U;
    const uint32_t digit = read->at < source.size ? source.bytes[read->at] : 0U;
    if (bk_vim_is_hex(digit) && bk_vim_digit(digit) < base) return bk_vim_reading_code(read, next);
    read->at = first + 1U; // The backslash is a letter as the others.
    return letter;
}

/// A letter or a range of them.
static bool patterns_class_part(bk_vim_reading *read) {
    const bk_vim_text source = read->source;
    const uint32_t first = patterns_class_one(read);
    uint32_t last = first;
    BK_ASSERT(read->at <= source.size);
    const bool is_range = read->at + 1U < source.size && source.bytes[read->at] == '-' &&
                          source.bytes[read->at + 1U] != ']';
    if (is_range) {
        read->at += 1;
        last = patterns_class_one(read);
    }
    if (first == BK_VIM_NOWHERE || last == BK_VIM_NOWHERE || last < first) {
        return bk_vim_reading_fail(read, BK_VIM_TEXT("E944: Reverse range in character class"));
    }
    BK_ASSERT(last <= LETTER_LAST);
    patterns_class_range(&read->out, first, last);
    return true;
}

bool bk_vim_reading_collection(bk_vim_reading *read, bool has_break) {
    const bk_vim_text source = read->source;
    const uint32_t opened = read->at;
    const uint32_t first = read->out.size;
    bk_vim_build *out = &read->out;
    const bool is_not = read->at < source.size && source.bytes[read->at] == '^';
    if (is_not) read->at += 1;
    bk_vim_build_add(out, is_not ? BK_VIM_TEXT("[^") : BK_VIM_TEXT("["));
    bool takes_break = has_break;
    bool is_closed = false;
    for (bool is_first = true; !is_closed && read->at < source.size; is_first = false) {
        const uint8_t byte = source.bytes[read->at];
        const bool is_break = byte == '\\' && read->at + 1U < source.size &&
                              source.bytes[read->at + 1U] == 'n';
        if (byte == ']' && !is_first) {
            read->at += 1;
            is_closed = true;
        } else if (is_break) {
            read->at += 2;
            takes_break = has_break || !is_not; // `[^a\n]` does not take it, as `[^a]`.
        } else if (!patterns_class_name(read) && !patterns_class_part(read)) {
            return false;
        }
    }
    if (!is_closed) { // It was only a `[`.
        if (has_break) return bk_vim_reading_fail(read, BK_VIM_TEXT("E769: Missing ] after \\_["));
        read->at = opened;
        out->size = first;
        bk_vim_reading_letter(out, '[');
        patterns_class_done(read, first, BK_VIM_ATOM_LETTERS);
        return true;
    }
    BK_ASSERT(read->at <= source.size);
    if (takes_break != is_not) bk_vim_build_add(out, BK_VIM_TEXT("\\n"));
    bk_vim_build_letter(out, ']');
    patterns_class_done(read, first, BK_VIM_ATOM_LETTERS);
    if (takes_break) read->break_last = first + 1U;
    return true;
}

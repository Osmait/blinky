// Usage: `unicode DATA TABLE FOLDS PROPERTIES CASES EMOJI BIDI` reads the files of Unicode in the
// folder DATA and writes six headers: TABLE, for graphemes; FOLDS, for letters that are the same in
// another case; PROPERTIES, for patterns; CASES, for writing letters in another case; EMOJI, for
// the words of Vim; and BIDI, for text from right to left. With `--check` before them it only says
// whether they are up to date.
#include "base/grapheme.h"
#include "base/letter_case.h"
#include "bidi.h"
#include "files.h"
#include "properties.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BLOCK 64U
#define SPECIAL_MAX 256U

typedef enum conjunct {
    CONJUNCT_NONE,
    CONJUNCT_LINKER,
    CONJUNCT_CONSONANT,
    CONJUNCT_EXTEND,
} conjunct;

typedef struct point_facts {
    uint32_t fold;    // The same letter without its case, or zero if it is itself.
    uint8_t grapheme; // As the file says, without pictures or consonants.
    uint8_t conjunct;
    bool is_picture;
    bool is_emoji;
    uint8_t case_class; // The bits of `base/letter_case.h`.
    uint32_t upper;     // The letter in upper case, or zero if it is itself.
    uint32_t lower;
} point_facts;

// A letter that becomes more than one in another case, from `SpecialCasing.txt`.
typedef struct special {
    uint32_t point;
    uint32_t upper[SPECIAL_LETTERS_MAX];
    uint32_t lower[SPECIAL_LETTERS_MAX];
} special;

static special specials[SPECIAL_MAX];
static uint32_t specials_count;

typedef struct blocks {
    uint16_t values[POINTS]; // One block after the other.
    uint32_t count;
} blocks;

static point_facts facts[POINTS];

// The simple mappings: fields 12 and 13 of `UnicodeData.txt`, of one letter to one letter.
static void use_data(char *fields[FIELDS_MAX], uint32_t count) {
    if (count < 15U) stop("a line of UnicodeData.txt is short", fields[0]);
    uint32_t point[SPECIAL_LETTERS_MAX];
    if (points_parse(fields[0], point) != 1U) stop("a bad code point", fields[0]);
    uint32_t upper[SPECIAL_LETTERS_MAX];
    uint32_t lower[SPECIAL_LETTERS_MAX];
    if (points_parse(fields[12], upper) == 1U) facts[point[0]].upper = upper[0];
    if (points_parse(fields[13], lower) == 1U) facts[point[0]].lower = lower[0];
}

// The mappings of `SpecialCasing.txt` that always apply. The ones with a condition depend on the
// language, but for the final sigma, which `base/letter_case.c` knows.
static void use_special(char *fields[FIELDS_MAX], uint32_t count) {
    if (count < 4U) stop("a line of SpecialCasing.txt is short", fields[0]);
    if (count > 5U || (count == 5U && fields[4][0] != '\0')) return;
    if (specials_count == SPECIAL_MAX) stop("too many special cases", fields[0]);
    special *found = &specials[specials_count];
    *found = (special){.point = 0};
    uint32_t point[SPECIAL_LETTERS_MAX];
    if (points_parse(fields[0], point) != 1U) stop("a bad code point", fields[0]);
    found->point = point[0];
    (void)points_parse(fields[1], found->lower);
    (void)points_parse(fields[3], found->upper);
    specials_count += 1;
}

static int special_compare(const void *a, const void *b) {
    const uint32_t a_point = ((const special *)a)->point;
    const uint32_t b_point = ((const special *)b)->point;
    if (a_point == b_point) return 0; // `qsort` may compare one with itself.
    return a_point < b_point ? -1 : 1;
}

// The file has them by languages, and the library looks for them in order.
static void specials_sort(void) {
    qsort(specials, specials_count, sizeof(specials[0]), special_compare);
    for (uint32_t index = 1; index < specials_count; index += 1) {
        if (specials[index].point != specials[index - 1U].point) continue;
        stop("a letter has two special cases", files_version());
    }
}

static void use_case_property(const record *used) {
    uint8_t bit = 0;
    if (strcmp(used->fields[0], "Cased") == 0) bit = BK_LETTER_CASED;
    if (strcmp(used->fields[0], "Case_Ignorable") == 0) bit = BK_LETTER_CASE_IGNORABLE;
    for (uint32_t point = used->first; bit != 0 && point <= used->last; point += 1) {
        facts[point].case_class = (uint8_t)(facts[point].case_class | bit);
    }
}

static void use_case_category(const record *used) {
    const char *category = used->fields[0];
    uint8_t bits = 0;
    if (category[0] == 'L') bits |= BK_LETTER_LETTER;
    if (category[0] == 'N') bits |= BK_LETTER_NUMBER;
    if (strcmp(category, "Lu") == 0) bits |= BK_LETTER_UPPER;
    if (strcmp(category, "Ll") == 0) bits |= BK_LETTER_LOWER;
    for (uint32_t point = used->first; point <= used->last; point += 1) {
        facts[point].case_class = (uint8_t)(facts[point].case_class | bits);
    }
}

static void use_grapheme(const record *used) {
    static const struct {
        const char *name;
        bk_grapheme_class kind;
    } names[] = {
        {"CR", BK_GRAPHEME_CR},
        {"LF", BK_GRAPHEME_LF},
        {"Control", BK_GRAPHEME_CONTROL},
        {"Extend", BK_GRAPHEME_EXTEND},
        {"ZWJ", BK_GRAPHEME_JOINER},
        {"Regional_Indicator", BK_GRAPHEME_REGIONAL},
        {"Prepend", BK_GRAPHEME_PREPEND},
        {"SpacingMark", BK_GRAPHEME_SPACING},
        {"L", BK_GRAPHEME_HANGUL_L},
        {"V", BK_GRAPHEME_HANGUL_V},
        {"T", BK_GRAPHEME_HANGUL_T},
        {"LV", BK_GRAPHEME_HANGUL_LV},
        {"LVT", BK_GRAPHEME_HANGUL_LVT},
    };
    for (size_t index = 0; index < sizeof(names) / sizeof(names[0]); index += 1) {
        if (strcmp(used->fields[0], names[index].name) != 0) continue;
        for (uint32_t point = used->first; point <= used->last; point += 1) {
            facts[point].grapheme = (uint8_t)names[index].kind;
        }
        return;
    }
    stop("an unknown class of grapheme", used->fields[0]);
}

static void use_emoji(const record *used) {
    const bool is_picture = strcmp(used->fields[0], "Extended_Pictographic") == 0;
    const bool is_emoji = strcmp(used->fields[0], "Emoji") == 0;
    for (uint32_t point = used->first; point <= used->last; point += 1) {
        if (is_picture) facts[point].is_picture = true;
        if (is_emoji) facts[point].is_emoji = true;
    }
}

static void use_derived(const record *used) {
    if (strcmp(used->fields[0], "InCB") != 0) return;
    conjunct found = CONJUNCT_NONE;
    if (strcmp(used->fields[1], "Linker") == 0) found = CONJUNCT_LINKER;
    if (strcmp(used->fields[1], "Consonant") == 0) found = CONJUNCT_CONSONANT;
    if (strcmp(used->fields[1], "Extend") == 0) found = CONJUNCT_EXTEND;
    if (found == CONJUNCT_NONE) stop("an unknown value of InCB", used->fields[1]);
    for (uint32_t point = used->first; point <= used->last; point += 1) {
        facts[point].conjunct = (uint8_t)found;
    }
}

// Only from one letter to one letter. The other ones change how many there are.
static void use_fold(const record *used) {
    const char *status = used->fields[0];
    if (strcmp(status, "C") != 0 && strcmp(status, "S") != 0) return;
    const uint32_t fold = (uint32_t)strtoul(used->fields[1], NULL, 16);
    if (fold == 0 || fold >= POINTS) stop("a bad fold", used->fields[1]);
    facts[used->first].fold = fold;
}

// Three properties become one class. It only works while the rules of `base/grapheme.c` know every
// combination, so a new one stops everything.
static uint16_t class_of(uint32_t point) {
    const point_facts *fact = &facts[point];
    const bool is_plain = fact->conjunct == CONJUNCT_NONE;
    if (fact->is_picture && fact->grapheme == BK_GRAPHEME_OTHER && is_plain) {
        return BK_GRAPHEME_PICTURE;
    }
    if (fact->is_picture) stop("a picture with another class", files_version());
    if (is_plain) return fact->grapheme;
    if (fact->conjunct == CONJUNCT_CONSONANT && fact->grapheme == BK_GRAPHEME_OTHER) {
        return BK_GRAPHEME_CONSONANT;
    }
    if (fact->conjunct == CONJUNCT_EXTEND && fact->grapheme == BK_GRAPHEME_JOINER) {
        return BK_GRAPHEME_JOINER;
    }
    if (fact->conjunct == CONJUNCT_LINKER && fact->grapheme == BK_GRAPHEME_OTHER) {
        return BK_GRAPHEME_LINKER_ALONE;
    }
    if (fact->grapheme != BK_GRAPHEME_EXTEND)
        stop("a conjunct with another class", files_version());
    if (fact->conjunct == CONJUNCT_LINKER) return BK_GRAPHEME_LINKER;
    return BK_GRAPHEME_EXTEND_INDIC;
}

// Writing ----------------------------------------------------------------------------------------

static uint16_t block_add(blocks *all, const uint16_t *values) {
    const size_t size_bytes = BLOCK * sizeof(values[0]);
    for (uint32_t index = 0; index < all->count; index += 1) {
        if (memcmp(&all->values[(size_t)index * BLOCK], values, size_bytes) == 0) {
            return (uint16_t)index;
        }
    }
    if (all->count == POINTS / BLOCK) stop("too many blocks", files_version());
    (void)memcpy(&all->values[(size_t)all->count * BLOCK], values, size_bytes);
    all->count += 1;
    return (uint16_t)(all->count - 1U);
}

static void output_array(
    output *to, const char *declaration, const uint16_t *values, uint32_t count) {
    char part[128];
    (void)snprintf(part, sizeof(part), "\n%s[%u] = {", declaration, count);
    output_add(to, part);
    for (uint32_t index = 0; index < count; index += 1) {
        const char *before = index % 16U == 0 ? "\n    " : " ";
        (void)snprintf(part, sizeof(part), "%s%u,", before, values[index]);
        output_add(to, part);
    }
    output_add(to, "\n};\n");
}

typedef uint16_t (*value_of)(uint32_t point);

// A table of three levels: blocks of 64 code points, and blocks of 64 of those, the same ones
// once. `name` is as `grapheme`, for `unicode_grapheme_high` and the others.
static void output_levels(output *to, const char *name, value_of value) {
    static blocks low;
    static blocks middle;
    static uint16_t middle_all[POINTS / BLOCK];
    static uint16_t high[POINTS / BLOCK / BLOCK];
    low.count = 0;
    middle.count = 0;
    for (uint32_t block = 0; block < POINTS / BLOCK; block += 1) {
        uint16_t values[BLOCK];
        for (uint32_t at = 0; at < BLOCK; at += 1) values[at] = value((block * BLOCK) + at);
        middle_all[block] = block_add(&low, values);
    }
    const uint32_t high_count = sizeof(high) / sizeof(high[0]);
    for (uint32_t block = 0; block < high_count; block += 1) {
        high[block] = block_add(&middle, &middle_all[(size_t)block * BLOCK]);
    }
    // The numbers of the blocks take a byte while they can, and two bytes past that.
    const char *high_type = middle.count > UINT8_MAX + 1U ? "uint16_t" : "uint8_t";
    const char *middle_type = low.count > UINT8_MAX + 1U ? "uint16_t" : "uint8_t";
    char declaration[96];
    (void)snprintf(
        declaration, sizeof(declaration), "static const %s unicode_%s_high", high_type, name);
    output_array(to, declaration, high, high_count);
    (void)snprintf(
        declaration, sizeof(declaration), "static const %s unicode_%s_middle", middle_type, name);
    output_array(to, declaration, middle.values, middle.count * BLOCK);
    (void)snprintf(declaration, sizeof(declaration), "static const uint8_t unicode_%s_low", name);
    output_array(to, declaration, low.values, low.count * BLOCK);
}

static void output_table(output *to) {
    char part[256];
    (void)snprintf(part, sizeof(part),
        "// Written by `tools/unicode` from the files of Unicode %s in `data/unicode`. Do not edit "
        "it.\n#pragma once\n\n#include <stdint.h>\n\n// One number after the other says less than "
        "a block of 16.\n// clang-format off\n",
        files_version());
    output_add(to, part);
    output_levels(to, "grapheme", class_of);
    output_add(to, "// clang-format on\n");
}

static uint16_t case_class_of(uint32_t point) {
    return facts[point].case_class;
}

// Letters in a row, or one yes and one no, at the same distances of their cases.
typedef struct case_run {
    uint32_t first;
    uint32_t last;
    uint32_t step;
    uint32_t upper; // Added to a letter it gives its upper case, around zero.
    uint32_t lower;
} case_run;

static void output_case_runs(output *to) {
    char part[256];
    case_run run = {.first = 0};
    for (uint32_t point = 0; point <= POINTS; point += 1) {
        const bool is_end = point == POINTS;
        const point_facts *fact = &facts[is_end ? 0 : point];
        if (!is_end && fact->upper == 0 && fact->lower == 0) continue;
        const uint32_t upper = is_end || fact->upper == 0 ? 0 : fact->upper - point;
        const uint32_t lower = is_end || fact->lower == 0 ? 0 : fact->lower - point;
        if (!is_end && run.last > 0) {
            const uint32_t step = point - run.last;
            const bool is_next = run.first == run.last ? step <= 2 : step == run.step;
            if (is_next && upper == run.upper && lower == run.lower) {
                run.step = step;
                run.last = point;
                continue;
            }
        }
        if (run.last > 0) {
            (void)snprintf(part, sizeof(part), "    {0x%X, 0x%X, %u, %uU, %uU},\n", run.first,
                run.last, run.step, run.upper, run.lower);
            output_add(to, part);
        }
        run = (case_run){.first = point, .last = point, .step = 1, .upper = upper, .lower = lower};
    }
}

static void output_case_specials(output *to) {
    char part[256];
    for (uint32_t index = 0; index < specials_count; index += 1) {
        const special *found = &specials[index];
        (void)snprintf(part, sizeof(part), "    {0x%X, {0x%X, 0x%X, 0x%X}, {0x%X, 0x%X, 0x%X}},\n",
            found->point, found->upper[0], found->upper[1], found->upper[2], found->lower[0],
            found->lower[1], found->lower[2]);
        output_add(to, part);
    }
}

static void output_cases(output *to) {
    char part[512];
    (void)snprintf(part, sizeof(part),
        "// Written by `tools/unicode` from the files of Unicode %s in `data/unicode`. Do not edit "
        "it.\n#pragma once\n\n#include <stdint.h>\n\n// clang-format off\n",
        files_version());
    output_add(to, part);
    output_levels(to, "case", case_class_of);
    output_add(to, "\n// The first one, the last one, how far each one is from the next one, and "
                   "from its upper and\n// its lower case.\n"
                   "static const uint32_t unicode_case_runs[][5] = {\n");
    output_case_runs(to);
    output_add(to, "};\n\n// The letters that become more than one, then their upper and lower "
                   "cases, with zeros after.\n"
                   "static const struct {\n    uint32_t point;\n    uint32_t upper[3];\n"
                   "    uint32_t lower[3];\n} unicode_case_specials[] = {\n");
    output_case_specials(to);
    output_add(to, "};\n// clang-format on\n");
}

// Letters in a row, or one yes and one no, that are at the same distance of their folds.
typedef struct fold_run {
    uint32_t first;
    uint32_t last;
    uint32_t step;
    uint32_t distance; // Around zero, if the fold is before.
} fold_run;

static bool fold_run_add(fold_run *run, uint32_t point, uint32_t distance) {
    const uint32_t step = point - run->last;
    const bool is_next = run->first == run->last ? step <= 2 : step == run->step;
    if (!is_next || distance != run->distance) return false;
    run->step = step;
    run->last = point;
    return true;
}

static void output_folds(output *to) {
    char part[512];
    (void)snprintf(part, sizeof(part),
        "// Written by `tools/unicode` from the files of Unicode %s in `data/unicode`. Do not edit "
        "it.\n#pragma once\n\n#include <stdint.h>\n\n"
        "// The first one, the last one, how far each one is from the next one, and from its "
        "fold.\n"
        "// clang-format off\n\nstatic const uint32_t unicode_folds[][4] = {\n",
        files_version());
    output_add(to, part);
    fold_run run = {.first = 0};
    for (uint32_t point = 0; point <= POINTS; point += 1) {
        const bool is_end = point == POINTS;
        if (!is_end && facts[point].fold == 0) continue;
        const uint32_t distance = is_end ? 0 : facts[point].fold - point;
        if (!is_end && run.last > 0 && fold_run_add(&run, point, distance)) continue;
        if (run.last > 0) {
            (void)snprintf(part, sizeof(part), "    {0x%X, 0x%X, %u, %uU},\n", run.first, run.last,
                run.step, run.distance);
            output_add(to, part);
        }
        run = (fold_run){.first = point, .last = point, .step = 1, .distance = distance};
    }
    output_add(to, "};\n// clang-format on\n");
}

// The ones from U+0100 on: before it, `'iskeyword'` says what a letter is.
static void output_emoji(output *to) {
    char part[512];
    (void)snprintf(part, sizeof(part),
        "// Written by `tools/unicode` from the files of Unicode %s in `data/unicode`. Do not edit "
        "it.\n#pragma once\n\n#include \"vim/letter_ranges.h\"\n\n"
        "// The first one, the last one, and the class that Vim gives them.\n"
        "// clang-format off\n\nstatic const bk_vim_class_range bk_vim_emoji_ranges[] = {\n",
        files_version());
    output_add(to, part);
    uint32_t first = POINTS;
    for (uint32_t point = 0x100; point <= POINTS; point += 1) {
        const bool is_emoji = point < POINTS && facts[point].is_emoji;
        if (is_emoji && first == POINTS) first = point;
        if (is_emoji || first == POINTS) continue;
        (void)snprintf(part, sizeof(part), "    {0x%X, 0x%X, 3},\n", first, point - 1U);
        output_add(to, part);
        first = POINTS;
    }
    output_add(to, "};\n// clang-format on\n");
}

static void output_bidi(output *to) {
    char part[256];
    (void)snprintf(part, sizeof(part),
        "// Written by `tools/unicode` from the files of Unicode %s in `data/unicode`. Do not edit "
        "it.\n#pragma once\n\n#include <stdint.h>\n\n// clang-format off\n",
        files_version());
    output_add(to, part);
    output_levels(to, "bidi", bidi_class_of);
    bidi_output_brackets(to);
    output_add(to, "// clang-format on\n");
}

int main(int argument_count, char **arguments) {
    const bool is_check = argument_count == 9 && strcmp(arguments[1], "--check") == 0;
    if (argument_count != 8 && !is_check) {
        stop("usage", "unicode [--check] DATA TABLE FOLDS PROPERTIES CASES EMOJI BIDI");
    }
    const char *folder = arguments[argument_count - 7];
    file_visit(folder, "GraphemeBreakProperty.txt", use_grapheme);
    file_visit(folder, "DerivedCoreProperties.txt", use_derived);
    file_visit(folder, "emoji-data.txt", use_emoji);
    file_visit(folder, "CaseFolding.txt", use_fold);
    file_visit(folder, "DerivedCoreProperties.txt", use_case_property);
    file_visit(folder, "DerivedGeneralCategory.txt", use_case_category);
    fields_visit(folder, "UnicodeData.txt", use_data);
    fields_visit(folder, "SpecialCasing.txt", use_special);
    specials_sort();
    bidi_read(folder);
    static output table;
    output_table(&table);
    table_finish(arguments[argument_count - 6], &table, is_check);
    static output folds;
    output_folds(&folds);
    table_finish(arguments[argument_count - 5], &folds, is_check);
    static output ranges;
    properties_output(folder, &ranges);
    table_finish(arguments[argument_count - 4], &ranges, is_check);
    static output cases;
    output_cases(&cases);
    table_finish(arguments[argument_count - 3], &cases, is_check);
    static output emoji;
    output_emoji(&emoji);
    table_finish(arguments[argument_count - 2], &emoji, is_check);
    static output bidi;
    output_bidi(&bidi);
    table_finish(arguments[argument_count - 1], &bidi, is_check);
    return EXIT_SUCCESS;
}

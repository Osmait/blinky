// Usage: `unicode DATA TABLE FOLDS PROPERTIES CASES` reads the files of Unicode in the folder DATA
// and writes four headers: TABLE, for graphemes; FOLDS, for letters that are the same in another
// case; PROPERTIES, for patterns; and CASES, for writing letters in another case. With `--check`
// before them it only says whether they are up to date.
#include "base/grapheme.h"
#include "base/letter_case.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define POINTS 0x110000U
#define BLOCK 64U
#define PATH_SIZE_BYTES_MAX 4096U
#define LINE_SIZE_BYTES_MAX 1024U
#define TABLE_SIZE_BYTES_MAX (1U << 20U)
#define SPECIAL_MAX 256U
#define SPECIAL_LETTERS_MAX 3U
#define FIELDS_MAX 16U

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
    uint16_t properties; // One bit for each one that patterns know.
    uint8_t case_class;  // The bits of `base/letter_case.h`.
    uint32_t upper;      // The letter in upper case, or zero if it is itself.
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

// One value of a property, for the code points from `first` to `last`.
typedef struct record {
    uint32_t first;
    uint32_t last;
    char fields[2][64];
} record;

typedef struct blocks {
    uint16_t values[POINTS / BLOCK][BLOCK];
    uint32_t count;
} blocks;

static point_facts facts[POINTS];
static char version[32];

static _Noreturn void stop(const char *reason, const char *detail) {
    (void)fprintf(stderr, "unicode: %s: %s\n", reason, detail);
    exit(EXIT_FAILURE);
}

// Reading ----------------------------------------------------------------------------------------

static void field_copy(char *to, size_t to_bytes, const char *from) {
    from += strspn(from, " \t");
    const size_t length = strcspn(from, " \t;#\r\n");
    if (length >= to_bytes) stop("a value is too long", from);
    (void)memcpy(to, from, length);
    to[length] = '\0';
}

// False if the line has no record.
static bool record_parse(char *line, record *parsed) {
    char *comment = strchr(line, '#');
    if (comment != NULL) *comment = '\0';
    if (strpbrk(line, "0123456789ABCDEF;") == NULL) return false;
    char *end = NULL;
    parsed->first = (uint32_t)strtoul(line, &end, 16);
    if (end == line) stop("a line does not start with a code point", line);
    parsed->last = parsed->first;
    if (strncmp(end, "..", 2) == 0) parsed->last = (uint32_t)strtoul(&end[2], &end, 16);
    if (parsed->last < parsed->first || parsed->last >= POINTS) stop("a bad range", line);
    const char *separator = strchr(line, ';');
    for (uint32_t field = 0; field < 2; field += 1) {
        parsed->fields[field][0] = '\0';
        if (separator == NULL) continue;
        field_copy(parsed->fields[field], sizeof(parsed->fields[field]), &separator[1]);
        separator = strchr(&separator[1], ';');
    }
    return true;
}

// `# GraphemeBreakProperty-18.0.0.txt`, or `# Version: 18.0` in the files of emoji.
static void version_check(const char *line) {
    const char *at = strstr(line, "# Version: ");
    const char *dash = strrchr(line, '-');
    const bool is_name = strncmp(line, "# ", 2) == 0 && strstr(line, ".txt") != NULL;
    if (at != NULL) {
        at += strlen("# Version: ");
    } else if (is_name && dash != NULL) {
        at = dash + 1;
    } else {
        return;
    }
    if (at[0] < '0' || at[0] > '9') return;
    char found[sizeof(version)];
    const size_t length = strspn(at, "0123456789");
    // Some files say `18.0` and others `18.0.0`, so only the first number is compared.
    if (length >= sizeof(found)) stop("a bad version", line);
    (void)memcpy(found, at, length);
    found[length] = '\0';
    if (version[0] == '\0') (void)memcpy(version, found, sizeof(found));
    if (strcmp(version, found) != 0) stop("two versions of Unicode", line);
}

// The fields of a line split at `;`, without the comment and the spaces before them. Answers how
// many, or zero for a line without a record.
static uint32_t fields_split(char *line, char *fields[FIELDS_MAX]) {
    char *comment = strchr(line, '#');
    if (comment != NULL) *comment = '\0';
    if (strchr(line, ';') == NULL) return 0;
    uint32_t count = 0;
    char *field = line;
    while (field != NULL) {
        if (count == FIELDS_MAX) stop("a line has too many fields", line);
        char *next = strchr(field, ';');
        if (next != NULL) *next = '\0';
        // Spaces after a field stay: the code points are read up to them.
        field += strspn(field, " \t");
        fields[count] = field;
        count += 1;
        field = next == NULL ? NULL : &next[1];
    }
    return count;
}

// Code points apart by spaces, as `0053 0073`. Answers how many.
static uint32_t points_parse(const char *text, uint32_t points[SPECIAL_LETTERS_MAX]) {
    uint32_t count = 0;
    while (*text != '\0') {
        char *end = NULL;
        const unsigned long point = strtoul(text, &end, 16);
        if (end == text || point >= POINTS) stop("a bad code point", text);
        if (count == SPECIAL_LETTERS_MAX) stop("too many letters in a case", text);
        points[count] = (uint32_t)point;
        count += 1;
        text = end + strspn(end, " ");
    }
    return count;
}

typedef void (*fields_use)(char *fields[FIELDS_MAX], uint32_t count);

static void fields_visit(const char *folder, const char *name, fields_use use) {
    char path[PATH_SIZE_BYTES_MAX];
    const int length = snprintf(path, sizeof(path), "%s/%s", folder, name);
    if (length < 0 || (size_t)length >= sizeof(path)) stop("the path is too long", folder);
    FILE *file = fopen(path, "r");
    if (file == NULL) stop("cannot open", path);
    char line[LINE_SIZE_BYTES_MAX];
    uint32_t records = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        if (strchr(line, '\n') == NULL && feof(file) == 0) stop("a line is too long", path);
        version_check(line);
        char *fields[FIELDS_MAX];
        const uint32_t count = fields_split(line, fields);
        if (count == 0) continue;
        use(fields, count);
        records += 1;
    }
    if (ferror(file) != 0 || records == 0) stop("cannot read", path);
    (void)fclose(file);
}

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
    if (a_point == b_point) stop("a letter has two special cases", version);
    return a_point < b_point ? -1 : 1;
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

typedef void (*record_use)(const record *used);

static void file_visit(const char *folder, const char *name, record_use use) {
    char path[PATH_SIZE_BYTES_MAX];
    const int length = snprintf(path, sizeof(path), "%s/%s", folder, name);
    if (length < 0 || (size_t)length >= sizeof(path)) stop("the path is too long", folder);
    FILE *file = fopen(path, "r");
    if (file == NULL) stop("cannot open", path);
    char line[LINE_SIZE_BYTES_MAX];
    uint32_t records = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        if (strchr(line, '\n') == NULL && feof(file) == 0) stop("a line is too long", path);
        version_check(line);
        record parsed;
        if (!record_parse(line, &parsed)) continue;
        use(&parsed);
        records += 1;
    }
    if (ferror(file) != 0 || records == 0) stop("cannot read", path);
    (void)fclose(file);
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
    if (strcmp(used->fields[0], "Extended_Pictographic") != 0) return;
    for (uint32_t point = used->first; point <= used->last; point += 1) {
        facts[point].is_picture = true;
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

// What patterns can ask for, with both names. The short ones are the classes of Unicode.
#define PROPERTY_LETTER 1U
#define PROPERTY_UPPER 2U
#define PROPERTY_LOWER 4U
#define PROPERTY_MARK 8U
#define PROPERTY_MARK_ALONE 16U
#define PROPERTY_NUMBER 32U
#define PROPERTY_DIGIT 64U
#define PROPERTY_PUNCTUATION 128U
#define PROPERTY_ALPHABETIC 256U
#define PROPERTY_XID_START 512U
#define PROPERTY_XID_CONTINUE 1024U

static const struct {
    const char *name;
    const char *short_name;
    uint32_t bit;
} properties[] = {
    {"Letter", "L", PROPERTY_LETTER},
    {"Uppercase_Letter", "Lu", PROPERTY_UPPER},
    {"Lowercase_Letter", "Ll", PROPERTY_LOWER},
    {"Mark", "M", PROPERTY_MARK},
    {"Nonspacing_Mark", "Mn", PROPERTY_MARK_ALONE},
    {"Number", "N", PROPERTY_NUMBER},
    {"Decimal_Number", "Nd", PROPERTY_DIGIT},
    {"Punctuation", "P", PROPERTY_PUNCTUATION},
    {"Alphabetic", "Alpha", PROPERTY_ALPHABETIC},
    {"XID_Start", "XIDS", PROPERTY_XID_START},
    {"XID_Continue", "XIDC", PROPERTY_XID_CONTINUE},
};

static void property_set(const record *used, uint32_t bits) {
    for (uint32_t point = used->first; point <= used->last; point += 1) {
        facts[point].properties = (uint16_t)(facts[point].properties | bits);
    }
}

// Each letter has one class, as `Lu`, and its first letter is the group.
static void use_category(const record *used) {
    const char *category = used->fields[0];
    uint32_t bits = 0;
    for (size_t index = 0; index < sizeof(properties) / sizeof(properties[0]); index += 1) {
        if (properties[index].bit >= PROPERTY_ALPHABETIC) continue;
        const char *name = properties[index].short_name;
        if (strncmp(category, name, strlen(name)) == 0) bits |= properties[index].bit;
    }
    property_set(used, bits);
}

static void use_property(const record *used) {
    for (size_t index = 0; index < sizeof(properties) / sizeof(properties[0]); index += 1) {
        if (properties[index].bit < PROPERTY_ALPHABETIC) continue;
        if (strcmp(used->fields[0], properties[index].name) != 0) continue;
        property_set(used, properties[index].bit);
    }
}

// Three properties become one class. It only works while the rules of `base/grapheme.c` know every
// combination, so a new one stops everything.
static uint16_t class_of(uint32_t point) {
    const point_facts *fact = &facts[point];
    const bool is_plain = fact->conjunct == CONJUNCT_NONE;
    if (fact->is_picture && fact->grapheme == BK_GRAPHEME_OTHER && is_plain) {
        return BK_GRAPHEME_PICTURE;
    }
    if (fact->is_picture) stop("a picture with another class", version);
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
    if (fact->grapheme != BK_GRAPHEME_EXTEND) stop("a conjunct with another class", version);
    if (fact->conjunct == CONJUNCT_LINKER) return BK_GRAPHEME_LINKER;
    return BK_GRAPHEME_EXTEND_INDIC;
}

// Writing ----------------------------------------------------------------------------------------

static uint16_t block_add(blocks *all, const uint16_t *values) {
    for (uint32_t index = 0; index < all->count; index += 1) {
        if (memcmp(all->values[index], values, sizeof(all->values[index])) == 0) {
            return (uint16_t)index;
        }
    }
    if (all->count == UINT16_MAX) stop("too many blocks", version);
    (void)memcpy(all->values[all->count], values, sizeof(all->values[all->count]));
    all->count += 1;
    return (uint16_t)(all->count - 1U);
}

typedef struct output {
    char text[TABLE_SIZE_BYTES_MAX];
    size_t length;
} output;

static void output_add(output *to, const char *text) {
    const size_t length = strlen(text);
    if (to->length + length >= sizeof(to->text)) stop("the table is too long", version);
    (void)memcpy(&to->text[to->length], text, length + 1U);
    to->length += length;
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
    output_array(to, declaration, middle.values[0], middle.count * BLOCK);
    (void)snprintf(declaration, sizeof(declaration), "static const uint8_t unicode_%s_low", name);
    output_array(to, declaration, low.values[0], low.count * BLOCK);
}

static void output_table(output *to) {
    char part[256];
    (void)snprintf(part, sizeof(part),
        "// Written by `tools/unicode` from the files of Unicode %s in `data/unicode`. Do not edit "
        "it.\n#pragma once\n\n#include <stdint.h>\n\n// One number after the other says less than "
        "a block of 16.\n// clang-format off\n",
        version);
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
        version);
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
        version);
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

static uint32_t output_property(output *to, uint32_t bit) {
    uint32_t count = 0;
    uint32_t first = POINTS;
    for (uint32_t point = 0; point <= POINTS; point += 1) {
        const bool has_it = point < POINTS && (facts[point].properties & bit) != 0;
        if (has_it && first == POINTS) first = point;
        if (has_it || first == POINTS) continue;
        char part[64];
        (void)snprintf(part, sizeof(part), "    {0x%X, 0x%X},\n", first, point - 1U);
        output_add(to, part);
        first = POINTS;
        count += 1;
    }
    return count;
}

static void output_properties(output *to) {
    char part[512];
    (void)snprintf(part, sizeof(part),
        "// Written by `tools/unicode` from the files of Unicode %s in `data/unicode`. Do not edit "
        "it.\n#pragma once\n\n#include <stdint.h>\n\n// clang-format off\n\n"
        "// The first and the last letter of each range, one property after the other.\n"
        "static const uint32_t unicode_property_ranges[][2] = {\n",
        version);
    output_add(to, part);
    const size_t properties_count = sizeof(properties) / sizeof(properties[0]);
    uint32_t counts[sizeof(properties) / sizeof(properties[0])];
    for (size_t index = 0; index < properties_count; index += 1) {
        counts[index] = output_property(to, properties[index].bit);
    }
    output_add(to, "};\n\ntypedef struct unicode_property {\n    char name[20];\n"
                   "    uint16_t first; // In the table above.\n    uint16_t count;\n"
                   "} unicode_property;\n\n"
                   "static const unicode_property unicode_properties[] = {\n");
    uint32_t first = 0;
    for (size_t index = 0; index < properties_count; index += 1) {
        (void)snprintf(part, sizeof(part), "    {\"%s\", %u, %u},\n    {\"%s\", %u, %u},\n",
            properties[index].name, first, counts[index], properties[index].short_name, first,
            counts[index]);
        output_add(to, part);
        first += counts[index];
    }
    output_add(to, "};\n// clang-format on\n");
}

static bool file_is_equal(const char *path, const output *expected) {
    static char found[TABLE_SIZE_BYTES_MAX];
    FILE *file = fopen(path, "rb");
    if (file == NULL) stop("cannot open", path);
    const size_t length = fread(found, 1, sizeof(found), file);
    (void)fclose(file);
    return length == expected->length && memcmp(found, expected->text, length) == 0;
}

static void file_write(const char *path, const output *from) {
    FILE *file = fopen(path, "wb");
    if (file == NULL) stop("cannot open", path);
    const size_t written = fwrite(from->text, 1, from->length, file);
    if (fclose(file) != 0 || written != from->length) stop("cannot write", path);
}

static void table_finish(const char *path, const output *table, bool is_check) {
    if (!is_check) {
        file_write(path, table);
    } else if (!file_is_equal(path, table)) {
        stop("it is not what the files of Unicode give. Run the target `unicode_tables`", path);
    }
}

int main(int argument_count, char **arguments) {
    const bool is_check = argument_count == 7 && strcmp(arguments[1], "--check") == 0;
    if (argument_count != 6 && !is_check) {
        stop("usage", "unicode [--check] DATA TABLE FOLDS PROPERTIES CASES");
    }
    const char *folder = arguments[argument_count - 5];
    file_visit(folder, "GraphemeBreakProperty.txt", use_grapheme);
    file_visit(folder, "DerivedCoreProperties.txt", use_derived);
    file_visit(folder, "emoji-data.txt", use_emoji);
    file_visit(folder, "CaseFolding.txt", use_fold);
    file_visit(folder, "DerivedGeneralCategory.txt", use_category);
    file_visit(folder, "DerivedCoreProperties.txt", use_property);
    file_visit(folder, "DerivedCoreProperties.txt", use_case_property);
    file_visit(folder, "DerivedGeneralCategory.txt", use_case_category);
    fields_visit(folder, "UnicodeData.txt", use_data);
    fields_visit(folder, "SpecialCasing.txt", use_special);
    // The file has them by languages, and the library looks for them in order.
    qsort(specials, specials_count, sizeof(specials[0]), special_compare);
    static output table;
    output_table(&table);
    table_finish(arguments[argument_count - 4], &table, is_check);
    static output folds;
    output_folds(&folds);
    table_finish(arguments[argument_count - 3], &folds, is_check);
    static output ranges;
    output_properties(&ranges);
    table_finish(arguments[argument_count - 2], &ranges, is_check);
    static output cases;
    output_cases(&cases);
    table_finish(arguments[argument_count - 1], &cases, is_check);
    return EXIT_SUCCESS;
}

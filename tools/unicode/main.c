// Usage: `unicode DATA TABLE` reads the files of Unicode in the folder DATA and writes the header
// TABLE. `unicode --check DATA TABLE` only says whether it is up to date.
#include "base/grapheme.h"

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

typedef enum conjunct {
    CONJUNCT_NONE,
    CONJUNCT_LINKER,
    CONJUNCT_CONSONANT,
    CONJUNCT_EXTEND,
} conjunct;

typedef struct point_facts {
    uint8_t grapheme; // As the file says, without pictures or consonants.
    uint8_t conjunct;
    bool is_picture;
} point_facts;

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
        blk_grapheme_class kind;
    } names[] = {
        {"CR", BLK_GRAPHEME_CR},
        {"LF", BLK_GRAPHEME_LF},
        {"Control", BLK_GRAPHEME_CONTROL},
        {"Extend", BLK_GRAPHEME_EXTEND},
        {"ZWJ", BLK_GRAPHEME_JOINER},
        {"Regional_Indicator", BLK_GRAPHEME_REGIONAL},
        {"Prepend", BLK_GRAPHEME_PREPEND},
        {"SpacingMark", BLK_GRAPHEME_SPACING},
        {"L", BLK_GRAPHEME_HANGUL_L},
        {"V", BLK_GRAPHEME_HANGUL_V},
        {"T", BLK_GRAPHEME_HANGUL_T},
        {"LV", BLK_GRAPHEME_HANGUL_LV},
        {"LVT", BLK_GRAPHEME_HANGUL_LVT},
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

// Three properties become one class. It only works while the rules of `base/grapheme.c` know every
// combination, so a new one stops everything.
static uint16_t class_of(uint32_t point) {
    const point_facts *fact = &facts[point];
    const bool is_plain = fact->conjunct == CONJUNCT_NONE;
    if (fact->is_picture && fact->grapheme == BLK_GRAPHEME_OTHER && is_plain) {
        return BLK_GRAPHEME_PICTURE;
    }
    if (fact->is_picture) stop("a picture with another class", version);
    if (is_plain) return fact->grapheme;
    if (fact->conjunct == CONJUNCT_CONSONANT && fact->grapheme == BLK_GRAPHEME_OTHER) {
        return BLK_GRAPHEME_CONSONANT;
    }
    if (fact->conjunct == CONJUNCT_EXTEND && fact->grapheme == BLK_GRAPHEME_JOINER) {
        return BLK_GRAPHEME_JOINER;
    }
    if (fact->conjunct == CONJUNCT_LINKER && fact->grapheme == BLK_GRAPHEME_OTHER) {
        return BLK_GRAPHEME_LINKER_ALONE;
    }
    if (fact->grapheme != BLK_GRAPHEME_EXTEND) stop("a conjunct with another class", version);
    if (fact->conjunct == CONJUNCT_LINKER) return BLK_GRAPHEME_LINKER;
    return BLK_GRAPHEME_EXTEND_INDIC;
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

static void output_table(output *to) {
    static blocks low;
    static blocks middle;
    static uint16_t middle_all[POINTS / BLOCK];
    static uint16_t high[POINTS / BLOCK / BLOCK];
    for (uint32_t block = 0; block < POINTS / BLOCK; block += 1) {
        uint16_t values[BLOCK];
        for (uint32_t at = 0; at < BLOCK; at += 1) values[at] = class_of((block * BLOCK) + at);
        middle_all[block] = block_add(&low, values);
    }
    const uint32_t high_count = sizeof(high) / sizeof(high[0]);
    for (uint32_t block = 0; block < high_count; block += 1) {
        high[block] = block_add(&middle, &middle_all[(size_t)block * BLOCK]);
    }
    if (low.count > UINT8_MAX + 1U || middle.count > UINT8_MAX + 1U) {
        stop("the numbers of the blocks do not fit in a byte", version);
    }
    char part[256];
    (void)snprintf(part, sizeof(part),
        "// Written by `tools/unicode` from the files of Unicode %s in `data/unicode`. Do not edit "
        "it.\n#pragma once\n\n#include <stdint.h>\n\n// One number after the other says less than "
        "a block of 16.\n// clang-format off\n",
        version);
    output_add(to, part);
    output_array(to, "static const uint8_t unicode_grapheme_high", high, high_count);
    output_array(
        to, "static const uint8_t unicode_grapheme_middle", middle.values[0], middle.count * BLOCK);
    output_array(to, "static const uint8_t unicode_grapheme_low", low.values[0], low.count * BLOCK);
    output_add(to, "// clang-format on\n");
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

int main(int argument_count, char **arguments) {
    const bool is_check = argument_count == 4 && strcmp(arguments[1], "--check") == 0;
    if (argument_count != 3 && !is_check) stop("usage", "unicode [--check] DATA TABLE");
    const char *folder = arguments[argument_count - 2];
    const char *path = arguments[argument_count - 1];
    file_visit(folder, "GraphemeBreakProperty.txt", use_grapheme);
    file_visit(folder, "DerivedCoreProperties.txt", use_derived);
    file_visit(folder, "emoji-data.txt", use_emoji);
    static output table;
    output_table(&table);
    if (!is_check) {
        file_write(path, &table);
    } else if (!file_is_equal(path, &table)) {
        stop("it is not what the files of Unicode give. Run the target `unicode_tables`", path);
    }
    return EXIT_SUCCESS;
}

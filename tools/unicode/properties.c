#include "properties.h"

#include "files.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SCRIPTS_MAX 250U
#define SETS_MAX 250U
#define STREAMS_MAX 700U
#define BYTES_MAX (1U << 18U)
#define NAMES_SIZE_MAX 4096U // The longest text that C promises to take.

// The classes of letters, so that the ones of a group are together.
static const char categories[][3] = {"Lu", "Ll", "Lt", "Lm", "Lo", "Mn", "Mc", "Me", "Nd", "Nl",
    "No", "Pc", "Pd", "Ps", "Pe", "Pi", "Pf", "Po", "Sm", "Sc", "Sk", "So", "Zs", "Zl", "Zp", "Cc",
    "Cf", "Cs", "Co", "Cn"};
#define CATEGORIES_COUNT (sizeof(categories) / sizeof(categories[0]))

static const struct {
    char name[3];
    uint32_t first;
    uint32_t count;
} groups[] = {{"LC", 0, 3}, {"L", 0, 5}, {"M", 5, 3}, {"N", 8, 3}, {"P", 11, 7}, {"S", 18, 4},
    {"Z", 22, 3}, {"C", 25, 5}};
#define GROUP_MAX 7U
#define GROUPS_COUNT (sizeof(groups) / sizeof(groups[0]))

// The ones that JavaScript has, with both names. The files have some others.
static const struct {
    const char *name;
    const char *short_name;
} binaries[] = {
    {"ASCII", NULL},
    {"Any", NULL},
    {"Assigned", NULL},
    {"Bidi_Mirrored", "Bidi_M"},
    {"ASCII_Hex_Digit", "AHex"},
    {"Alphabetic", "Alpha"},
    {"Bidi_Control", "Bidi_C"},
    {"Case_Ignorable", "CI"},
    {"Cased", NULL},
    {"Changes_When_Casefolded", "CWCF"},
    {"Changes_When_Casemapped", "CWCM"},
    {"Changes_When_Lowercased", "CWL"},
    {"Changes_When_NFKC_Casefolded", "CWKCF"},
    {"Changes_When_Titlecased", "CWT"},
    {"Changes_When_Uppercased", "CWU"},
    {"Dash", NULL},
    {"Default_Ignorable_Code_Point", "DI"},
    {"Deprecated", "Dep"},
    {"Diacritic", "Dia"},
    {"Emoji", NULL},
    {"Emoji_Component", "EComp"},
    {"Emoji_Modifier", "EMod"},
    {"Emoji_Modifier_Base", "EBase"},
    {"Emoji_Presentation", "EPres"},
    {"Extended_Pictographic", "ExtPict"},
    {"Extender", "Ext"},
    {"Grapheme_Base", "Gr_Base"},
    {"Grapheme_Extend", "Gr_Ext"},
    {"Hex_Digit", "Hex"},
    {"IDS_Binary_Operator", "IDSB"},
    {"IDS_Trinary_Operator", "IDST"},
    {"ID_Continue", "IDC"},
    {"ID_Start", "IDS"},
    {"Ideographic", "Ideo"},
    {"Join_Control", "Join_C"},
    {"Logical_Order_Exception", "LOE"},
    {"Lowercase", "Lower"},
    {"Math", NULL},
    {"Noncharacter_Code_Point", "NChar"},
    {"Pattern_Syntax", "Pat_Syn"},
    {"Pattern_White_Space", "Pat_WS"},
    {"Quotation_Mark", "QMark"},
    {"Radical", NULL},
    {"Regional_Indicator", "RI"},
    {"Sentence_Terminal", "STerm"},
    {"Soft_Dotted", "SD"},
    {"Terminal_Punctuation", "Term"},
    {"Unified_Ideograph", "UIdeo"},
    {"Uppercase", "Upper"},
    {"Variation_Selector", "VS"},
    {"White_Space", "space,WSpace"},
    {"XID_Continue", "XIDC"},
    {"XID_Start", "XIDS"},
};
#define BINARIES_COUNT (sizeof(binaries) / sizeof(binaries[0]))
#define BINARY_ASCII 0U
#define BINARY_ANY 1U
#define BINARY_ASSIGNED 2U
#define BINARY_MIRRORED 3U

_Static_assert(BINARIES_COUNT <= 64, "each one is a bit");

typedef struct script {
    char short_name[8];
    char names[96]; // All of them, apart by commas.
    char name[64];
} script;

static script scripts[SCRIPTS_MAX];
static uint32_t scripts_count;
static uint32_t script_unknown;

// The scripts that some letters have, when they are more than one.
static bool sets[SETS_MAX][SCRIPTS_MAX];
static char sets_text[SETS_MAX][256];
static uint32_t sets_count;

typedef struct point_properties {
    uint64_t binaries;
    uint8_t category;
    uint8_t script;
    uint8_t set; // From one. Zero if it only has its script.
} point_properties;

static point_properties facts[POINTS];

static char category_names[CATEGORIES_COUNT + GROUPS_COUNT][96];

// The ranges of each property, one after the other: how many letters are not of it, and then how
// many are. Each number is in groups of 7 bits, first the low ones.
typedef struct streams {
    uint8_t bytes[BYTES_MAX];
    uint32_t bytes_count;
    uint32_t starts[STREAMS_MAX + 1U];
    uint32_t count;
} streams;

static streams all;

// Reading ----------------------------------------------------------------------------------------

static uint32_t category_find(const char *name) {
    for (uint32_t index = 0; index < CATEGORIES_COUNT; index += 1) {
        if (strcmp(categories[index], name) == 0) return index;
    }
    for (uint32_t index = 0; index < GROUPS_COUNT; index += 1) {
        if (strcmp(groups[index].name, name) == 0) return (uint32_t)CATEGORIES_COUNT + index;
    }
    stop("an unknown category", name);
}

static uint32_t script_find(const char *name) {
    for (uint32_t index = 0; index < scripts_count; index += 1) {
        if (strcmp(scripts[index].short_name, name) == 0) return index;
        if (strcmp(scripts[index].name, name) == 0) return index;
    }
    stop("an unknown script", name);
}

static void name_join(char *names, size_t size, char *name) {
    name[strcspn(name, " \t\r\n")] = '\0';
    const size_t used = strlen(names);
    if (strcmp(names, name) == 0) return;
    const int more = snprintf(&names[used], size - used, "%s%s", used > 0 ? "," : "", name);
    if (more < 0 || (size_t)more >= size - used) stop("the names are too long", name);
}

// `sc ; Grek ; Greek`, with more names after them for a few.
static void use_alias(char *fields[FIELDS_MAX], uint32_t count) {
    if (count < 3U) stop("a line of PropertyValueAliases.txt is short", fields[0]);
    const bool is_category = strcmp(fields[0], "gc ") == 0;
    if (!is_category && strcmp(fields[0], "sc ") != 0) return;
    fields[1][strcspn(fields[1], " ")] = '\0';
    char *names = NULL;
    size_t size = 0;
    if (is_category) {
        names = category_names[category_find(fields[1])];
        size = sizeof(category_names[0]);
    } else {
        // No letter has it, and JavaScript does not either.
        if (strcmp(fields[1], "Hrkt") == 0) return;
        if (scripts_count == SCRIPTS_MAX) stop("too many scripts", fields[1]);
        if (strlen(fields[1]) != 4U) stop("a bad script", fields[1]);
        if (strcmp(fields[1], "Zzzz") == 0) script_unknown = scripts_count;
        (void)memcpy(scripts[scripts_count].short_name, fields[1], 5);
        names = scripts[scripts_count].names;
        size = sizeof(scripts[0].names);
    }
    for (uint32_t field = 1; field < count; field += 1) name_join(names, size, fields[field]);
    if (is_category) return;
    (void)snprintf(scripts[scripts_count].name, sizeof(scripts[0].name), "%s", fields[2]);
    scripts_count += 1;
}

static void use_category(const record *used) {
    const uint32_t category = category_find(used->fields[0]);
    for (uint32_t point = used->first; point <= used->last; point += 1) {
        facts[point].category = (uint8_t)category;
        if (strcmp(used->fields[0], "Cn") == 0) continue;
        facts[point].binaries |= UINT64_C(1) << BINARY_ASSIGNED;
    }
}

static void use_script(const record *used) {
    const uint32_t found = script_find(used->fields[0]);
    for (uint32_t point = used->first; point <= used->last; point += 1) {
        facts[point].script = (uint8_t)found;
    }
}

static void use_extension(char *fields[FIELDS_MAX], uint32_t count) {
    if (count != 2U) stop("a bad line of ScriptExtensions.txt", fields[0]);
    uint32_t set = 0;
    while (set < sets_count && strcmp(sets_text[set], fields[1]) != 0) set += 1;
    if (set == sets_count) {
        if (sets_count + 1U == SETS_MAX) stop("too many groups of scripts", fields[1]);
        const size_t length = strlen(fields[1]);
        if (length >= sizeof(sets_text[0])) stop("a long group", fields[1]);
        (void)memcpy(sets_text[set], fields[1], length + 1U);
        sets_count += 1;
        for (char *name = strtok(fields[1], " "); name != NULL; name = strtok(NULL, " ")) {
            sets[set][script_find(name)] = true;
        }
    }
    char *end = NULL;
    const uint32_t first = (uint32_t)strtoul(fields[0], &end, 16);
    uint32_t last = first;
    if (strncmp(end, "..", 2) == 0) last = (uint32_t)strtoul(&end[2], &end, 16);
    const bool is_whole = end[strspn(end, " \t")] == '\0';
    if (!is_whole || last < first || last >= POINTS) stop("a bad range", fields[0]);
    for (uint32_t point = first; point <= last; point += 1) facts[point].set = (uint8_t)(set + 1U);
}

static void use_binary(const record *used) {
    for (uint32_t index = 0; index < BINARIES_COUNT; index += 1) {
        if (strcmp(used->fields[0], binaries[index].name) != 0) continue;
        for (uint32_t point = used->first; point <= used->last; point += 1) {
            facts[point].binaries |= UINT64_C(1) << index;
        }
    }
}

static void use_mirrored(char *fields[FIELDS_MAX], uint32_t count) {
    if (count < 15U) stop("a line of UnicodeData.txt is short", fields[0]);
    uint32_t point[SPECIAL_LETTERS_MAX];
    if (points_parse(fields[0], point) != 1U) stop("a bad code point", fields[0]);
    if (fields[9][0] == 'Y') facts[point[0]].binaries |= UINT64_C(1) << BINARY_MIRRORED;
}

static void facts_read(const char *folder) {
    fields_visit(folder, "PropertyValueAliases.txt", use_alias);
    for (uint32_t point = 0; point < POINTS; point += 1) {
        facts[point].script = (uint8_t)script_unknown;
        facts[point].binaries = UINT64_C(1) << BINARY_ANY;
        if (point < 128) facts[point].binaries |= UINT64_C(1) << BINARY_ASCII;
    }
    file_visit(folder, "DerivedGeneralCategory.txt", use_category);
    file_visit(folder, "Scripts.txt", use_script);
    fields_visit(folder, "ScriptExtensions.txt", use_extension);
    file_visit(folder, "DerivedCoreProperties.txt", use_binary);
    file_visit(folder, "DerivedNormalizationProps.txt", use_binary);
    file_visit(folder, "PropList.txt", use_binary);
    file_visit(folder, "emoji-data.txt", use_binary);
    fields_visit(folder, "UnicodeData.txt", use_mirrored);
    for (uint32_t index = 0; index < BINARIES_COUNT; index += 1) {
        uint32_t count = 0;
        for (uint32_t point = 0; point < POINTS; point += 1) {
            count += (uint32_t)(facts[point].binaries >> index) & 1U;
        }
        if (count == 0) stop("no letter has it", binaries[index].name);
    }
}

// Writing ----------------------------------------------------------------------------------------

typedef bool (*has_value)(uint32_t point, uint32_t value);

static bool has_category(uint32_t point, uint32_t value) {
    return facts[point].category == value;
}

static bool has_script(uint32_t point, uint32_t value) {
    return facts[point].script == value;
}

static bool has_extension(uint32_t point, uint32_t value) {
    const uint32_t set = facts[point].set;
    return set > 0 ? sets[set - 1U][value] : facts[point].script == value;
}

static bool has_binary(uint32_t point, uint32_t value) {
    return ((facts[point].binaries >> value) & 1U) != 0;
}

static void number_add(uint32_t number) {
    do {
        if (all.bytes_count == BYTES_MAX) stop("too many ranges", files_version());
        const uint32_t more = number > 0x7FU ? 0x80U : 0;
        all.bytes[all.bytes_count] = (uint8_t)((number & 0x7FU) | more);
        all.bytes_count += 1;
        number >>= 7U;
    } while (number > 0);
}

static uint32_t stream_add(has_value has, uint32_t value) {
    if (all.count == STREAMS_MAX) stop("too many properties", files_version());
    all.starts[all.count] = all.bytes_count;
    bool is_inside = false;
    uint32_t since = 0;
    for (uint32_t point = 0; point <= POINTS; point += 1) {
        const bool has_it = point < POINTS && has(point, value);
        if (has_it == is_inside) continue;
        number_add(point - since);
        since = point;
        is_inside = has_it;
    }
    all.count += 1;
    all.starts[all.count] = all.bytes_count;
    return all.count - 1U;
}

// The one of the script, if they are the same.
static uint32_t extension_add(uint32_t value) {
    const uint32_t same = (uint32_t)CATEGORIES_COUNT + value;
    const uint32_t made = stream_add(has_extension, value);
    const uint32_t size = all.starts[made + 1U] - all.starts[made];
    const uint32_t size_same = all.starts[same + 1U] - all.starts[same];
    const uint8_t *bytes = &all.bytes[all.starts[made]];
    if (size != size_same || memcmp(bytes, &all.bytes[all.starts[same]], size) != 0) return made;
    all.count = made;
    all.bytes_count = all.starts[made];
    return same;
}

static void names_output(output *to, const char *declaration, const char *names) {
    if (strlen(names) >= NAMES_SIZE_MAX) stop("too many names", declaration);
    output_add(to, declaration);
    while (*names != '\0') {
        size_t length = strlen(names);
        if (length > 90U) {
            length = 90U;
            while (length > 0 && names[length - 1U] != ';' && names[length - 1U] != ',')
                length -= 1;
            if (length == 0) stop("a name is too long", declaration);
        }
        char part[128];
        (void)snprintf(part, sizeof(part), "\n    \"%.*s\"", (int)length, names);
        output_add(to, part);
        names += length;
    }
    output_add(to, ";\n");
}

static void names_add(char names[NAMES_SIZE_MAX], const char *more, const char *end) {
    const size_t used = strlen(names);
    const int length = snprintf(&names[used], NAMES_SIZE_MAX - used, "%s%s", more, end);
    if (length < 0 || (size_t)length >= NAMES_SIZE_MAX - used) stop("too many names", more);
}

static void names_output_all(output *to) {
    static char names[3][NAMES_SIZE_MAX];
    for (uint32_t index = 0; index < CATEGORIES_COUNT + GROUPS_COUNT; index += 1) {
        names_add(names[0], category_names[index], ";");
    }
    for (uint32_t index = 0; index < scripts_count; index += 1) {
        names_add(names[1], scripts[index].names, ";");
    }
    for (uint32_t index = 0; index < BINARIES_COUNT; index += 1) {
        const char *other = binaries[index].short_name;
        names_add(names[2], binaries[index].name, other == NULL ? ";" : ",");
        if (other != NULL) names_add(names[2], other, ";");
    }
    output_add(to, "// The names of each value, apart by commas, and then the next value.\n");
    names_output(to, "static const char unicode_category_names[] =", names[0]);
    names_output(to, "\nstatic const char unicode_script_names[] =", names[1]);
    names_output(to, "\nstatic const char unicode_binary_names[] =", names[2]);
}

static void numbers_output(output *to, const char *declaration, const uint32_t *numbers,
    uint32_t count, uint32_t columns) {
    char part[128];
    (void)snprintf(part, sizeof(part), "\n%s[%u] = {", declaration, count);
    output_add(to, part);
    for (uint32_t index = 0; index < count; index += 1) {
        const char *before = index % columns == 0 ? "\n    " : " ";
        (void)snprintf(part, sizeof(part), "%s%u,", before, numbers[index]);
        output_add(to, part);
    }
    output_add(to, "\n};\n");
}

void properties_output(const char *folder, output *to) {
    facts_read(folder);
    uint32_t extensions[SCRIPTS_MAX];
    for (uint32_t index = 0; index < CATEGORIES_COUNT; index += 1) {
        (void)stream_add(has_category, index);
    }
    for (uint32_t index = 0; index < scripts_count; index += 1) {
        (void)stream_add(has_script, index);
    }
    const uint32_t binaries_first = all.count;
    for (uint32_t index = 0; index < BINARIES_COUNT; index += 1) {
        (void)stream_add(has_binary, index);
    }
    for (uint32_t index = 0; index < scripts_count; index += 1) {
        extensions[index] = extension_add(index);
    }
    if (all.bytes_count > UINT16_MAX) stop("too many ranges", files_version());
    char part[1024];
    (void)snprintf(part, sizeof(part),
        "// Written by `tools/unicode` from the files of Unicode %s in `data/unicode`. Do not edit "
        "it.\n#pragma once\n\n#include <stdint.h>\n\n// clang-format off\n\n"
        "// Each value of a property has its ranges in a stream. First the categories, then the\n"
        "// scripts, and then the properties that a letter has or not.\n"
        "#define UNICODE_CATEGORIES %uU\n#define UNICODE_SCRIPTS_FIRST %uU\n"
        "#define UNICODE_BINARIES_FIRST %uU\n#define UNICODE_STREAMS %uU\n"
        "#define UNICODE_GROUP_MAX %uU // Categories together.\n\n",
        files_version(), (uint32_t)CATEGORIES_COUNT, (uint32_t)CATEGORIES_COUNT, binaries_first,
        all.count, GROUP_MAX);
    output_add(to, part);
    names_output_all(to);
    output_add(to, "\n// The categories of each group, which are after the others in their names: "
                   "the first one,\n// and how many.\nstatic const uint8_t "
                   "unicode_category_groups[][2] = {\n");
    for (uint32_t index = 0; index < GROUPS_COUNT; index += 1) {
        (void)snprintf(
            part, sizeof(part), "    {%u, %u},\n", groups[index].first, groups[index].count);
        output_add(to, part);
    }
    output_add(to, "};\n\n// The stream of each script when a letter may have many of them.");
    numbers_output(
        to, "static const uint16_t unicode_script_extensions", extensions, scripts_count, 16);
    output_add(to, "\n// Where each stream starts.");
    numbers_output(
        to, "static const uint16_t unicode_stream_starts", all.starts, all.count + 1U, 12);
    output_add(to, "\n// How many letters are not of it, how many are, and so on. Each number is "
                   "in groups of 7\n// bits, first the low ones, and all but the last have the "
                   "high bit.");
    static uint32_t bytes[BYTES_MAX];
    for (uint32_t index = 0; index < all.bytes_count; index += 1) bytes[index] = all.bytes[index];
    numbers_output(to, "static const uint8_t unicode_stream_bytes", bytes, all.bytes_count, 18);
    output_add(to, "// clang-format on\n");
}

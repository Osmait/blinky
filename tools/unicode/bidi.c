#include "bidi.h"

#include "base/bidi.h"
#include "files.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct class_name {
    const char *name;
    const char *full; // The file uses these ones for what has no line of its own.
} class_name;

static const class_name class_names[BK_BIDI_CLASSES] = {
    [BK_BIDI_L] = {"L", "Left_To_Right"},
    [BK_BIDI_R] = {"R", "Right_To_Left"},
    [BK_BIDI_AL] = {"AL", "Arabic_Letter"},
    [BK_BIDI_EN] = {"EN", "European_Number"},
    [BK_BIDI_ES] = {"ES", "European_Separator"},
    [BK_BIDI_ET] = {"ET", "European_Terminator"},
    [BK_BIDI_AN] = {"AN", "Arabic_Number"},
    [BK_BIDI_CS] = {"CS", "Common_Separator"},
    [BK_BIDI_NSM] = {"NSM", "Nonspacing_Mark"},
    [BK_BIDI_BN] = {"BN", "Boundary_Neutral"},
    [BK_BIDI_B] = {"B", "Paragraph_Separator"},
    [BK_BIDI_S] = {"S", "Segment_Separator"},
    [BK_BIDI_WS] = {"WS", "White_Space"},
    [BK_BIDI_ON] = {"ON", "Other_Neutral"},
    [BK_BIDI_LRE] = {"LRE", "Left_To_Right_Embedding"},
    [BK_BIDI_LRO] = {"LRO", "Left_To_Right_Override"},
    [BK_BIDI_RLE] = {"RLE", "Right_To_Left_Embedding"},
    [BK_BIDI_RLO] = {"RLO", "Right_To_Left_Override"},
    [BK_BIDI_PDF] = {"PDF", "Pop_Directional_Format"},
    [BK_BIDI_LRI] = {"LRI", "Left_To_Right_Isolate"},
    [BK_BIDI_RLI] = {"RLI", "Right_To_Left_Isolate"},
    [BK_BIDI_FSI] = {"FSI", "First_Strong_Isolate"},
    [BK_BIDI_PDI] = {"PDI", "Pop_Directional_Isolate"},
};

typedef struct bidi_facts {
    uint32_t canonical; // The only letter that it is made of, or zero.
    uint32_t other;     // The other bracket of its pair, or zero.
    uint8_t kind;
    bool is_open;
} bidi_facts;

static bidi_facts facts[POINTS];

static uint8_t class_find(const char *name) {
    for (size_t index = 0; index < BK_BIDI_CLASSES; index += 1) {
        const class_name *found = &class_names[index];
        if (strcmp(name, found->name) == 0 || strcmp(name, found->full) == 0) {
            return (uint8_t)index;
        }
    }
    stop("an unknown class of UAX #9", name);
}

static void use_class(const record *used) {
    const uint8_t kind = class_find(used->fields[0]);
    for (uint32_t point = used->first; point <= used->last; point += 1) {
        facts[point].kind = kind;
    }
}

// The two files say the class of a letter, and have to agree.
static void use_data(char *fields[FIELDS_MAX], uint32_t count) {
    if (count < 15U) stop("a line of UnicodeData.txt is short", fields[0]);
    uint32_t point[SPECIAL_LETTERS_MAX];
    if (points_parse(fields[0], point) != 1U) stop("a bad code point", fields[0]);
    if (facts[point[0]].kind != class_find(fields[4])) stop("two classes of UAX #9", fields[0]);
    // Only what is made of one letter: `<` starts the ones that are not the same letter, and a
    // space is between two.
    if (fields[5][0] == '\0' || strpbrk(fields[5], "< ") != NULL) return;
    uint32_t made[SPECIAL_LETTERS_MAX];
    if (points_parse(fields[5], made) == 1U) facts[point[0]].canonical = made[0];
}

static void use_bracket(const record *used) {
    uint32_t other[SPECIAL_LETTERS_MAX];
    if (points_parse(used->fields[0], other) != 1U) stop("a bad bracket", used->fields[0]);
    const bool is_open = strcmp(used->fields[1], "o") == 0;
    if (!is_open && strcmp(used->fields[1], "c") != 0) stop("a bad bracket", used->fields[1]);
    if (facts[used->first].kind != BK_BIDI_ON) stop("a bracket with a class", used->fields[0]);
    facts[used->first].other = other[0];
    facts[used->first].is_open = is_open;
}

void bidi_read(const char *folder) {
    missing_visit(folder, "DerivedBidiClass.txt", use_class);
    file_visit(folder, "DerivedBidiClass.txt", use_class);
    fields_visit(folder, "UnicodeData.txt", use_data);
    file_visit(folder, "BidiBrackets.txt", use_bracket);
}

uint16_t bidi_class_of(uint32_t point) {
    return facts[point].kind;
}

void bidi_output_brackets(output *to) {
    char part[128];
    output_add(to,
        "\n// Each bracket, the one that opens its pair, and whether it is that one. Two "
        "that are the same\n// letter for Unicode have the same number.\n"
        "static const uint32_t unicode_bidi_brackets[][3] = {\n");
    for (uint32_t point = 0; point < POINTS; point += 1) {
        const bidi_facts *fact = &facts[point];
        if (fact->other == 0) continue;
        if (facts[fact->other].other != point) stop("a bracket without its pair", files_version());
        const uint32_t open = fact->is_open ? point : fact->other;
        const uint32_t key = facts[open].canonical == 0 ? open : facts[open].canonical;
        (void)snprintf(part, sizeof(part), "    {0x%X, 0x%X, %d},\n", point, key, fact->is_open);
        output_add(to, part);
    }
    output_add(to, "};\n");
}

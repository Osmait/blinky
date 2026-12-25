#include "promise.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct sample {
    bool is_kept;
    const char *old;
    const char *now;
} sample;

#define GROWS "typedef struct blk_a {\n    uint32_t size;\n    uint32_t b;\n"
#define FIXED "typedef struct blk_a {\n    uint32_t b;\n    uint32_t c;\n"
#define TIGHT "typedef struct blk_a {uint32_t size;uint32_t b;"
#define END "} blk_a;\n"
#define GUARD "#ifndef BLINKY_H\n#define BLINKY_H\n"
#define UNSTABLE_PART "#if defined(BLK_UNSTABLE) && !defined(X)\n"

static const sample samples[] = {
    {true, "int32_t a(void);\n", "int32_t a(void);\n"},
    {true, "int32_t a(void); // One.\n", "/* Two. */ int32_t\n    a(void);\nint32_t b(void);\n"},
    {false, "int32_t a(void);\n", "int32_t b(void);\n"},
    {false, "int32_t a(void);\n", "int64_t a(void);\n"},
    {false, "int32_t a(void);\n", "int32_t a(uint32_t b);\n"},
    {false, "int32_t a(void);\n", "// int32_t a(void);\n"},
    {false, "int32_t a(void);\n", UNSTABLE_PART "int32_t a(void);\n#endif\n"},
    {true, UNSTABLE_PART "int32_t a(void);\n#endif\n", ""},
    {true, "#define BLK_A 1U // One.\n", "#define BLK_B 2U\n#define BLK_A 1U\n"},
    {false, "#define BLK_A 1U\n", "#define BLK_A 2U\n"},
    {false, "#define BLK_A 1U\n", "#define BLK_B 1U\n"},
    {true, "#define BLK_VERSION_MINOR 9\n", "#define BLK_VERSION_MINOR 10\n"},
    {false, "typedef uint32_t (*blk_f)(void);\n", "typedef uint64_t (*blk_f)(void);\n"},
    {true, GROWS END, GROWS "    uint32_t c;\n    uint32_t d;\n" END},
    {true, GROWS "    uint32_t reserved;\n" END, GROWS "    uint32_t c;\n" END},
    {false, GROWS "    uint32_t reserved;\n" END, GROWS "    uint64_t c;\n" END},
    {false, GROWS "    uint32_t reserved;\n" END, GROWS "    uint32_t c[2];\n" END},
    {false, GROWS "    uint32_t reserved;\n" END, GROWS END},
    {false, GROWS "    uint32_t c;\n" END, GROWS "    uint32_t d;\n" END},
    {false, GROWS "    uint32_t c;\n" END, GROWS "    uint32_t d;\n    uint32_t c;\n" END},
    {true, FIXED END, FIXED END},
    {false, FIXED END, FIXED "    uint32_t d;\n" END},
    {false, FIXED END, "typedef struct blk_b {\n    uint32_t b;\n} blk_b;\n"},
    // As nobody formats it: no space says where a field starts.
    {true, TIGHT "}blk_a;\n", TIGHT "uint32_t c;}blk_a;\n"},
    {false, TIGHT "uint32_t c;}blk_a;\n", TIGHT "}blk_a;\n"},
    {true, "typedef struct blk_a {} blk_a;\n", "typedef struct blk_a {} blk_a;\n"},
    {false, "typedef struct blk_a {} blk_a;\n", TIGHT "}blk_a;\n"},
    // What an app gets does not depend on what it defines, nor changes in the middle.
    {false, "int32_t a(void);\n", "#if 0\nint32_t a(void);\n#endif\n"},
    {false, "int32_t a(void);\n", "#ifdef BLK_UNSTABLE\nint32_t a(void);\n#endif\n"},
    {false, "int32_t a(void);\n", "# if 0\nint32_t a(void);\n# endif\n"},
    {false, "#define BLK_A 1U\n", "#define BLK_A 1U\n#undef BLK_A\n#define BLK_A 2U\n"},
    {false, "#define BLK_A 1U\n", "#ifdef X\n#define BLK_A 1U\n#else\n#define BLK_A 2U\n#endif\n"},
    {false, FIXED END, "#pragma pack(1)\n" FIXED END},
    {true, "int32_t a(void);\n", GUARD "#include <stdint.h>\nint32_t a(void);\n#endif\n"},
    {true, "#ifdef __cplusplus\nextern \"C\" {\n#endif\nint32_t a(void);\n", "int32_t a(void);\n"},
};

uint32_t promise_samples(void) {
    uint32_t wrong = 0;
    for (size_t index = 0; index < sizeof(samples) / sizeof(samples[0]); index += 1) {
        const bool is_kept = promise_broken(samples[index].old, samples[index].now) == 0;
        if (is_kept == samples[index].is_kept) continue;
        (void)fprintf(stderr, "sample %u was judged wrong\n", (uint32_t)index);
        wrong += 1;
    }
    return wrong;
}

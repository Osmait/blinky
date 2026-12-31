// The rules of this repository that no compiler checks. `docs/STYLE.md` explains each one.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define TIDY_TEXT_SIZE_BYTES_MAX (1U << 20U)
#define TIDY_PATH_SIZE_BYTES_MAX 512U
#define TIDY_FINDING_COUNT_MAX 256U

typedef struct tidy_finding {
    const char *rule;
    uint32_t line; // Zero when it is about the whole file.
    char path[TIDY_PATH_SIZE_BYTES_MAX];
} tidy_finding;

typedef struct tidy_report {
    tidy_finding findings[TIDY_FINDING_COUNT_MAX];
    uint32_t count;
} tidy_report;

typedef struct tidy_file {
    const char *path; // From the root of the repository, with `/`.
    const char *text; // Ends in zero.
} tidy_file;

/// Stops the program when the report is full.
void tidy_report_add(tidy_report *report, const char *rule, const char *path, uint32_t line);

/// Whether some rule looks at what a file has inside. The other ones are not read: they may be of
/// any size and of any kind.
bool tidy_file_has_rules(const char *path);

/// The rules about one file.
void tidy_file_check(tidy_report *report, const tidy_file *file);

/// The rules about the place of a file: whether the build uses it and whether it has a test.
/// `build` is the text of the files of CMake that name sources.
void tidy_place_check(
    tidy_report *report, const char *path, const char *build, bool (*exists)(const char *path));

/// Whether the files that a page names in its links are there.
void tidy_links_check(tidy_report *report, const tidy_file *file, bool (*exists)(const char *path));

/// Whether what others made is in the inventory. `inventory` is `THIRD_PARTY_NOTICES.md`.
void tidy_dependency_check(tidy_report *report, const char *path, const char *inventory);

/// Every rule against an example that breaks it. Returns how many examples went wrong.
uint32_t tidy_samples_check(void);

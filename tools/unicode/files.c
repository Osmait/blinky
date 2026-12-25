#include "files.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PATH_SIZE_BYTES_MAX 4096U
#define LINE_SIZE_BYTES_MAX 1024U

static char version[32];

const char *files_version(void) {
    return version;
}

_Noreturn void stop(const char *reason, const char *detail) {
    (void)fprintf(stderr, "unicode: %s: %s\n", reason, detail);
    exit(EXIT_FAILURE);
}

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
    // Only blanks go between the range and its first field.
    const char *separator = strchr(line, ';');
    const bool is_whole = end + strspn(end, " \t") == separator;
    if (!is_whole || parsed->last < parsed->first || parsed->last >= POINTS) {
        stop("a bad range", line);
    }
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
    if (version[0] == '\0') (void)memcpy(version, found, length + 1U);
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

uint32_t points_parse(const char *text, uint32_t points[SPECIAL_LETTERS_MAX]) {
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

void fields_visit(const char *folder, const char *name, fields_use use) {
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

// Calls `use` for each line that starts with `prefix`, without it.
static void records_visit(
    const char *folder, const char *name, const char *prefix, record_use use) {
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
        if (strncmp(line, prefix, strlen(prefix)) != 0) continue;
        record parsed;
        if (!record_parse(&line[strlen(prefix)], &parsed)) continue;
        use(&parsed);
        records += 1;
    }
    if (ferror(file) != 0 || records == 0) stop("cannot read", path);
    (void)fclose(file);
}

void file_visit(const char *folder, const char *name, record_use use) {
    records_visit(folder, name, "", use);
}

// As `# @missing: 0590..05FF; Right_To_Left`.
void missing_visit(const char *folder, const char *name, record_use use) {
    records_visit(folder, name, "# @missing: ", use);
}

void output_add(output *to, const char *text) {
    const size_t length = strlen(text);
    if (to->length + length >= sizeof(to->text)) stop("the table is too long", version);
    (void)memcpy(&to->text[to->length], text, length + 1U);
    to->length += length;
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

void table_finish(const char *path, const output *table, bool is_check) {
    if (!is_check) {
        file_write(path, table);
    } else if (!file_is_equal(path, table)) {
        stop("it is not what the files of Unicode give. Run the target `unicode_tables`", path);
    }
}

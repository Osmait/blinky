// Writes what the packages of other languages have from the headers, or says if it is old.
//
// Usage: bindings [--check] ROOT PACKAGES [HEADER]
//
// `HEADER` is read after the ones of `ROOT`: it is for the samples that have to be refused.
#include "bindings.h"

#include "base/assert.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PATH_SIZE_BYTES_MAX 4096U
#define ITEMS_MAX 2048U
#define KOTLIN "kotlin/src/main/kotlin/io/github/osmait/blinky/"

_Noreturn void bind_stop(const char *reason, const char *detail) {
    (void)fprintf(stderr, "bindings: %s: %.*s\n", reason, (int)strcspn(detail, "\n"), detail);
    exit(EXIT_FAILURE);
}

void bind_add_bytes(bind_output *self, const char *text, size_t bytes) {
    BK_ASSERT(text != NULL);
    if (self->used + bytes >= sizeof(self->text)) bind_stop("a file is too long", text);
    (void)memcpy(&self->text[self->used], text, bytes);
    self->used += bytes;
    self->text[self->used] = '\0';
}

void bind_add(bind_output *self, const char *text) {
    bind_add_bytes(self, text, strlen(text));
}

void bind_add_number(bind_output *self, int64_t number) {
    char digits[32];
    const int length = snprintf(digits, sizeof(digits), "%lld", (long long)number);
    BK_ASSERT(length > 0);
    bind_add_bytes(self, digits, (size_t)length);
}

// Files -------------------------------------------------------------------------------------------

static void path_join(char *path, const char *folder, const char *name) {
    const int length = snprintf(path, PATH_SIZE_BYTES_MAX, "%s/%s", folder, name);
    if (length < 0 || (size_t)length >= PATH_SIZE_BYTES_MAX) bind_stop("a path is too long", name);
}

// NULL if there is no such file. It is good until the next call.
static const char *file_read(const char *folder, const char *name) {
    static char text[BIND_OUTPUT_MAX];
    char path[PATH_SIZE_BYTES_MAX];
    path_join(path, folder, name);
    FILE *file = fopen(path, "rb");
    if (file == NULL) return NULL;
    const size_t bytes = fread(text, 1, sizeof(text) - 1U, file);
    if (ferror(file) != 0 || fclose(file) != 0) bind_stop("cannot read", path);
    if (bytes == sizeof(text) - 1U) bind_stop("a file is too long", path);
    text[bytes] = '\0';
    return text;
}

static void file_finish(
    const char *folder, const char *name, const bind_output *self, bool is_check) {
    const char *before = file_read(folder, name);
    // One that is the same keeps its date.
    if (before != NULL && strcmp(before, self->text) == 0) return;
    if (is_check) {
        bind_stop("it is not what the headers say, build the target `bindings_write`", name);
    }
    char path[PATH_SIZE_BYTES_MAX];
    path_join(path, folder, name);
    FILE *file = fopen(path, "wb");
    if (file == NULL) bind_stop("cannot write", path);
    const bool is_written = fwrite(self->text, 1, self->used, file) == self->used;
    if (fclose(file) != 0 || !is_written) bind_stop("cannot write", path);
}

typedef void (*writer)(bind_output *self, const bind_item *items, uint32_t count);

// What goes before the declarations of a file is written by a person.
typedef struct part {
    const char *file;
    const char *start;
    writer write;
} part;

int main(int argument_count, char **arguments) {
    static const char *const headers[] = {"include/blinky.h", "include/blinky_large.h",
        "include/blinky_lsp.h", "include/blinky_together.h", "include/blinky_vim.h"};
    static const part parts[] = {
        {"python/src/blinky/_declarations.py",
            "\"\"\"Written by `tools/bindings` from `include/`. Do not edit it.\"\"\"\n\n"
            "# ruff: noqa\n# fmt: off\nfrom ctypes import *\n\n"
            "from ._library import _declare, _Struct\n\n",
            bind_python_raw},
        {"python/src/blinky/_names.py",
            "\"\"\"Written by `tools/bindings` from `include/blinky.h`. Do not edit it.\"\"\"\n\n"
            "from enum import IntEnum, IntFlag\n",
            bind_python_names},
        {KOTLIN "Names.kt",
            "// Written by `tools/bindings` from `include/blinky.h`. Do not edit it.\n"
            "package io.github.osmait.blinky\n",
            bind_kotlin_names},
        {KOTLIN "Raw.kt",
            "// Written by `tools/bindings` from `include/`. Do not edit it.\n"
            "@file:Suppress(\"ktlint\")\n\npackage io.github.osmait.blinky\n\n",
            bind_kotlin_raw},
        {KOTLIN "RawStructs.kt",
            "// Written by `tools/bindings` from `include/`. Do not edit it.\n"
            "@file:Suppress(\"ktlint\", \"ClassName\")\n\npackage io.github.osmait.blinky\n",
            bind_kotlin_structs},
        {"kotlin/native/raw.c",
            "// Written by `tools/bindings` from `include/`. Do not edit it.\n"
            "// clang-format off\n"
            "#include \"native.h\"\n#include \"raw.h\"\n\n#define BLK_UNSTABLE\n#include "
            "<blinky.h>\n"
            "#include <blinky_large.h>\n#include <blinky_lsp.h>\n#include <blinky_together.h>\n"
            "#include <blinky_vim.h>\n\n#include <jni.h>\n\n#include <stddef.h>\n"
            "#include <stdint.h>\n\n",
            bind_kotlin_native},
    };
    static bind_item items[ITEMS_MAX];
    static bind_output output;
    const bool is_check = argument_count > 1 && strcmp(arguments[1], "--check") == 0;
    const int first = is_check ? 2 : 1;
    const int given = argument_count - first;
    if (given != 2 && given != 3) bind_stop("usage", "bindings [--check] ROOT PACKAGES [HEADER]");
    const char *root = arguments[first];
    const char *packages = arguments[first + 1];
    uint32_t count = 0;
    for (size_t index = 0; index < sizeof(headers) / sizeof(headers[0]); index += 1) {
        const char *header = file_read(root, headers[index]);
        if (header == NULL) bind_stop("cannot read", headers[index]);
        const uint32_t before = count;
        count = bind_read(header, items, count, ITEMS_MAX);
        for (uint32_t item = before; item < count; item += 1) items[item].header = (uint32_t)index;
    }
    if (given == 3) {
        const char *header = file_read(".", arguments[first + 2]);
        if (header == NULL) bind_stop("cannot read", arguments[first + 2]);
        count = bind_read(header, items, count, ITEMS_MAX);
    }
    for (size_t index = 0; index < sizeof(parts) / sizeof(parts[0]); index += 1) {
        output.used = 0;
        bind_add(&output, parts[index].start);
        parts[index].write(&output, items, count);
        file_finish(packages, parts[index].file, &output, is_check);
    }
    return EXIT_SUCCESS;
}

// Writes the raw declarations of `rust/` from the headers, or says if they are old.
//
// Usage: rust_declarations [--check] ROOT CRATES
#include "rust.h"

#include "base/assert.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PATH_SIZE_BYTES_MAX 4096U
#define FIRST "// Written by `tools/rust` from "
#define BEFORE "# The languages, written by `tools/rust`.\n"
#define AFTER "# The end of the languages.\n"

_Noreturn void rust_stop(const char *reason, const char *detail) {
    (void)fprintf(stderr, "rust: %s: %.*s\n", reason, (int)strcspn(detail, "\n"), detail);
    exit(EXIT_FAILURE);
}

void rust_add_bytes(rust_output *self, const char *text, size_t bytes) {
    BK_ASSERT(text != NULL);
    if (self->used + bytes >= sizeof(self->text)) rust_stop("a file is too long", text);
    (void)memcpy(&self->text[self->used], text, bytes);
    self->used += bytes;
    self->text[self->used] = '\0';
}

void rust_add(rust_output *self, const char *text) {
    rust_add_bytes(self, text, strlen(text));
}

// Files -------------------------------------------------------------------------------------------

static void path_join(char *path, const char *folder, const char *name) {
    const int length = snprintf(path, PATH_SIZE_BYTES_MAX, "%s/%s", folder, name);
    if (length < 0 || (size_t)length >= PATH_SIZE_BYTES_MAX) rust_stop("a path is too long", name);
}

static bool file_exists(const char *folder, const char *name) {
    char path[PATH_SIZE_BYTES_MAX];
    path_join(path, folder, name);
    FILE *file = fopen(path, "rb");
    return file != NULL && fclose(file) == 0;
}

static const char *file_read(const char *folder, const char *name) {
    static char text[RUST_TEXT_BYTES_MAX];
    char path[PATH_SIZE_BYTES_MAX];
    path_join(path, folder, name);
    FILE *file = fopen(path, "rb");
    if (file == NULL) rust_stop("cannot read", path);
    const size_t bytes = fread(text, 1, sizeof(text) - 1U, file);
    if (ferror(file) != 0 || fclose(file) != 0) rust_stop("cannot read", path);
    if (bytes == sizeof(text) - 1U) rust_stop("a file is too long", path);
    text[bytes] = '\0';
    return text;
}

static void file_finish(
    const char *folder, const char *name, const rust_output *self, bool is_check) {
    if (is_check) {
        if (strcmp(file_read(folder, name), self->text) == 0) return;
        rust_stop("it is not what the headers say, build the target `rust_raw`", name);
    }
    // One that is the same keeps its date, or cargo compiles all of the C again.
    if (file_exists(folder, name) && strcmp(file_read(folder, name), self->text) == 0) return;
    char path[PATH_SIZE_BYTES_MAX];
    path_join(path, folder, name);
    FILE *file = fopen(path, "wb");
    if (file == NULL) rust_stop("cannot write", path);
    const bool is_written = fwrite(self->text, 1, self->used, file) == self->used;
    if (fclose(file) != 0 || !is_written) rust_stop("cannot write", path);
}

// One file of each header.
typedef struct part {
    const char *header;
    const char *file;
    const char *uses;
} part;

static void part_write(const part *self, const char *root, const char *crates, bool is_check) {
    static rust_output output;
    static rust_output commands;
    output.used = 0;
    commands.used = 0;
    const bool is_core = strcmp(self->header, "include/blinky.h") == 0;
    rust_add(&output, FIRST "`");
    rust_add(&output, self->header);
    rust_add(&output, "`. Do not edit it.\n");
    rust_add(&output, self->uses);
    const char *header = file_read(root, self->header);
    if (strcmp(self->file, "blinky-sys/src/grammars.rs") == 0) {
        rust_grammars(&output, header);
    } else {
        rust_add(&commands, FIRST "`include/blinky.h`. Do not edit it.\n\n"
                                  "/// The commands of an editor. Each one is a command of Monaco, "
                                  "which its comment names.\n"
                                  "#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]\n"
                                  "#[repr(u32)]\n#[non_exhaustive]\npub enum Do {\n");
        rust_header(&output, is_core ? &commands : NULL, header);
        rust_add(&commands, "}\n");
        if (is_core) rust_commands_end(&commands);
    }
    file_finish(crates, self->file, &output, is_check);
    if (is_core) file_finish(crates, "blinky/src/commands.rs", &commands, is_check);
}

// The features are a part of a manifest that a person writes.
static void manifest_write(const char *root, const char *crates, const char *name, bool is_check) {
    static rust_output output;
    static rust_output features;
    output.used = 0;
    features.used = 0;
    rust_features(&features, file_read(root, "grammars/blinky_grammars.h"),
        strcmp(name, "blinky-sys/Cargo.toml") == 0);
    const char *manifest = file_read(crates, name);
    const char *start = strstr(manifest, BEFORE);
    const char *end = strstr(manifest, AFTER);
    if (start == NULL || end == NULL || end < start) rust_stop("no place for the languages", name);
    rust_add_bytes(&output, manifest, (size_t)(start - manifest) + strlen(BEFORE));
    rust_add(&output, features.text);
    rust_add(&output, end);
    file_finish(crates, name, &output, is_check);
}

int main(int argument_count, char **arguments) {
    static const part parts[] = {
        {"include/blinky.h", "blinky-sys/src/core.rs", "use crate::prelude::*;\n\n"},
        {"include/blinky_large.h", "blinky-sys/src/large.rs", "use crate::prelude::*;\n\n"},
        {"include/blinky_lsp.h", "blinky-sys/src/lsp.rs", "use crate::prelude::*;\n\n"},
        {"include/blinky_together.h", "blinky-sys/src/together.rs", "use crate::prelude::*;\n\n"},
        {"include/blinky_vim.h", "blinky-sys/src/vim.rs", "use crate::prelude::*;\n\n"},
        {"grammars/blinky_grammars.h", "blinky-sys/src/grammars.rs",
            "use crate::core::blk_grammar;\nuse alloc::vec::Vec;\n\n"},
    };
    const bool is_check = argument_count == 4 && strcmp(arguments[1], "--check") == 0;
    if (argument_count != 3 && !is_check) {
        rust_stop("usage", "rust_declarations [--check] ROOT CRATES");
    }
    const char *root = arguments[argument_count - 2];
    const char *crates = arguments[argument_count - 1];
    for (size_t index = 0; index < sizeof(parts) / sizeof(parts[0]); index += 1) {
        part_write(&parts[index], root, crates, is_check);
    }
    manifest_write(root, crates, "blinky-sys/Cargo.toml", is_check);
    manifest_write(root, crates, "blinky/Cargo.toml", is_check);
    return EXIT_SUCCESS;
}

// The smallest app: it changes every tab of a file for four spaces, and can undo it.
//
// Usage: outside FILE
#include <blinky.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void *app_allocate(void *context, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    return aligned_alloc((size_t)alignment_bytes,
        (size_t)((size_bytes + alignment_bytes - 1U) / alignment_bytes * alignment_bytes));
}

static void app_release(
    void *context, void *memory, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    (void)size_bytes;
    (void)alignment_bytes;
    free(memory);
}

static void check(blk_result result, const char *what) {
    if (result == BLK_OK) return;
    (void)fprintf(stderr, "%s: %d\n", what, (int)result);
    exit(EXIT_FAILURE);
}

static void text_print(const blk_text *text, const blk_document_info *info) {
    blk_save save = {.size = sizeof(save), .newline = info->newline};
    uint8_t part[4096];
    uint64_t size = 0;
    do {
        check(blk_text_save(text, &save, part, sizeof(part), &size), "save");
        (void)fwrite(part, 1, (size_t)size, stdout);
    } while (size > 0);
}

int main(int argc, char **argv) {
    if (argc != 2) return EXIT_FAILURE;
    static uint8_t file_text[1 << 20];
    FILE *file = fopen(argv[1], "rb");
    if (file == NULL) return EXIT_FAILURE;
    const size_t file_bytes = fread(file_text, 1, sizeof(file_text), file);
    (void)fclose(file);

    blk_document *document = NULL;
    const blk_document_options options = {
        .size = sizeof(options),
        .allocator = {.allocate = app_allocate, .release = app_release},
        .text = file_text,
        .text_bytes = file_bytes,
        .text_bytes_max = 4U * sizeof(file_text),
    };
    check(blk_document_create(&options, &document), "open");

    // Going on where the last one was, because each change moves what is after it.
    uint64_t from = 0;
    uint32_t count = 0;
    for (;;) {
        const blk_text *text = blk_document_text(document);
        const blk_search_options wanted = {
            .size = sizeof(wanted),
            .pattern = (const uint8_t *)"\t",
            .pattern_bytes = 1,
            .start = from,
            .end = blk_text_end(text).byte,
        };
        blk_search search;
        blk_match match;
        check(blk_search_open(text, &wanted, &search), "search");
        if (blk_search_next(&search, UINT32_MAX, &match) != BLK_SEARCH_FOUND) break;
        const blk_edit edit = {.start = match.start,
            .end = match.end,
            .text = (const uint8_t *)"    ",
            .text_bytes = 4};
        const blk_command command = {.size = sizeof(command),
            .flags = count > 0 ? BLK_COMMAND_CONTINUES : 0U,
            .edits = &edit,
            .count = 1};
        check(blk_document_edit(document, &command, NULL), "edit");
        from = match.start + 4U;
        count += 1;
    }
    blk_document_info info = {.size = sizeof(info)};
    check(blk_document_info_get(document, &info), "info");
    (void)printf("%u tabs\n", (unsigned)count);
    text_print(blk_document_text(document), &info);
    if (count > 0) check(blk_document_undo(document, NULL), "undo");
    text_print(blk_document_text(document), &info);
    check(blk_document_destroy(document), "close");
    return EXIT_SUCCESS;
}

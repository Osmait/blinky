// The smallest client of a language server: it starts one that is not there, and says how it would.
#define BLK_UNSTABLE
#include <blinky_lsp.h>

#include <stdio.h>
#include <stdlib.h>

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

int main(void) {
    const blk_lsp_options options = {
        .size = sizeof(options), .allocator = {.allocate = app_allocate, .release = app_release}};
    blk_lsp *lsp = NULL;
    if (blk_lsp_create(&options, &lsp) != BLK_OK) return EXIT_FAILURE;
    const blk_lsp_start start = {.size = sizeof(start)};
    if (blk_lsp_start_server(lsp, &start) != BLK_OK) return EXIT_FAILURE;
    uint32_t bytes = 0;
    const uint8_t *pending = blk_lsp_pending(lsp, &bytes);
    if (bytes < 16) return EXIT_FAILURE;
    (void)fwrite(pending, 1, 15, stdout);
    blk_lsp_destroy(lsp);
    return EXIT_SUCCESS;
}

// Breaks a rule on purpose. `cmake/web.cmake` checks that it is rejected, once for each name.
// What the layer of the web does wrong with the memory of its heap, which is one array for the
// system: it reads the command of an editor that was closed, or writes after the end of a block.
#include "web/check.h"
#include "web/heap.h"
#include "web/module.h"
#include "web/web.h"

#include <blinky.h>

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define MEMORY_BYTES (256U << 20U)

static alignas(WEB_HEAP_UNIT) uint8_t memory[MEMORY_BYTES];
static uint64_t memory_used;

void web_fail(const char *condition, const char *file, uint32_t line) {
    (void)condition;
    (void)file;
    (void)line;
    exit(EXIT_FAILURE);
}

void *web_memory_base(void) {
    return memory;
}

bool web_memory_grow(void *context, uint64_t bytes) {
    (void)context;
    if (bytes > MEMORY_BYTES - memory_used) return false;
    memory_used += bytes;
    return true;
}

void web_measure(const web_editor *editor, blk_letter_width *letters, uint32_t count) {
    (void)editor;
    (void)letters;
    (void)count;
}

static uint32_t closed_editor(void) {
    web_document *document = web_document_open((const uint8_t *)"a", 1, BLK_LANGUAGE_UNKNOWN);
    if (document == NULL) return 0;
    web_editor *editor = web_editor_open(document, 0);
    if (editor == NULL) return 0;
    volatile blk_editor_command *command = web_editor_command(editor);
    command->kind = BLK_DO_TYPE;
    web_editor_close(editor);
    return command->kind;
}

// In the last bytes of its unit, which nobody else has.
static uint32_t past_end(void) {
    volatile uint8_t *block = web_take(100);
    block[99] = 1;
    block[100] = 1;
    return block[99];
}

int main(int count, char **names) {
    if (count != 2 || web_start() != BLK_OK) return EXIT_FAILURE;
    const uint32_t found = strcmp(names[1], "editor") == 0 ? closed_editor() : past_end();
    return found == 0 ? EXIT_FAILURE : EXIT_SUCCESS;
}

#include "module.h"

#include "check.h"
#include "heap.h"
#include "web.h"

#include <blinky.h>
#include <blinky_grammars.h>

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GRAMMARS_MAX 256U

// A module is one thread, and the page has one of each thing.
web_module web;
static web_heap heap;
static alignas(16) uint8_t buffer[WEB_BUFFER_BYTES];

static void *heap_allocate(void *context, uint64_t size_bytes, uint64_t alignment_bytes) {
    WEB_CHECK(alignment_bytes <= WEB_HEAP_UNIT);
    return web_heap_take(context, size_bytes);
}

static void heap_release(
    void *context, void *memory, uint64_t size_bytes, uint64_t alignment_bytes) {
    WEB_CHECK(alignment_bytes <= WEB_HEAP_UNIT);
    web_heap_give(context, memory, size_bytes);
}

static _Noreturn void core_failed(
    void *context, const char *condition, const char *file, uint32_t line) {
    (void)context;
    web_fail(condition, file, line);
}

// All of them, or the ones that `BLK_WEB_LANGUAGES` of CMake names: the others are not in the
// module.
static uint32_t grammars_take(const blk_grammar **grammars) {
#if defined(WEB_GRAMMARS)
    static const blk_grammar *(*const gives[])(void) = {WEB_GRAMMARS};
    _Static_assert(sizeof(gives) / sizeof(gives[0]) <= GRAMMARS_MAX, "there is room for them");
    const uint32_t count = sizeof(gives) / sizeof(gives[0]);
    for (uint32_t index = 0; index < count; index += 1) grammars[index] = gives[index]();
    return count;
#else
    const uint32_t count = blk_grammars_all(grammars, GRAMMARS_MAX);
    WEB_CHECK(count <= GRAMMARS_MAX);
    return count;
#endif
}

blk_result WEB_EXPORT(web_start)(void) {
    WEB_CHECK(web.languages == NULL);
    blk_failure_handler_set(core_failed, NULL);
    heap = web_heap_open(web_memory_base(), web_memory_grow, NULL);
    web.allocator = (blk_allocator){
        .context = &heap, .allocate = heap_allocate, .release = heap_release};
    const blk_grammar *grammars[GRAMMARS_MAX];
    web.languages_count = grammars_take(grammars);
    WEB_CHECK(web.languages_count <= GRAMMARS_MAX);
    return blk_languages_create(&web.allocator, grammars, web.languages_count, &web.languages);
}

double *WEB_EXPORT(web_numbers)(void) {
    return web.numbers;
}

uint8_t *WEB_EXPORT(web_buffer)(void) {
    return buffer;
}

void *WEB_EXPORT(web_take)(uint32_t bytes) {
    return web_heap_take(&heap, bytes);
}

void WEB_EXPORT(web_give)(void *block, uint32_t bytes) {
    web_heap_give(&heap, block, bytes);
}

void *web_new(uint64_t bytes) {
    void *block = web_heap_take(&heap, bytes);
    if (block != NULL) (void)__builtin_memset(block, 0, (size_t)bytes);
    return block;
}

void WEB_EXPORT(web_memory)(void) {
    web.numbers[0] = (double)heap.used_bytes;
    web.numbers[1] = (double)heap.size_bytes;
}

uint32_t WEB_EXPORT(web_layout)(char *text, uint32_t text_bytes) {
    return (uint32_t)blk_layout_json(text, text_bytes);
}

// Languages ---------------------------------------------------------------------------------------

uint32_t WEB_EXPORT(web_language)(const uint8_t *name, uint32_t name_bytes) {
    uint32_t language = BLK_LANGUAGE_UNKNOWN;
    const blk_result result = blk_language_find(web.languages, name, name_bytes, &language);
    return result == BLK_OK ? language : BLK_LANGUAGE_UNKNOWN;
}

uint32_t WEB_EXPORT(web_language_of_file)(const uint8_t *path, uint32_t path_bytes,
    const uint8_t *first_line, uint32_t first_line_bytes) {
    uint32_t language = BLK_LANGUAGE_UNKNOWN;
    if (web.lexer == NULL &&
        blk_lexer_create(&web.allocator, web.languages, &web.lexer) != BLK_OK) {
        web.lexer = NULL;
        return BLK_LANGUAGE_UNKNOWN;
    }
    const blk_result result = blk_lexer_language_of_file(
        web.lexer, path, path_bytes, first_line, first_line_bytes, &language);
    return result == BLK_OK ? language : BLK_LANGUAGE_UNKNOWN;
}

uint32_t WEB_EXPORT(web_languages_count)(void) {
    return web.languages_count;
}

const uint8_t *WEB_EXPORT(web_language_name)(uint32_t language) {
    const uint8_t *name = NULL;
    uint64_t name_bytes = 0;
    if (blk_language_name(web.languages, language, &name, &name_bytes) != BLK_OK) name_bytes = 0;
    web.numbers[0] = (double)name_bytes;
    return name;
}

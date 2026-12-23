// The methods of the protocol, by the number that `blinky_lsp.h` gives them.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define BK_LSP_METHODS_COUNT 95U

typedef enum bk_lsp_from {
    BK_LSP_FROM_CLIENT,
    BK_LSP_FROM_SERVER,
    BK_LSP_FROM_BOTH,
} bk_lsp_from;

typedef struct bk_lsp_method {
    char name[48];
    char capability[56]; // Where a server says that it has it, with points. It may be empty.
    bk_lsp_from from;
    bool is_request;
    uint8_t reserved[3];
} bk_lsp_method;

/// `method` is less than BK_LSP_METHODS_COUNT.
const bk_lsp_method *bk_lsp_method_get(uint32_t method);

/// The number of a name, or BK_LSP_METHODS_COUNT if the protocol has none.
uint32_t bk_lsp_method_find(const uint8_t *name, uint32_t name_bytes);

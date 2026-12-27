// Any edits in the ten languages, one after another. A word that is read in another way is always
// in the parts that are painted again: `parts_model.h`.
#define BLK_UNSTABLE
#include "blinky_treesitter.h"

#include "treesitter/parts_model.h"

#include <stddef.h>
#include <stdint.h>

#define BYTES_OF_EDIT 4U

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    static const blk_ts_grammar *(*const grammars[])(void) = {blk_ts_grammar_cpp, blk_ts_grammar_c,
        blk_ts_grammar_go, blk_ts_grammar_javascript, blk_ts_grammar_json, blk_ts_grammar_python,
        blk_ts_grammar_rust, blk_ts_grammar_tsx, blk_ts_grammar_typescript, blk_ts_grammar_zig};
    static parts_model self;
    if (size_bytes == 0) return 0;
    // Half of them are of C++, where the same letters are read in several ways, and the text is of
    // it.
    const uint32_t which = data[0] < 128U ? 0 : data[0] % (sizeof(grammars) / sizeof(grammars[0]));
    if (!parts_open(&self, grammars[which](), parts_templates)) return 0;
    for (size_t at = 1; at + BYTES_OF_EDIT <= size_bytes; at += BYTES_OF_EDIT) {
        const uint32_t place = ((uint32_t)data[at] << 8U) | data[at + 1U];
        // Most of them take nothing away.
        const uint32_t bytes = data[at + 2U] < 160U ? 0 : data[at + 2U] - 159U;
        if (!parts_edit(&self, place, bytes, data[at + 3U] % PARTS_WORDS)) return 0;
    }
    parts_close(&self);
    return 0;
}

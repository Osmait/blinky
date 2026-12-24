// What the warnings of Blinky do not let pass, and the ones of this app do.
#define BLK_UNSTABLE
#include <blinky.h>
#include <blinky_grammars.h>
#include <blinky_lsp.h>

#include <cstdio>

#ifdef NDEBUG
#error "The assertions of the app are off"
#endif

int size_of(int number) {
    unsigned int size = number;
    return static_cast<int>(size);
}

int main() {
    const blk_grammar *grammar = blk_grammar_c();
    std::printf("%d\n", size_of(grammar->size == sizeof(blk_grammar) ? 1 : 0));
    return 0;
}

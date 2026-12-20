// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
#include <stdint.h>

static uint32_t even(uint32_t number);

static uint32_t odd(uint32_t number) {
    return number == 0 ? 0 : even(number - 1);
}

static uint32_t even(uint32_t number) {
    return number == 0 ? 1 : odd(number - 1);
}

int main(void) {
    return (int)even(2);
}

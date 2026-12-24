// Compares the bytes between the fields of a struct, that nobody wrote.
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

typedef struct cut {
    uint32_t at;
    uint64_t width;
} cut;

bool cuts_are_equal(const cut *left, const cut *right) {
    return memcmp(left, right, sizeof(*left)) == 0;
}

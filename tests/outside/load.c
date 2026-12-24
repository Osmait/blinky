// A program that loads the library while it runs, as a language does that cannot read the header.
//
// Usage: load LIBRARY
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint64_t (*layout_json)(char *buffer, uint64_t buffer_bytes);

int main(int argc, char **argv) {
    void *library = argc == 2 ? dlopen(argv[1], RTLD_NOW) : NULL;
    void *found = library == NULL ? NULL : dlsym(library, "blk_layout_json");
    if (found == NULL) {
        (void)fprintf(stderr, "%s\n", argc == 2 ? dlerror() : "load LIBRARY");
        return EXIT_FAILURE;
    }
    layout_json layout = NULL;
    (void)memcpy(&layout, &found, sizeof(layout)); // ISO C has no cast from one to the other.
    char start[12] = "";
    if (layout(start, sizeof(start) - 1U) < 1000U) return EXIT_FAILURE;
    (void)printf("%s\n", start);
    return dlclose(library) == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

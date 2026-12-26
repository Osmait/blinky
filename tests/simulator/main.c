// `simulator SEED` runs one seed, or `--count` of them from that one on, or as many as fit in
// `--seconds`. In place of a seed goes also what a failure prints, or `--bytes` and a file of the
// fuzzer. With `--say` it prints each action, and does not go to another process.
#include "simulator/run.h"
#include "simulator/shrink.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SHRINK_SECONDS 20U
#define FILE_BYTES 8192U

typedef struct main_options {
    const char *what;
    const char *file;
    uint64_t count;
    uint64_t seconds;
    uint64_t failures; // It ends after so many.
    uint32_t shrink_seconds;
    bool is_said;
} main_options;

static int32_t main_usage(void) {
    (void)fprintf(stderr, "simulator [--say] [--count N] [--seconds N] [--failures N] [--shrink N] "
                          "SEED | \"xSETUP ACTION:NUMBER...\" | --bytes FILE\n");
    return EXIT_FAILURE;
}

static bool main_read(int argc, char **argv, main_options *options) {
    for (int32_t index = 1; index < argc; index += 1) {
        const char *name = argv[index];
        const char *value = index + 1 < argc ? argv[index + 1] : NULL;
        if (strcmp(name, "--say") == 0) {
            options->is_said = true;
            continue;
        }
        if (name[0] != '-') {
            options->what = name;
            continue;
        }
        if (value == NULL) return false;
        index += 1;
        const uint64_t number = strtoull(value, NULL, 10);
        if (strcmp(name, "--bytes") == 0) {
            options->file = value;
        } else if (strcmp(name, "--count") == 0) {
            options->count = number;
        } else if (strcmp(name, "--seconds") == 0) {
            options->seconds = number;
        } else if (strcmp(name, "--failures") == 0) {
            options->failures = number;
        } else if (strcmp(name, "--shrink") == 0) {
            options->shrink_seconds = (uint32_t)number;
        } else {
            return false;
        }
    }
    return options->what != NULL || options->file != NULL;
}

static bool main_one(const main_options *options, const sim_run *run, const char *name) {
    if (!options->is_said) return sim_run_judge(run, name, options->shrink_seconds);
    sim_run_do(run, true, NULL);
    return true;
}

static int32_t main_seeds(const main_options *options) {
    const time_t started = time(NULL);
    const uint64_t first = strtoull(options->what, NULL, 10);
    uint64_t failures = 0;
    uint64_t done = 0;
    const uint64_t count = options->seconds > 0 ? UINT64_MAX : options->count;
    for (; done < count && failures < options->failures; done += 1) {
        const uint64_t took = (uint64_t)(time(NULL) - started);
        if (options->seconds > 0 && took >= options->seconds) break;
        static sim_run run;
        char name[64];
        run = sim_run_of_seed(first + done);
        (void)snprintf(name, sizeof(name), "seed %" PRIu64, first + done);
        if (main_one(options, &run, name)) continue;
        failures += 1;
        (void)fprintf(stderr, "after %" PRIu64 " seeds and %" PRIu64 " seconds\n", done + 1U,
            (uint64_t)(time(NULL) - started));
    }
    (void)printf("%" PRIu64 " seeds, %" PRIu64 " failed\n", done, failures);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

int main(int argc, char **argv) {
    static sim_run run;
    main_options options = {.count = 1, .failures = 1, .shrink_seconds = SHRINK_SECONDS};
    if (!main_read(argc, argv, &options)) return main_usage();
    if (options.file == NULL && options.what[0] != 'x') return main_seeds(&options);
    if (options.file != NULL) {
        uint8_t bytes[FILE_BYTES];
        FILE *file = fopen(options.file, "rb");
        if (file == NULL) return main_usage();
        const size_t size = fread(bytes, 1, sizeof(bytes), file);
        (void)fclose(file);
        run = sim_run_of_bytes(bytes, size);
    } else if (!sim_run_read(&run, options.what)) {
        return main_usage();
    }
    return main_one(&options, &run, "it") ? EXIT_SUCCESS : EXIT_FAILURE;
}

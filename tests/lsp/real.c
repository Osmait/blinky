// Speaks with a real server: asks for everything that it offers about one file, writes in it at
// random, takes all of it back, and asks again. G5.3 of PLAN.md.
//
// Usage: lsp_real /FOLDER FILE LANGUAGE NAME SERVER [ARGUMENTS]. NAME is what the questions are
// about, and it is the last place of the file where it is.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/method.h"
#include "lsp/question.h"
#include "test.h"
#include "text/app.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include <string.h>

#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define BYTES_MAX (1U << 16U)
#define ANSWER_MAX (1U << 20U)
#define ITEMS_MAX 8192U

typedef struct process {
    pid_t id;
    int32_t in;
    int32_t out;
    uint8_t bytes[BYTES_MAX]; // Read and not used.
    uint32_t bytes_count;
} process;

static process server;
static app_memory memory;
static blk_lsp *lsp;

static double now(void) {
    struct timespec time = {.tv_sec = 0};
    // Its header is a private one of the system. NOLINTNEXTLINE(misc-include-cleaner)
    TEST_CHECK(clock_gettime(CLOCK_MONOTONIC, &time) == 0);
    return (double)time.tv_sec + ((double)time.tv_nsec / 1e9);
}

static void server_run(char *const *arguments, const char *folder) {
    int32_t in[2];
    int32_t out[2];
    TEST_CHECK(pipe(in) == 0 && pipe(out) == 0);
    server.id = fork();
    TEST_CHECK(server.id >= 0);
    if (server.id == 0) {
        const int32_t null = open("/dev/null", O_WRONLY | O_CLOEXEC);
        if (null < 0) _exit(127);
        const bool is_good = dup2(in[0], 0) == 0 && dup2(out[1], 1) == 1 && dup2(null, 2) == 2 &&
                             close(in[1]) == 0 && close(out[0]) == 0 && chdir(folder) == 0;
        // To run what the caller says is what this program is for.
        if (is_good)
            (void)execv(arguments[0], arguments); // NOLINT(clang-analyzer-optin.taint.GenericTaint)
        _exit(127);
    }
    TEST_CHECK(close(in[0]) == 0 && close(out[1]) == 0);
    server.in = in[1];
    server.out = out[0];
    TEST_CHECK(fcntl(server.in, F_SETFL, O_NONBLOCK) == 0);
}

// Moves bytes, both ways, until something happens.
static blk_lsp_event wait_event(double until) {
    for (;;) {
        blk_lsp_event event = {.size = sizeof(event)};
        uint64_t taken = 0;
        TEST_CHECK(blk_lsp_read(lsp, server.bytes, server.bytes_count, &taken, &event) == BLK_OK);
        server.bytes_count -= (uint32_t)taken;
        (void)memmove(server.bytes, &server.bytes[taken], server.bytes_count);
        if (event.kind != BLK_LSP_MORE) return event;
        if (now() > until) return event;
        uint32_t pending = 0;
        const uint8_t *bytes = blk_lsp_pending(lsp, &pending);
        struct pollfd files[2] = {{.fd = server.out, .events = POLLIN},
            {.fd = pending > 0 ? server.in : -1, .events = POLLOUT}};
        TEST_CHECK(poll(files, 2, 100) >= 0);
        if (((uint32_t)files[1].revents & (uint32_t)POLLOUT) != 0) {
            const ssize_t sent = write(server.in, bytes, pending);
            TEST_CHECK(sent > 0 || errno == EAGAIN);
            if (sent > 0) TEST_CHECK(blk_lsp_sent(lsp, (uint32_t)sent) == BLK_OK);
        }
        if (files[0].revents == 0) continue;
        TEST_CHECK(server.bytes_count < BYTES_MAX); // The gcc 13 of Ubuntu asks for it.
        const uint32_t room = BYTES_MAX - server.bytes_count;
        const ssize_t got = read(server.out, &server.bytes[server.bytes_count], room);
        TEST_CHECK(got >= 0);
        if (got == 0) blk_lsp_lose(lsp);
        server.bytes_count += (uint32_t)got;
    }
}

static uint32_t statuses; // That rust-analyzer told, which only does it if the app says so.

// Answers what a server may ask an app. Whether it is still working on something.
static bool attend(const blk_lsp_event *event, uint32_t *working) {
    TEST_CHECK(event->kind != BLK_LSP_LOST && event->kind != BLK_LSP_SKIPPED);
    if (event->kind == BLK_LSP_TOLD && event->method == BLK_LSP_PROGRESS) {
        const uint32_t value = blk_lsp_value_of(lsp, event->value, "value");
        blk_lsp_value kind = {.size = sizeof(kind)};
        const uint32_t node = blk_lsp_value_of(lsp, value, "kind");
        if (blk_lsp_value_get(lsp, node, &kind) != BLK_OK) return true;
        if (kind.text.text_bytes == 5) *working += 1;
        if (kind.text.text_bytes == 3 && *working > 0) *working -= 1;
        return true;
    }
    static const char status[] = "experimental/serverStatus";
    const bool is_status = event->message.text_bytes == strlen(status) &&
                           memcmp(event->message.text, status, strlen(status)) == 0;
    if (event->kind == BLK_LSP_TOLD && is_status) statuses += 1;
    if (event->kind != BLK_LSP_ASKED) return event->kind == BLK_LSP_TOLD;
    char answer[512] = "null";
    if (event->method == BLK_LSP_WORKSPACE_CONFIGURATION) {
        blk_lsp_value items = {.size = sizeof(items)};
        const uint32_t list = blk_lsp_value_of(lsp, event->value, "items");
        TEST_CHECK(blk_lsp_value_get(lsp, list, &items) == BLK_OK && items.count < 90);
        (void)strcpy(answer, "[");
        for (uint32_t index = 0; index < items.count; index += 1) {
            test_text_add(answer, sizeof(answer), index == 0 ? "null" : ",null");
        }
        test_text_add(answer, sizeof(answer), "]");
    }
    const blk_piece piece = {.text = (const uint8_t *)answer, .text_bytes = strlen(answer)};
    TEST_CHECK(blk_lsp_reply(lsp, event->request, 0, piece) == BLK_OK);
    return true;
}

// Waits for the answer of a request, as JSON. How many bytes it has, or zero if it failed.
static uint32_t answer_wait(uint32_t request, uint8_t *answer, blk_piece *why, uint32_t *value) {
    const double until = now() + 60;
    uint32_t working = 0;
    for (;;) {
        const blk_lsp_event event = wait_event(until);
        TEST_CHECK(event.kind != BLK_LSP_MORE);
        if (event.request == request && event.kind == BLK_LSP_FAILED) {
            *why = event.message;
            return 0;
        }
        if (event.request == request && event.kind == BLK_LSP_ANSWERED) {
            uint32_t bytes = 0;
            *value = event.value;
            if (event.value == BLK_LSP_NONE) return 0;
            TEST_CHECK(blk_lsp_value_json(lsp, event.value, answer, ANSWER_MAX, &bytes) == BLK_OK);
            return bytes;
        }
        TEST_CHECK(attend(&event, &working));
    }
}

// An answer of a real server is something for the core: how many things it has.
static uint32_t answer_read(uint32_t method, uint32_t value, const blk_text *text) {
    static blk_proposal proposals[ITEMS_MAX];
    static blk_lsp_item items[ITEMS_MAX];
    static blk_edit edits[ITEMS_MAX];
    static blk_reference references[ITEMS_MAX];
    static blk_symbol symbols[ITEMS_MAX];
    static uint32_t numbers[ITEMS_MAX];
    static uint8_t words[ITEMS_MAX];
    const blk_lsp_answer from = {.lsp = lsp, .text = text, .value = value};
    uint32_t count = 0;
    uint32_t flag = 0;
    blk_result read = BLK_OK;
    if (method == BLK_LSP_TEXT_DOCUMENT_COMPLETION) {
        read = blk_lsp_proposals_get(&from, proposals, ITEMS_MAX, &count, &flag);
        TEST_CHECK(count > 0 && (proposals[0].flags & BLK_PROPOSAL_RANGE) != 0);
    } else if (method == BLK_LSP_TEXT_DOCUMENT_FORMATTING) {
        read = blk_lsp_edits_get(&from, edits, ITEMS_MAX, &count);
    } else if (method == BLK_LSP_TEXT_DOCUMENT_DEFINITION ||
               method == BLK_LSP_TEXT_DOCUMENT_REFERENCES) {
        read = blk_lsp_references_get(&from, references, ITEMS_MAX, &count);
        TEST_CHECK(count > 0);
    } else if (method == BLK_LSP_TEXT_DOCUMENT_DOCUMENT_SYMBOL) {
        read = blk_lsp_symbols_get(&from, symbols, numbers, ITEMS_MAX, &count);
        // The two fields, or what is in the first symbol, are inside of it.
        TEST_CHECK(count >= 4 && symbols[1].depth == 1);
    } else if (method == BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL) {
        const blk_lsp_answer data = {
            .lsp = lsp, .text = text, .value = blk_lsp_value_of(lsp, value, "data")};
        read = blk_lsp_numbers_get(&data, numbers, ITEMS_MAX, &count);
        TEST_CHECK(count % 5U == 0);
    } else if (method == BLK_LSP_TEXT_DOCUMENT_HOVER) {
        const blk_lsp_answer contents = {
            .lsp = lsp, .value = blk_lsp_value_of(lsp, value, "contents")};
        read = blk_lsp_words_get(&contents, words, ITEMS_MAX, &count, &flag);
        TEST_CHECK(count > 0 && flag == 1);
    } else if (method == BLK_LSP_TEXT_DOCUMENT_DOCUMENT_HIGHLIGHT ||
               method == BLK_LSP_TEXT_DOCUMENT_INLAY_HINT) {
        read = blk_lsp_items_get(&from, items, ITEMS_MAX, &count);
    } else if (method == BLK_LSP_TEXT_DOCUMENT_RENAME) {
        blk_lsp_file_edit files[2];
        read = blk_lsp_files_get(&from, files, 2, &count);
        // Of the text that the client has open, and of the version that it has now.
        TEST_CHECK(count == 1 && files[0].document != 0 && files[0].is_old == 0);
        const blk_lsp_answer inside = {.lsp = lsp, .text = text, .value = files[0].edits};
        TEST_CHECK(blk_lsp_edits_get(&inside, edits, ITEMS_MAX, &count) == BLK_OK && count == 2);
    }
    TEST_CHECK(read == BLK_OK);
    return count;
}

static uint32_t file_read(const char *folder, const char *name, char *text, uint32_t text_max) {
    char path[4096];
    TEST_CHECK(snprintf(path, sizeof(path), "%s/%s", folder, name) < (int32_t)sizeof(path));
    FILE *file = fopen(path, "rb");
    TEST_CHECK(file != NULL);
    const size_t bytes = fread(text, 1, text_max - 1U, file);
    TEST_CHECK(fclose(file) == 0 && bytes > 0);
    text[bytes] = '\0';
    return (uint32_t)bytes;
}

// Everything that the server offers and that asks about a document. How many answered.
static uint32_t ask_all(uint32_t document, const blk_text *text_now, blk_range name,
    uint8_t (*answers)[4096], bool is_told) {
    static uint8_t answer[ANSWER_MAX];
    uint32_t good = 0;
    for (uint32_t method = 0; method < BK_LSP_METHODS_COUNT; method += 1) {
        const bk_lsp_method *what = bk_lsp_method_get(method);
        if (!what->is_request || what->from == BK_LSP_FROM_SERVER) continue;
        const bk_lsp_shape shape = bk_lsp_question_shape(method);
        if (shape == BK_LSP_SHAPE_FREE || blk_lsp_has(lsp, method) == 0) continue;
        // These need the answer of another one, or something of the app.
        if (method == BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL_DELTA) continue;
        if (method == BLK_LSP_TEXT_DOCUMENT_COLOR_PRESENTATION) continue;
        if (method == BLK_LSP_TEXT_DOCUMENT_INLINE_VALUE) continue;
        const bool is_place = shape == BK_LSP_SHAPE_PLACE;

        const bool is_letter = method == BLK_LSP_TEXT_DOCUMENT_ON_TYPE_FORMATTING;
        const blk_piece text = {.text = (const uint8_t *)(is_letter ? "}" : "renamed"),
            .text_bytes = is_letter ? 1 : 7};
        const blk_lsp_question question = {.size = sizeof(question),
            .method = method,
            .document = document,
            .start = is_place ? name.start + 1U : 0,
            .end = blk_text_end(text_now).byte,
            .ranges = &name,
            .ranges_count = 1,
            .text = method == BLK_LSP_TEXT_DOCUMENT_DIAGNOSTIC ? (blk_piece){.text = NULL} : text};
        uint32_t request = 0;
        const double start = now();
        const blk_result asked = blk_lsp_question_ask(lsp, &question, &request);
        TEST_CHECK(asked == BLK_OK);
        blk_piece why = {.text = NULL};
        uint32_t value = BLK_LSP_NONE;
        const uint32_t count = answer_wait(request, answer, &why, &value);
        const uint32_t items = value == BLK_LSP_NONE ? 0 : answer_read(method, value, text_now);
        if (is_told) {
            (void)printf("  %-42s %7.1f ms %7u bytes %5u items  %.*s\n", what->name,
                (now() - start) * 1e3, count, items,
                (int)(count == 0 ? why.text_bytes : (count < 60 ? count : 60)),
                (const char *)(count == 0 ? why.text : answer));
        }
        const uint32_t kept = count < 4095 ? count : 4095;
        (void)memcpy(answers[method], answer, kept);
        answers[method][kept] = '\0';
        good += count > 0 ? 1U : 0U;
    }
    return good;
}

// Writes at random, and takes all of it back.
static void write_at_random(blk_document *document, uint32_t number) {
    static const char *const words[] = {
        "", "a", "\n", "\xC3\xB1", "\xF0\x9F\x98\x80", "{", "\"", "x y"};
    test_random random = {.state = 5};
    uint32_t working = 0;
    for (uint32_t turn = 0; turn < 300; turn += 1) {
        const blk_text *text = blk_document_text(document);
        const uint32_t bytes = (uint32_t)blk_text_end(text).byte;
        blk_place place = {.byte = 0};
        uint64_t start = test_random_next(&random) % (bytes + 1U);
        while (blk_text_place(text, start, &place) != BLK_OK) start -= 1;
        uint64_t end = start + (test_random_next(&random) % 4U);
        if (end > bytes) end = bytes;
        while (blk_text_place(text, end, &place) != BLK_OK) end -= 1;
        const char *word = words[test_random_next(&random) % 8U];
        const blk_edit edit = {
            .start = start, .end = end, .text = (const uint8_t *)word, .text_bytes = strlen(word)};
        const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
        blk_document_info before = {.size = sizeof(before)};
        blk_document_info after = {.size = sizeof(after)};
        TEST_CHECK(blk_document_info_get(document, &before) == BLK_OK);
        TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_OK);
        TEST_CHECK(blk_document_info_get(document, &after) == BLK_OK);
        if (before.version == after.version) continue;
        TEST_CHECK(blk_lsp_document_changed(lsp, number) == BLK_OK);
        const blk_lsp_event event = wait_event(now());
        if (event.kind != BLK_LSP_MORE) TEST_CHECK(attend(&event, &working));
    }
    while (blk_document_undo(document, NULL) == BLK_OK) {
        TEST_CHECK(blk_lsp_document_changed(lsp, number) == BLK_OK);
    }
}

// Takes out the version of the text, which is another one on purpose.
static void version_erase(char *answer) {
    for (char *at = answer; (at = strstr(at, "\"version\":")) != NULL;) {
        at += strlen("\"version\":");
        const size_t digits = strspn(at, "0123456789");
        (void)memmove(at, &at[digits], strlen(&at[digits]) + 1U);
    }
}

// What the server says of the names of a file is what it said before.
static void compare(uint8_t (*before)[4096], uint8_t (*after)[4096]) {
    static const uint32_t methods[] = {BLK_LSP_TEXT_DOCUMENT_DOCUMENT_SYMBOL,
        BLK_LSP_TEXT_DOCUMENT_HOVER, BLK_LSP_TEXT_DOCUMENT_DEFINITION,
        BLK_LSP_TEXT_DOCUMENT_REFERENCES, BLK_LSP_TEXT_DOCUMENT_DOCUMENT_HIGHLIGHT,
        BLK_LSP_TEXT_DOCUMENT_FOLDING_RANGE, BLK_LSP_TEXT_DOCUMENT_RENAME};
    for (uint32_t index = 0; index < sizeof(methods) / sizeof(methods[0]); index += 1) {
        char *one = (char *)before[methods[index]];
        char *other = (char *)after[methods[index]];
        version_erase(one);
        version_erase(other);
        if (strcmp(one, other) == 0) continue;
        (void)fprintf(
            stderr, "%s\n%.600s\n%.600s\n", bk_lsp_method_get(methods[index])->name, one, other);
        TEST_CHECK(false);
    }
}

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

// Starts the client over a folder, and opens a file of it.
static blk_document *begin(char *const *arguments, const char *text, uint32_t *number) {
    const blk_allocator allocator = app_allocator(&memory);
    const blk_lsp_options options = {.size = sizeof(options), .allocator = allocator};
    TEST_CHECK(blk_lsp_create(&options, &lsp) == BLK_OK);
    char address[4200];
    char file[8400];
    TEST_CHECK(snprintf(address, sizeof(address), "file://%s", arguments[1]) < 4200);
    TEST_CHECK(snprintf(file, sizeof(file), "%s/%s", address, arguments[2]) < 8400);
    const blk_lsp_start start = {.size = sizeof(start),
        .process = getpid(),
        .name = piece("blinky"),
        .folder = piece(address),
        .folder_name = piece("project"),
        .experimental_json = piece("{\"serverStatusNotification\":true}")};
    TEST_CHECK(blk_lsp_start_server(lsp, &start) == BLK_OK);
    const blk_document_options document_options = {.size = sizeof(document_options),
        .allocator = allocator,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text),
        .text_bytes_max = 1U << 22U};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&document_options, &document) == BLK_OK);
    TEST_CHECK(
        blk_lsp_document_open(lsp, document, piece(file), piece(arguments[3]), number) == BLK_OK);
    return document;
}

// Until the server is ready, and has nothing to do for a while.
static void wait_quiet(void) {
    uint32_t working = 0;
    bool is_ready = false;
    double quiet = now();
    const double limit = now() + 90;
    while (!is_ready || working > 0 || now() - quiet < 1.5) {
        TEST_CHECK(now() < limit);
        const blk_lsp_event event = wait_event(now() + 0.3);
        if (event.kind == BLK_LSP_MORE) continue;
        quiet = now();
        if (event.kind == BLK_LSP_READY) {
            is_ready = true;
        } else {
            TEST_CHECK(attend(&event, &working));
        }
    }
}

// As the protocol says: it is asked to stop, it answers, and it ends. What it ended with.
static int32_t server_end(void) {
    uint32_t working = 0;
    TEST_CHECK(blk_lsp_stop_server(lsp) == BLK_OK);
    for (;;) {
        const blk_lsp_event event = wait_event(now() + 20);
        if (event.kind == BLK_LSP_STOPPED) break;
        TEST_CHECK(attend(&event, &working));
    }
    (void)wait_event(now() + 0.2);
    TEST_CHECK(close(server.in) == 0);
    int32_t status = 0;
    TEST_CHECK(waitpid(server.id, &status, 0) == server.id);
    return status;
}

// clangd goes from a source to its header with a method that the protocol does not have.
static void header_ask(char *const *arguments) {
    static uint8_t answer[ANSWER_MAX];
    char params[8500];
    blk_piece why = {.text = NULL};
    uint32_t value = BLK_LSP_NONE;
    uint32_t request = 0;
    TEST_CHECK(snprintf(params, sizeof(params), "{\"uri\":\"file://%s/%s\"}", arguments[1],
                   arguments[2]) < (int32_t)sizeof(params));
    const blk_piece name = piece("textDocument/switchSourceHeader");
    TEST_CHECK(blk_lsp_ask_named(lsp, name, piece(params), 1, &request) == BLK_OK);
    const uint32_t bytes = answer_wait(request, answer, &why, &value);
    TEST_CHECK(bytes > 8 && memcmp(&answer[bytes - 8U], "/main.h\"", 8) == 0);
    (void)printf("  textDocument/switchSourceHeader %.*s\n", (int)bytes, (const char *)answer);
}

int main(int count, char **arguments) {
    if (count < 6) return 2;
    static char text[BYTES_MAX];
    TEST_CHECK(arguments[1][0] == '/');
    (void)file_read(arguments[1], arguments[2], text, sizeof(text));
    uint32_t place = 0;
    for (const char *at = text; (at = strstr(at, arguments[4])) != NULL; at += 1) {
        place = (uint32_t)(at - text);
    }
    TEST_CHECK(signal(SIGPIPE, SIG_IGN) != SIG_ERR);
    server_run(&arguments[5], arguments[1]);
    uint32_t number = 0;
    blk_document *document = begin(arguments, text, &number);
    wait_quiet();
    static uint8_t before[BK_LSP_METHODS_COUNT][4096];
    static uint8_t after[BK_LSP_METHODS_COUNT][4096];
    (void)printf("%s counts in encoding %u\n", arguments[5], blk_lsp_encoding(lsp));
    const blk_range name = {.start = place, .end = place + strlen(arguments[4])};
    const uint32_t good = ask_all(number, blk_document_text(document), name, before, true);
    write_at_random(document, number);
    TEST_CHECK(ask_all(number, blk_document_text(document), name, after, false) == good);
    compare(before, after);
    if (strcmp(arguments[3], "c") == 0) header_ask(arguments);
    TEST_CHECK(strcmp(arguments[3], "rust") != 0 || statuses > 0);
    const int32_t status = server_end();
    (void)printf("%u methods answered, and it ended with %d\n", good, status);
    blk_lsp_document_close(lsp, number);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    blk_lsp_destroy(lsp);
    TEST_CHECK(memory.alive == 0);
    return 0;
}

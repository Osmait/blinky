// The text that a server makes from what the client tells it is always the one of the document.
#define BLK_UNSTABLE
#include "api/convert.h"
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/client.h"
#include "lsp/json.h"
#include "lsp/objects.h" // NOLINT(misc-include-cleaner): what is inside of a `blk_lsp`.
#include "lsp/server.h"
#include "lsp/sync.h"

#include "test.h"
#include "text/app.h"
#include "text/document.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include <string.h>

#define TEXT_MAX 131072U
#define EDITS_MAX 40U

static server world;
static uint8_t theirs[TEXT_MAX]; // The text of the server.
static uint32_t theirs_bytes;
static bool theirs_is_open;
static int64_t theirs_version;

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static blk_document *document_new(const char *text) {
    const blk_allocator allocator = app_allocator(&world.memory);
    const blk_document_options options = {.size = sizeof(options),
        .allocator = allocator,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text),
        .text_bytes_max = 1U << 20U};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    return document;
}

static void edit_one(blk_document *document, uint64_t start, uint64_t end, const char *text) {
    const blk_edit edit = {
        .start = start, .end = end, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_OK);
}

// Reads everything that the client said. How many changes were with their places.
static uint32_t their_read(uint32_t encoding) {
    uint32_t small = 0;
    while (server_next(&world)) {
        const bk_json *json = &world.json;
        const uint32_t method = server_at(&world, "method");
        if (bk_json_is_text(json, method, "textDocument/didOpen")) {
            TEST_CHECK(!theirs_is_open);
            theirs_is_open = true;
            theirs_bytes = 0;
            theirs_version = server_number(&world, "params.textDocument.version");
            server_edit(&world, server_at(&world, "params.textDocument"), encoding, theirs,
                &theirs_bytes, TEXT_MAX);
        } else if (bk_json_is_text(json, method, "textDocument/didClose")) {
            TEST_CHECK(theirs_is_open);
            theirs_is_open = false;
        } else if (bk_json_is_text(json, method, "textDocument/didChange")) {
            TEST_CHECK(theirs_is_open);
            const int64_t version = server_number(&world, "params.textDocument.version");
            TEST_CHECK(version > theirs_version);
            theirs_version = version;
            const uint32_t list = server_at(&world, "params.contentChanges");
            uint32_t node = bk_json_first(json, list);
            for (uint32_t index = 0; index < json->nodes[list].count; index += 1) {
                if (bk_json_member(json, node, "range") != BK_JSON_NONE) small += 1;
                server_edit(&world, node, encoding, theirs, &theirs_bytes, TEXT_MAX);
                node = json->nodes[node].next;
            }
        }
    }
    return small;
}

static bool is_same(blk_document *document) {
    static uint8_t ours[TEXT_MAX];
    uint64_t copied = 0;
    const blk_text *text = blk_document_text(document);
    TEST_CHECK(blk_text_read(text, 0, ours, sizeof(ours), &copied) == BLK_OK);
    return copied == theirs_bytes && memcmp(ours, theirs, theirs_bytes) == 0;
}

// The start of the letter where a byte is.
static uint64_t letter_at(const blk_text *text, uint64_t byte) {
    blk_place place = {.byte = 0};
    while (blk_text_place(text, byte, &place) != BLK_OK) byte -= 1;
    return byte;
}

// A command with several edits, or undo, or redo. Whether it changed anything.
static bool any_command(blk_document *document, test_random *random, uint32_t text_max) {
    static const char *const words[] = {"", "a", "\n", "\xC3\xB1", "\xF0\x9F\x98\x80", "x\ny\n",
        "\xE4\xB8\xAD\xE6\x96\x87", "\"\\\t"};
    const uint32_t pick = test_random_next(random) % 10U;
    if (pick == 0) return blk_document_undo(document, NULL) == BLK_OK;
    if (pick == 1) return blk_document_redo(document, NULL) == BLK_OK;
    const blk_text *text = blk_document_text(document);
    const uint64_t bytes = blk_text_end(text).byte;
    blk_edit edits[EDITS_MAX];
    uint32_t count = 0;
    uint64_t at = 0;
    const uint32_t wanted = 1U + (test_random_next(random) % (pick < 6 ? 2U : EDITS_MAX));
    while (count < wanted && at <= bytes) {
        const uint32_t step = (uint32_t)(bytes / wanted) + 2U;
        const uint64_t start = letter_at(text, at + (test_random_next(random) % step));
        const uint64_t room = bytes > start ? bytes - start : 0;
        if (start < at || start > bytes) break;
        const uint64_t end = letter_at(text, start + (test_random_next(random) % 6U) % (room + 1U));
        const char *word = bytes > text_max ? "" : words[test_random_next(random) % 8U];
        edits[count] = (blk_edit){
            .start = start, .end = end, .text = (const uint8_t *)word, .text_bytes = strlen(word)};
        count += 1;
        at = end + 1U;
    }
    if (count == 0) return false;
    const blk_command command = {.size = sizeof(command), .edits = edits, .count = count};
    blk_document_info before = {.size = sizeof(before)};
    blk_document_info after = {.size = sizeof(after)};
    TEST_CHECK(blk_document_info_get(document, &before) == BLK_OK);
    TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_OK);
    TEST_CHECK(blk_document_info_get(document, &after) == BLK_OK);
    return before.version != after.version;
}

// Whether what the server says of the last text that it has is old for the client.
static bool their_last_is_old(void) {
    char body[256];
    (void)snprintf(body, sizeof(body),
        "{'method':'textDocument/publishDiagnostics','params':"
        "{'uri':'file:///a','version':%d,'diagnostics':[]}}",
        (int32_t)theirs_version);
    server_say(&world, body);
    const blk_lsp_event event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_TOLD && event.document > 0);
    // An edit of a rename says the same.
    (void)snprintf(body, sizeof(body),
        "{'method':'telemetry/event','params':{'documentChanges':["
        "{'textDocument':{'uri':'file:///a','version':%d},'edits':[]}]}}",
        (int32_t)theirs_version);
    server_say(&world, body);
    const blk_lsp_answer answer = {.lsp = world.lsp, .value = server_event(&world).value};
    blk_lsp_file_edit file = {.is_old = 9};
    uint32_t count = 0;
    TEST_CHECK(blk_lsp_files_get(&answer, &file, 1, &count) == BLK_OK && count == 1);
    TEST_CHECK(file.is_old == event.is_old);
    return event.is_old == 1;
}

static void begin(const char *capabilities) {
    server_open(&world, 0, 0);
    theirs_is_open = false;
    theirs_bytes = 0;
    server_start(&world, capabilities);
}

static void end(blk_document *document, uint32_t number) {
    blk_lsp_document_close(world.lsp, number);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    (void)their_read(BLK_ENCODING_UTF8);
    TEST_CHECK(!theirs_is_open);
    TEST_CHECK(world.memory.alive == 1);
    blk_lsp_destroy(world.lsp);
}

static void always_the_same(void) {
    static const struct {
        const char *capabilities;
        uint32_t encoding;
        bool is_whole;
    } servers[] = {
        {"{'textDocumentSync':2}", BLK_ENCODING_UTF16, false},
        {"{'textDocumentSync':{'openClose':true,'change':2},'positionEncoding':'utf-8'}",
            BLK_ENCODING_UTF8, false},
        {"{'textDocumentSync':2,'positionEncoding':'utf-32'}", BLK_ENCODING_UTF32, false},
        {"{'textDocumentSync':1}", BLK_ENCODING_UTF16, true},
    };
    test_random random = {.state = 91};
    for (uint32_t round = 0; round < 24; round += 1) {
        const uint32_t kind = round % 4U;
        begin(servers[kind].capabilities);
        blk_document *document = document_new("one\ntwo \xC3\xB1 three\n\xF0\x9F\x98\x80\n");
        uint32_t number = 0;
        TEST_CHECK(blk_lsp_document_open(
                       world.lsp, document, piece("file:///a"), piece("c"), &number) == BLK_OK);
        uint32_t small = 0;
        uint32_t commands = 0;
        for (uint32_t turn = 0; turn < 300; turn += 1) {
            // One that did nothing may be said too.
            const bool is_other = any_command(document, &random, 1500);
            if (is_other || test_random_next(&random) % 2U == 0) {
                TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
            }
            commands += is_other ? 1U : 0U;
            // Several messages may wait.
            if (test_random_next(&random) % 3U == 0) continue;
            small += their_read(servers[kind].encoding);
            TEST_CHECK(theirs_is_open && is_same(document));
            TEST_CHECK(!their_last_is_old());
        }
        small += their_read(servers[kind].encoding);
        TEST_CHECK(is_same(document));
        TEST_CHECK(commands > 200);
        TEST_CHECK(servers[kind].is_whole ? small == 0 : small > commands);
        end(document, number);
    }
}

// Without room the last text goes later, and nobody asks about the one of before.
static void without_room(void) {
    begin("{'textDocumentSync':2,'hoverProvider':true}");
    static char big[20000];
    (void)memset(big, 'a', sizeof(big) - 1U);
    blk_document *document = document_new(big);
    uint32_t number = 0;
    TEST_CHECK(blk_lsp_document_open(
                   world.lsp, document, piece("file:///a"), piece("c"), &number) == BLK_OK);
    const blk_lsp_question question = {
        .size = sizeof(question), .method = BLK_LSP_TEXT_DOCUMENT_HOVER, .document = number};
    test_random random = {.state = 92};
    uint32_t late = 0;
    for (uint32_t turn = 0; turn < 3000; turn += 1) {
        static const char letters[] = "0123456789012345678901234567890";
        const bool is_new = turn % 2U == 0;
        edit_one(document, 5, is_new ? 5 : 5 + sizeof(letters) - 1U, is_new ? letters : "");
        const blk_result said = blk_lsp_document_changed(world.lsp, number);
        uint32_t request = 0;
        const blk_result asked = blk_lsp_question_ask(world.lsp, &question, &request);
        if (said == BLK_LIMIT_REACHED) {
            late += 1;
            TEST_CHECK(asked == BLK_LIMIT_REACHED);
            TEST_CHECK(blk_lsp_document_saved(world.lsp, number) == BLK_LIMIT_REACHED);
        } else {
            TEST_CHECK(said == BLK_OK);
        }
        if (asked == BLK_OK) TEST_CHECK(blk_lsp_cancel(world.lsp, request) == BLK_OK);
        if (test_random_next(&random) % 600U != 0) continue;
        (void)their_read(BLK_ENCODING_UTF16);
        TEST_CHECK(is_same(document));
    }
    TEST_CHECK(late > 100);
    end(document, number);
}

// Whatever room is left, from none to that of a whole message, the text goes now or later.
static void every_room_left(void) {
    static char params[SERVER_BYTES_MAX];
    uint32_t late = 0;
    for (uint32_t left = 0; left < 260; left += 1) {
        begin("{'textDocumentSync':2}");
        blk_document *document = document_new("a\n");
        uint32_t number = 0;
        TEST_CHECK(blk_lsp_document_open(
                       world.lsp, document, piece("file:///a"), piece("c"), &number) == BLK_OK);
        (void)their_read(BLK_ENCODING_UTF16);
        // One message that takes all the others. The first one says how much they need.
        (void)snprintf(params, sizeof(params), "{\"value\":\"%05u\"}", 0U);
        TEST_CHECK(blk_lsp_tell(world.lsp, BLK_LSP_SET_TRACE, piece(params)) == BLK_OK);
        uint32_t bytes = 0;
        (void)blk_lsp_pending(world.lsp, &bytes);
        const uint32_t rest = SERVER_BYTES_MAX - (2U * bytes) - left - 3U;
        (void)snprintf(params, sizeof(params), "{\"value\":\"%0*u\"}", (int32_t)rest, 0U);
        TEST_CHECK(blk_lsp_tell(world.lsp, BLK_LSP_SET_TRACE, piece(params)) == BLK_OK);
        (void)blk_lsp_pending(world.lsp, &bytes);
        TEST_CHECK(bytes <= SERVER_BYTES_MAX - left && bytes + left + 8U > SERVER_BYTES_MAX);
        edit_one(document, 0, 1, "b");
        const blk_result said = blk_lsp_document_changed(world.lsp, number);
        TEST_CHECK(said == BLK_OK || said == BLK_LIMIT_REACHED);
        late += said == BLK_OK ? 0U : 1U;
        (void)their_read(BLK_ENCODING_UTF16);
        TEST_CHECK(is_same(document));
        end(document, number);
    }
    TEST_CHECK(late > 100 && late < 260);
}

static blk_result may_ask(uint32_t document) {
    const blk_lsp_question question = {
        .size = sizeof(question), .method = BLK_LSP_TEXT_DOCUMENT_HOVER, .document = document};
    uint32_t request = 0;
    const blk_result asked = blk_lsp_question_ask(world.lsp, &question, &request);
    if (asked == BLK_OK) TEST_CHECK(blk_lsp_cancel(world.lsp, request) == BLK_OK);
    return asked;
}

// Many of one letter.
static const char *many(char letter, uint32_t count) {
    static char text[SERVER_BYTES_MAX * 2U];
    TEST_CHECK(count < sizeof(text));
    (void)memset(text, letter, count);
    text[count] = '\0';
    return text;
}

// A text that is longer than all of the room, with its escapes, never goes. The app knows it from
// each answer, and it goes once it is shorter.
static void longer_than_the_room(void) {
    static const struct {
        char letter;
        uint32_t count;
    } texts[] = {{'a', SERVER_BYTES_MAX}, {'a', SERVER_BYTES_MAX + 5000U}, {'"', 40000}};
    for (uint32_t index = 0; index < 3; index += 1) {
        begin("{'textDocumentSync':2,'hoverProvider':true}");
        blk_document *document = document_new(many(texts[index].letter, texts[index].count));
        uint32_t number = 0;
        TEST_CHECK(blk_lsp_document_open(
                       world.lsp, document, piece("file:///a"), piece("c"), &number) == BLK_OK);
        TEST_CHECK(may_ask(number) == BLK_UNSUPPORTED);
        for (uint32_t turn = 0; turn < 40; turn += 1) {
            edit_one(document, 5, 5 + (turn % 2U), turn % 2U == 0 ? "x" : "");
            TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_UNSUPPORTED);
            TEST_CHECK(may_ask(number) == BLK_UNSUPPORTED);
            TEST_CHECK(blk_lsp_document_saved(world.lsp, number) == BLK_UNSUPPORTED);
        }
        (void)their_read(BLK_ENCODING_UTF16);
        TEST_CHECK(!theirs_is_open);
        edit_one(document, 10000, texts[index].count, "");
        TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
        TEST_CHECK(may_ask(number) == BLK_OK);
        (void)their_read(BLK_ENCODING_UTF16);
        TEST_CHECK(is_same(document));
        end(document, number);
    }
}

// Around the limit, what does not fit is only what the message has besides the text. Nobody waits
// for ever there either: once all was sent, the server has it or never will.
static void around_all_of_the_room(void) {
    uint32_t had = 0;
    enum { SIZES = 100 };
    for (uint32_t index = 0; index < SIZES; index += 1) {
        begin("{'textDocumentSync':2,'hoverProvider':true}");
        blk_document *document = document_new(many('a', SERVER_BYTES_MAX - 300U + (index * 3U)));
        uint32_t number = 0;
        TEST_CHECK(
            blk_lsp_tell(world.lsp, BLK_LSP_SET_TRACE, piece("{\"value\":\"off\"}")) == BLK_OK);
        TEST_CHECK(blk_lsp_document_open(
                       world.lsp, document, piece("file:///a"), piece("c"), &number) == BLK_OK);
        // Something waits, so it may go later.
        TEST_CHECK(may_ask(number) == BLK_LIMIT_REACHED);
        bool has = false;
        while (server_next(&world)) {
            has = has ||
                  bk_json_is_text(&world.json, server_at(&world, "method"), "textDocument/didOpen");
        }
        TEST_CHECK(may_ask(number) == (has ? BLK_OK : BLK_UNSUPPORTED));
        had += has ? 1U : 0U;
        while (server_next(&world)) {
        }
        blk_lsp_document_close(world.lsp, number);
        TEST_CHECK(blk_document_destroy(document) == BLK_OK);
        blk_lsp_destroy(world.lsp);
    }
    TEST_CHECK(had > 10 && had < SIZES - 10);
}

// One that the server has, and grows with small changes. All of it does not fit once it has to go.
static void too_long_for_going_again(void) {
    begin("{'textDocumentSync':{'openClose':true,'change':2,'save':{'includeText':true}},"
          "'hoverProvider':true}");
    blk_document *document = document_new(many('a', 20000));
    uint32_t number = 0;
    TEST_CHECK(blk_lsp_document_open(
                   world.lsp, document, piece("file:///a"), piece("c"), &number) == BLK_OK);
    for (uint32_t turn = 0; turn < 3; turn += 1) {
        (void)their_read(BLK_ENCODING_UTF16);
        edit_one(document, 0, 0, many('b', 20000));
        TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
        TEST_CHECK(may_ask(number) == BLK_OK);
    }
    (void)their_read(BLK_ENCODING_UTF16);
    // The server is told of each change, but the text that it wants when saving does not fit.
    TEST_CHECK(blk_lsp_document_saved(world.lsp, number) == BLK_UNSUPPORTED);
    TEST_CHECK(may_ask(number) == BLK_OK);
    // A command that nobody told about: only all of the text will do.
    edit_one(document, 0, 1, "");
    edit_one(document, 0, 1, "");
    TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_UNSUPPORTED);
    TEST_CHECK(may_ask(number) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_lsp_document_saved(world.lsp, number) == BLK_UNSUPPORTED);
    edit_one(document, 100, 60000, "");
    TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
    TEST_CHECK(blk_lsp_document_saved(world.lsp, number) == BLK_OK);
    TEST_CHECK(may_ask(number) == BLK_OK);
    (void)their_read(BLK_ENCODING_UTF16);
    TEST_CHECK(is_same(document));
    end(document, number);
}

// The snapshot of the client holds what a command takes out of a document that is almost full. The
// app has none to let go, so it reserves what is missing, and the same command fits at once.
static void nearly_full(void) {
    enum { BYTES = 8000, TURNS = 3000 };
    static uint8_t text[BYTES];
    (void)memset(text, 'a', sizeof(text));
    begin("{'textDocumentSync':2}");
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator(&world.memory),
        .text = text,
        .text_bytes = BYTES,
        .text_bytes_max = 20000};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    uint32_t number = 0;
    TEST_CHECK(blk_lsp_document_open(
                   world.lsp, document, piece("file:///a"), piece("c"), &number) == BLK_OK);
    uint32_t reserves = 0;
    for (uint32_t turn = 0; turn < TURNS; turn += 1) {
        (void)memset(text, (int32_t)('a' + (turn % 26U)), sizeof(text));
        const blk_edit edit = {.start = 0, .end = BYTES, .text = text, .text_bytes = BYTES};
        const blk_command command = {
            .size = sizeof(command), .flags = BLK_COMMAND_FORGETS, .edits = &edit, .count = 1};
        blk_answer answer = {.size = sizeof(answer)};
        blk_result result = blk_document_edit(document, &command, &answer);
        if (result == BLK_SNAPSHOT_HOLDS_MEMORY) {
            // Trying again does not help.
            TEST_CHECK(blk_document_edit(document, &command, &answer) == result);
            TEST_CHECK(answer.missing_bytes > 0);
            TEST_CHECK(blk_document_reserve(document, answer.missing_bytes) == BLK_OK);
            reserves += 1;
            result = blk_document_edit(document, &command, &answer);
        }
        TEST_CHECK(result == BLK_OK);
        TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
        (void)their_read(BLK_ENCODING_UTF16);
        TEST_CHECK(is_same(document));
    }
    // Far from the 31 that a document may do.
    TEST_CHECK(reserves > 0 && reserves < 8);
    end(document, number);
}

static void opened_early_and_twice(void) {
    server_open(&world, 0, 0);
    theirs_is_open = false;
    blk_document *document = document_new("a\n");
    blk_lsp *lsp = world.lsp;
    uint32_t number = 0;
    uint32_t other = 0;
    const blk_piece c = piece("c");
    TEST_CHECK(blk_lsp_document_open(lsp, document, piece("file:///a%3Ab"), c, &number) == BLK_OK);
    TEST_CHECK(
        blk_lsp_document_open(lsp, document, piece("file:///a:b"), c, &other) == BLK_INVALID);
    TEST_CHECK(blk_lsp_document_open(lsp, document, piece(""), c, &other) == BLK_INVALID);
    TEST_CHECK(blk_lsp_document_find(lsp, piece("file:///a%3ab")) == number);
    TEST_CHECK(blk_lsp_document_find(lsp, piece("file:///a%3")) == 0);
    TEST_CHECK(blk_lsp_document_find(lsp, piece("file:///a%3Abc")) == 0);
    // It changes before the server is ready, and the server gets the last text.
    edit_one(document, 0, 1, "zz");
    TEST_CHECK(blk_lsp_document_changed(lsp, number) == BLK_OK);
    const blk_lsp_start start = {.size = sizeof(start)};
    TEST_CHECK(blk_lsp_start_server(lsp, &start) == BLK_OK);
    server_expect(&world, "initialize");
    server_say(&world, "{'id':1,'result':{'capabilities':{'textDocumentSync':2}}}");
    TEST_CHECK(server_event(&world).kind == BLK_LSP_READY);
    (void)their_read(BLK_ENCODING_UTF16);
    TEST_CHECK(theirs_is_open && is_same(document) && theirs_version == 2);
    // Closed and open again, with a number of its own.
    blk_lsp_document_close(lsp, number);
    TEST_CHECK(blk_lsp_document_changed(lsp, number) == BLK_INVALID);
    TEST_CHECK(blk_lsp_document_open(lsp, document, piece("file:///a:b"), c, &other) == BLK_OK);
    TEST_CHECK(other != number);
    (void)their_read(BLK_ENCODING_UTF16);
    TEST_CHECK(theirs_is_open && is_same(document));
    end(document, other);
}

// Each one is found among many whose addresses start with the same letters, and no other is.
static void among_many(void) {
    enum { MANY = 64 }; // As many as the client takes here.
    char address[64];
    uint32_t numbers[MANY];
    server_open(&world, 0, 0);
    blk_document *document = document_new("a\n");
    uint32_t count = 0;
    while (count < MANY) {
        (void)snprintf(address, sizeof(address), "file:///c%%3A/a/long/folder/f%u.c", count);
        const blk_result opened = blk_lsp_document_open(
            world.lsp, document, piece(address), piece("c"), &numbers[count]);
        if (opened == BLK_LIMIT_REACHED) break;
        TEST_CHECK(opened == BLK_OK);
        count += 1;
    }
    TEST_CHECK(count > 1);
    for (uint32_t at = 0; at < 2U * count; at += 1) {
        // Written in another way.
        (void)snprintf(address, sizeof(address), "file:///C:/a/%%6Cong/folder/f%u.c", at);
        const uint32_t found = blk_lsp_document_find(world.lsp, piece(address));
        TEST_CHECK(found == (at < count ? numbers[at] : 0));
    }
    // One that was closed is not found, and the others are.
    blk_lsp_document_close(world.lsp, numbers[0]);
    TEST_CHECK(blk_lsp_document_find(world.lsp, piece("file:///c:/a/long/folder/f0.c")) == 0);
    TEST_CHECK(
        blk_lsp_document_find(world.lsp, piece("file:///c:/a/long/folder/f1.c")) == numbers[1]);
    for (uint32_t at = 1; at < count; at += 1) blk_lsp_document_close(world.lsp, numbers[at]);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    blk_lsp_destroy(world.lsp);
}

// Servers write the letter of a disk of Windows as they want. Any other letter is what it is.
static void the_same_disk(void) {
    static const struct {
        const char *own;
        const char *same[5];
        const char *other[6];
    } rows[] = {
        {"file:///c%3A/p/a.c",
            {"file:///c:/p/a.c", "file:///c%3a/p/a.c", "file:///C:/p/a.c", "file:///C%3A/p/a.c",
                "file:///%43:/p/%61.c"},
            {"file:///C:/P/a.c", "file:///C:/p/A.c", "file:///d:/p/a.c", "FILE:///c:/p/a.c",
                "file:///C/p/a.c", "file://C:/p/a.c"}},
        {"cell:/C:/a", {"cell:/c%3A/a"}, {"cell:/c%3A/A", "Cell:/C:/a", "cell:///C:/a"}},
        {"file:///home/C:/a", {"file:///home/C%3A/a"}, {"file:///home/c:/a", "file:///Home/C:/a"}},
        {"file:///Cd:/a", {"file:///Cd%3A/a"}, {"file:///cd:/a"}},
        {"file:///[:/a", {"file:///%5B:/a"}, {"file:///{:/a"}},
    };
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        server_open(&world, 0, 0);
        blk_document *document = document_new("a\n");
        const blk_piece c = piece("c");
        uint32_t number = 0;
        uint32_t second = 0;
        TEST_CHECK(blk_lsp_document_open(world.lsp, document, piece(rows[index].own), c, &number) ==
                   BLK_OK);
        for (uint32_t at = 0; at < 5 && rows[index].same[at] != NULL; at += 1) {
            const blk_piece same = piece(rows[index].same[at]);
            TEST_CHECK(blk_lsp_document_find(world.lsp, same) == number);
            TEST_CHECK(blk_lsp_document_open(world.lsp, document, same, c, &second) == BLK_INVALID);
        }
        for (uint32_t at = 0; at < 6 && rows[index].other[at] != NULL; at += 1) {
            TEST_CHECK(blk_lsp_document_find(world.lsp, piece(rows[index].other[at])) == 0);
        }
        blk_lsp_document_close(world.lsp, number);
        TEST_CHECK(blk_document_destroy(document) == BLK_OK);
        blk_lsp_destroy(world.lsp);
    }
}

// A server that says later what it wants to know.
static void registered_later(void) {
    begin("{}");
    blk_document *document = document_new("a\n");
    uint32_t number = 0;
    TEST_CHECK(blk_lsp_document_open(
                   world.lsp, document, piece("file:///a"), piece("c"), &number) == BLK_OK);
    edit_one(document, 0, 1, "b");
    TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
    TEST_CHECK(!server_next(&world));
    server_say(&world, "{'id':1,'method':'client/registerCapability','params':{'registrations':["
                       "{'id':'1','method':'textDocument/didOpen'},"
                       "{'id':'2','method':'textDocument/didClose'},"
                       "{'id':'3','method':'textDocument/didChange','registerOptions':"
                       "{'syncKind':2}}]}}");
    TEST_CHECK(server_event(&world).kind == BLK_LSP_TOLD);
    TEST_CHECK(their_read(BLK_ENCODING_UTF16) == 0);
    TEST_CHECK(theirs_is_open && is_same(document));
    edit_one(document, 1, 1, "c");
    TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
    TEST_CHECK(their_read(BLK_ENCODING_UTF16) == 1);
    TEST_CHECK(is_same(document));
    end(document, number);
}

// What leaves the text as it was is not told, so the version that the server has is the last one.
static void nothing_to_tell(void) {
    static const char *const servers[] = {"{'textDocumentSync':2}", "{'textDocumentSync':1}"};
    for (uint32_t kind = 0; kind < 2; kind += 1) {
        begin(servers[kind]);
        blk_document *document = document_new("abcdef");
        uint32_t number = 0;
        TEST_CHECK(blk_lsp_document_open(
                       world.lsp, document, piece("file:///a"), piece("c"), &number) == BLK_OK);
        (void)their_read(BLK_ENCODING_UTF16);
        TEST_CHECK(blk_document_newline_set(document, BLK_NEWLINE_CRLF, 0, NULL) == BLK_OK);
        TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
        TEST_CHECK(!server_next(&world) && !their_last_is_old());
        TEST_CHECK(blk_document_undo(document, NULL) == BLK_OK);
        TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
        TEST_CHECK(!server_next(&world) && !their_last_is_old());
        // The changes of the command before are not told again.
        const blk_edit edits[] = {
            {.start = 0, .end = 0, .text = (const uint8_t *)"x", .text_bytes = 1},
            {.start = 4, .end = 5}};
        blk_command command = {.size = sizeof(command), .edits = edits, .count = 2};
        TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_OK);
        TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
        TEST_CHECK(their_last_is_old());
        (void)their_read(BLK_ENCODING_UTF16);
        TEST_CHECK(is_same(document) && !their_last_is_old());
        const blk_edit nothing = {.start = 2, .end = 2};
        command = (blk_command){.size = sizeof(command), .edits = &nothing, .count = 1};
        (void)blk_document_edit(document, &command, NULL);
        TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
        TEST_CHECK(!server_next(&world) && is_same(document) && !their_last_is_old());
        // One that the app did not say, and then others: the text goes whole.
        edit_one(document, 0, 1, "yz");
        edit_one(document, 5, 6, "");
        TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
        TEST_CHECK(their_read(BLK_ENCODING_UTF16) == 0);
        TEST_CHECK(is_same(document) && !their_last_is_old());
        end(document, number);
    }
}

// An editor adds one to the version for each letter that comes at once.
static void several_letters_at_once(void) {
    begin("{'textDocumentSync':2}");
    blk_document *document = document_new("abcdef");
    const blk_editor_options options = {
        .size = sizeof(options), .allocator = app_allocator(&world.memory), .document = document};
    blk_editor *editor = NULL;
    TEST_CHECK(blk_editor_create(&options, &editor) == BLK_OK);
    uint32_t number = 0;
    TEST_CHECK(blk_lsp_document_open(
                   world.lsp, document, piece("file:///a"), piece("c"), &number) == BLK_OK);
    (void)their_read(BLK_ENCODING_UTF16);
    const char *const words[] = {"x", "word", "\xE4\xBD\xA0\xE5\xA5\xBD"};
    for (uint32_t index = 0; index < 3; index += 1) {
        const blk_piece word = piece(words[index]);
        const blk_editor_command command = {.size = sizeof(command),
            .kind = BLK_DO_TYPE,
            .flags = BLK_HOW_KEYBOARD,
            .text = word.text,
            .text_bytes = word.text_bytes};
        TEST_CHECK(blk_editor_do(editor, &command, NULL) == BLK_OK);
        TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
        TEST_CHECK(their_read(BLK_ENCODING_UTF16) > 0);
        TEST_CHECK(is_same(document) && !their_last_is_old());
    }
    blk_editor_destroy(editor);
    end(document, number);
}

// What a server registers says how it is told, until it takes it out.
static void registered_how(void) {
    begin("{'textDocumentSync':{'openClose':true,'change':2,'save':{}}}");
    blk_document *document = document_new("abc");
    uint32_t number = 0;
    TEST_CHECK(blk_lsp_document_open(
                   world.lsp, document, piece("file:///a"), piece("c"), &number) == BLK_OK);
    (void)their_read(BLK_ENCODING_UTF16);
    static const struct {
        const char *says;
        uint32_t ranges; // Of each change after it.
        bool has_text;   // When it is saved.
        bool is_refused;
    } rows[] = {
        {"registerCapability','params':{'registrations':["
         "{'id':'c','method':'textDocument/didChange','registerOptions':{'syncKind':1}}]}}",
            0, false, false},
        {"registerCapability','params':{'registrations':["
         "{'id':'s','method':'textDocument/didSave','registerOptions':{'includeText':true}}]}}",
            0, true, false},
        // The last one that is there says it.
        {"registerCapability','params':{'registrations':["
         "{'id':'d','method':'textDocument/didChange','registerOptions':{'syncKind':2}},"
         "{'id':'t','method':'textDocument/didSave'}]}}",
            1, false, false},
        {"unregisterCapability','params':{'unregisterations':[{'id':'d'},{'id':'t'}]}}", 0, true,
            false},
        {"unregisterCapability','params':{'unregisterations':[{'id':'c'},{'id':'s'}]}}", 1, false,
            false},
        // One that is refused changes nothing.
        {"registerCapability','params':{'registrations':["
         "{'id':'c','method':'textDocument/didChange','registerOptions':{'syncKind':1}},"
         "{'id':'s','method':'textDocument/didSave','registerOptions':{'includeText':true}},"
         "{'id':5}]}}",
            1, false, true},
    };
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        char body[512];
        (void)snprintf(body, sizeof(body), "{'id':1,'method':'client/%s", rows[index].says);
        server_say(&world, body);
        const blk_lsp_event event = server_event(&world);
        TEST_CHECK(event.kind == BLK_LSP_TOLD);
        TEST_CHECK((event.code == BLK_LSP_CODE_FAILED) == rows[index].is_refused);
        server_expect(&world, NULL);
        TEST_CHECK((server_at(&world, "error") != BK_JSON_NONE) == rows[index].is_refused);
        for (uint32_t turn = 0; turn < 2; turn += 1) {
            edit_one(document, 0, 1, "x");
            TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
            const uint32_t ranges = their_read(BLK_ENCODING_UTF16);
            // The first one after whole texts may be whole.
            const bool may_be_whole = turn == 0 && index > 0 && rows[index - 1U].ranges == 0;
            TEST_CHECK(ranges == rows[index].ranges || (may_be_whole && ranges == 0));
            TEST_CHECK(is_same(document));
        }
        TEST_CHECK(blk_lsp_document_saved(world.lsp, number) == BLK_OK);
        server_expect(&world, "textDocument/didSave");
        TEST_CHECK((server_at(&world, "params.text") != BK_JSON_NONE) == rows[index].has_text);
    }
    end(document, number);
}

static blk_result hover(uint32_t number) {
    const blk_lsp_question question = {
        .size = sizeof(question), .method = BLK_LSP_TEXT_DOCUMENT_HOVER, .document = number};
    uint32_t request = 0;
    const blk_result asked = blk_lsp_question_ask(world.lsp, &question, &request);
    if (asked != BLK_OK) return asked;
    TEST_CHECK(blk_lsp_cancel(world.lsp, request) == BLK_OK);
    server_expect(&world, "textDocument/hover");
    server_expect(&world, "$/cancelRequest");
    return BLK_OK;
}

// A server that does not want to be told of the texts reads the files, and is asked all the same.
static void asked_without_telling(void) {
    static const char *const servers[] = {"{'hoverProvider':true}",
        "{'hoverProvider':true,'textDocumentSync':0}",
        "{'hoverProvider':true,'textDocumentSync':{'change':2}}",
        "{'hoverProvider':true,'textDocumentSync':{'openClose':true,'change':0}}",
        "{'hoverProvider':true,'textDocumentSync':{'save':true}}"};
    for (uint32_t index = 0; index < sizeof(servers) / sizeof(servers[0]); index += 1) {
        begin(servers[index]);
        blk_document *document = document_new("abc");
        uint32_t number = 0;
        TEST_CHECK(blk_lsp_document_open(
                       world.lsp, document, piece("file:///a"), piece("c"), &number) == BLK_OK);
        TEST_CHECK(!theirs_is_open);
        if (index == 3) server_expect(&world, "textDocument/didOpen");
        TEST_CHECK(hover(number) == BLK_OK);
        edit_one(document, 0, 1, "x");
        TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
        TEST_CHECK(blk_lsp_document_saved(world.lsp, number) == BLK_OK);
        if (index == 4) server_expect(&world, "textDocument/didSave");
        TEST_CHECK(hover(number) == BLK_OK);
        // One that asks for it later has all of it before the next question.
        server_say(&world, "{'id':1,'method':'client/registerCapability','params':{"
                           "'registrations':[{'id':'1','method':'textDocument/didOpen'},"
                           "{'id':'2','method':'textDocument/didChange',"
                           "'registerOptions':{'syncKind':1}}]}}");
        TEST_CHECK(server_event(&world).kind == BLK_LSP_TOLD);
        server_expect(&world, NULL);
        server_expect(&world, index == 3 ? "textDocument/didChange" : "textDocument/didOpen");
        TEST_CHECK(hover(number) == BLK_OK);
        blk_lsp_document_close(world.lsp, number);
        TEST_CHECK(blk_document_destroy(document) == BLK_OK);
        blk_lsp_destroy(world.lsp);
    }
}

// What a server says of a file, with its version if it is not zero, and in a rename too, which was
// asked now.
static bool said_is_old(uint32_t number, uint32_t version) {
    char said[32] = "";
    if (version > 0) (void)snprintf(said, sizeof(said), ",'version':%u", version);
    char body[256];
    (void)snprintf(body, sizeof(body),
        "{'method':'textDocument/publishDiagnostics','params':{'uri':'file:///a'%s,"
        "'diagnostics':[]}}",
        said);
    server_say(&world, body);
    const blk_lsp_event event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_TOLD && event.document == number);
    const blk_lsp_question question = {
        .size = sizeof(question), .method = BLK_LSP_TEXT_DOCUMENT_HOVER, .document = number};
    uint32_t request = 0;
    const blk_result asked = blk_lsp_question_ask(world.lsp, &question, &request);
    if (asked != BLK_OK) return event.is_old == 1;
    server_expect(&world, "textDocument/hover");
    (void)snprintf(body, sizeof(body),
        version > 0 ? "{'id':%u,'result':{'documentChanges':[{'textDocument':{'uri':'file:///a'%s},"
                      "'edits':[]}]}}"
                    : "{'id':%u,'result':{'changes':{'file:///a':[]%s}}}",
        request, said);
    server_say(&world, body);
    const blk_lsp_event answered = server_event(&world);
    TEST_CHECK(answered.kind == BLK_LSP_ANSWERED && answered.document == number);
    const blk_lsp_answer answer = {.lsp = world.lsp, .value = answered.value};
    blk_lsp_file_edit file = {.is_old = 9};
    uint32_t count = 0;
    TEST_CHECK(blk_lsp_files_get(&answer, &file, 1, &count) == BLK_OK && count == 1);
    TEST_CHECK(file.document == number && file.is_old == event.is_old);
    // An answer says no version: it is of the text that the server had when it was asked.
    if (version == 0) TEST_CHECK(answered.is_old == event.is_old);
    return event.is_old == 1;
}

// A server that is told when a file opens and when it is saved, and not what changes, has the text
// of the last time that it was told, and says the version that it got when the file was opened.
static void the_text_of_the_file(void) {
    static const struct {
        const char *sync;
        bool is_told; // Of each change.
        bool opens;
    } servers[] = {
        {"{'openClose':true,'change':0,'save':true}", false, true},
        {"{'openClose':true,'save':true}", false, true},
        {"{'openClose':true}", false, true},
        {"{'save':true}", false, false},
        {"{'openClose':true,'change':1,'save':true}", true, true},
        {"1", true, true},
        {"2", true, true},
    };
    for (uint32_t index = 0; index < sizeof(servers) / sizeof(servers[0]); index += 1) {
        const bool is_told = servers[index].is_told;
        const bool has_file = servers[index].opens && !is_told;
        for (uint32_t with_version = 0; with_version < 2; with_version += 1) {
            // One that was never told of the file knows no version of it.
            if (with_version == 1 && !servers[index].opens) continue;
            char capabilities[128];
            (void)snprintf(capabilities, sizeof(capabilities),
                "{'hoverProvider':true,'textDocumentSync':%s}", servers[index].sync);
            begin(capabilities);
            blk_document *document = document_new("abc");
            uint32_t number = 0;
            TEST_CHECK(blk_lsp_document_open(
                           world.lsp, document, piece("file:///a"), piece("c"), &number) == BLK_OK);
            (void)their_read(BLK_ENCODING_UTF16);
            uint32_t version = with_version;
            TEST_CHECK(!said_is_old(number, version));
            for (uint32_t key = 0; key < 3; key += 1) {
                edit_one(document, 0, 1, "x");
                TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
                (void)their_read(BLK_ENCODING_UTF16);
                if (is_told && with_version == 1) version += 1;
                TEST_CHECK(said_is_old(number, version) == has_file);
                if (is_told && with_version == 1) TEST_CHECK(said_is_old(number, version - 1U));
                // The text of the file again, without saving it.
                TEST_CHECK(blk_document_undo(document, NULL) == BLK_OK);
                TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
                (void)their_read(BLK_ENCODING_UTF16);
                if (is_told && with_version == 1) version += 1;
                TEST_CHECK(!said_is_old(number, version));
                TEST_CHECK(blk_document_redo(document, NULL) == BLK_OK);
                TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
                TEST_CHECK(blk_lsp_document_saved(world.lsp, number) == BLK_OK);
                (void)their_read(BLK_ENCODING_UTF16);
                if (is_told && with_version == 1) version += 1;
                TEST_CHECK(!said_is_old(number, version));
                TEST_CHECK(
                    blk_document_newline_set(document,
                        key % 2U == 0 ? BLK_NEWLINE_CRLF : BLK_NEWLINE_LF, 0, NULL) == BLK_OK);
                TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
                TEST_CHECK(!said_is_old(number, version));
            }
            end(document, number);
        }
    }
}

// A question that waits for its answer.
static uint32_t ask_hover(uint32_t number) {
    const blk_lsp_question question = {
        .size = sizeof(question), .method = BLK_LSP_TEXT_DOCUMENT_HOVER, .document = number};
    uint32_t request = 0;
    TEST_CHECK(blk_lsp_question_ask(world.lsp, &question, &request) == BLK_OK && request > 0);
    server_expect(&world, "textDocument/hover");
    return request;
}

// Whether its answer is old, which the files that it has say too.
static bool answer_is_old(uint32_t number, uint32_t request) {
    char body[128];
    (void)snprintf(body, sizeof(body), "{'id':%u,'result':{'changes':{'file:///a':[]}}}", request);
    server_say(&world, body);
    const blk_lsp_event event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_ANSWERED && event.document == number);
    TEST_CHECK(event.request == request);
    const blk_lsp_answer answer = {.lsp = world.lsp, .value = event.value};
    blk_lsp_file_edit file = {.is_old = 9};
    uint32_t count = 0;
    TEST_CHECK(blk_lsp_files_get(&answer, &file, 1, &count) == BLK_OK && count == 1);
    TEST_CHECK(file.is_old == event.is_old);
    return event.is_old == 1;
}

// The file is saved between the question and its answer, which is of the text that it had (#664).
static void saved_before_the_answer(void) {
    static const char *const servers[] = {"{'openClose':true,'change':0,'save':true}",
        "{'openClose':true}", "{'openClose':true,'change':2,'save':true}"};
    for (uint32_t index = 0; index < 3; index += 1) {
        const bool reads_file = index < 2;
        char capabilities[128];
        (void)snprintf(capabilities, sizeof(capabilities),
            "{'hoverProvider':true,'textDocumentSync':%s}", servers[index]);
        begin(capabilities);
        blk_document *document = document_new("abc");
        uint32_t number = 0;
        TEST_CHECK(blk_lsp_document_open(
                       world.lsp, document, piece("file:///a"), piece("c"), &number) == BLK_OK);
        (void)their_read(BLK_ENCODING_UTF16);
        // Saving what the server has already changes nothing.
        uint32_t request = ask_hover(number);
        TEST_CHECK(blk_lsp_document_saved(world.lsp, number) == BLK_OK);
        (void)their_read(BLK_ENCODING_UTF16);
        TEST_CHECK(!answer_is_old(number, request));
        edit_one(document, 0, 1, "x");
        TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
        (void)their_read(BLK_ENCODING_UTF16);
        TEST_CHECK(answer_is_old(number, ask_hover(number)) == reads_file);
        request = ask_hover(number);
        TEST_CHECK(blk_lsp_document_saved(world.lsp, number) == BLK_OK);
        (void)their_read(BLK_ENCODING_UTF16);
        TEST_CHECK(answer_is_old(number, request) == reads_file);
        TEST_CHECK(!answer_is_old(number, ask_hover(number)));
        end(document, number);
    }
}

static uint32_t content_of(const blk_document *document) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(document, &info) == BLK_OK);
    return info.content;
}

// Whatever is written, undone and saved: what is not old is of the text of now, and what a server
// says of the text that it has is not old.
static void old_is_another_text(void) {
    static const char *const servers[] = {
        "{'openClose':true,'save':true}", "{'openClose':true}", "2", "1"};
    test_random random = {.state = 454};
    for (uint32_t round = 0; round < 16; round += 1) {
        const bool reads_file = round % 4U < 2;
        char capabilities[128];
        (void)snprintf(capabilities, sizeof(capabilities),
            "{'hoverProvider':true,'textDocumentSync':%s}", servers[round % 4U]);
        begin(capabilities);
        blk_document *document = document_new("one\ntwo\n");
        uint32_t number = 0;
        uint32_t olds = 0;
        uint32_t lates = 0;
        TEST_CHECK(blk_lsp_document_open(
                       world.lsp, document, piece("file:///a"), piece("c"), &number) == BLK_OK);
        (void)their_read(BLK_ENCODING_UTF16);
        uint32_t file = content_of(document);
        uint32_t waits = 0; // A question, or zero.
        uint32_t asked = 0; // The text that the server had then.
        uint32_t turn_asked = 0;
        for (uint32_t turn = 0; turn < 200; turn += 1) {
            if (waits == 0) {
                waits = ask_hover(number);
                asked = reads_file ? file : content_of(document);
                turn_asked = turn;
            }
            if (test_random_next(&random) % 4U == 0) {
                TEST_CHECK(blk_lsp_document_saved(world.lsp, number) == BLK_OK);
                (void)their_read(BLK_ENCODING_UTF16);
                file = content_of(document);
                // The server reads it.
                uint64_t bytes = 0;
                TEST_CHECK(blk_text_read(
                               blk_document_text(document), 0, theirs, TEXT_MAX, &bytes) == BLK_OK);
                theirs_bytes = (uint32_t)bytes;
            } else {
                (void)any_command(document, &random, 300);
                TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
                (void)their_read(BLK_ENCODING_UTF16);
            }
            const bool is_old = said_is_old(number, (uint32_t)theirs_version);
            TEST_CHECK(said_is_old(number, 0) == is_old);
            TEST_CHECK(is_old || is_same(document));
            TEST_CHECK(!is_old || (reads_file && file != content_of(document)));
            olds += is_old ? 1U : 0U;
            if (test_random_next(&random) % 3U > 0) continue;
            // It may be old too if the text is the same one again.
            TEST_CHECK(answer_is_old(number, waits) || asked == content_of(document));
            lates += turn > turn_asked ? 1U : 0U;
            waits = ask_hover(number);
            asked = reads_file ? file : content_of(document);
            turn_asked = turn;
            TEST_CHECK(answer_is_old(number, waits) == is_old);
            waits = 0;
        }
        TEST_CHECK(lates > 10);
        TEST_CHECK(reads_file ? olds > 50 : olds == 0);
        end(document, number);
    }
}

static void saved(void) {
    begin("{'textDocumentSync':{'openClose':true,'change':2,'save':{'includeText':true}}}");
    blk_document *document = document_new("a\"\n");
    uint32_t number = 0;
    TEST_CHECK(blk_lsp_document_open(
                   world.lsp, document, piece("file:///a"), piece("c"), &number) == BLK_OK);
    TEST_CHECK(blk_lsp_document_saved(world.lsp, number) == BLK_OK);
    server_expect(&world, "textDocument/didOpen");
    TEST_CHECK(
        bk_json_is_text(&world.json, server_at(&world, "params.textDocument.languageId"), "c"));
    theirs_is_open = true;
    server_expect(&world, "textDocument/didSave");
    TEST_CHECK(bk_json_is_text(&world.json, server_at(&world, "params.text"), "a\"\n"));
    end(document, number);
}

// The document gives a number again after 4,294,967,296 edits, and its text is another one.
static void the_same_number_long_after(void) {
    begin("{'textDocumentSync':2}");
    blk_document *document = document_new("one");
    uint32_t number = 0;
    TEST_CHECK(blk_lsp_document_open(
                   world.lsp, document, piece("file:///a"), piece("c"), &number) == BLK_OK);
    edit_one(document, 0, 0, "a");
    TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
    (void)their_read(BLK_ENCODING_UTF16);
    TEST_CHECK(is_same(document));
    bk_document *inside = bk_api_document(document);
    inside->content_count = inside->content + UINT32_MAX;
    inside->version += UINT32_MAX;
    edit_one(document, 0, 0, "b");
    TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
    (void)their_read(BLK_ENCODING_UTF16);
    TEST_CHECK(is_same(document));
    end(document, number);
}

// As above, but the server did not get the text of before either: it only wants the ones of the
// disk.
static void the_same_number_since_it_was_saved(void) {
    begin("{'hoverProvider':true,'textDocumentSync':{'openClose':true,'save':true}}");
    blk_document *document = document_new("one");
    uint32_t number = 0;
    TEST_CHECK(blk_lsp_document_open(
                   world.lsp, document, piece("file:///a"), piece("c"), &number) == BLK_OK);
    edit_one(document, 0, 0, "a");
    TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
    TEST_CHECK(blk_lsp_document_saved(world.lsp, number) == BLK_OK);
    const bk_lsp_client *client = &world.lsp->client;
    bk_lsp_document *one = bk_lsp_sync_get(&world.lsp->sync, number);
    TEST_CHECK(!bk_lsp_sync_is_behind(client, one));
    bk_document *inside = bk_api_document(document);
    inside->content_count = inside->content + UINT32_MAX;
    inside->version += UINT32_MAX;
    edit_one(document, 0, 0, "b");
    TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
    TEST_CHECK(one->their_content == one->content && bk_lsp_sync_is_behind(client, one));
    end(document, number);
}

// A server takes so many versions of a text. Closed and opened again, it starts with the first.
static void no_more_versions(void) {
    begin("{'textDocumentSync':2,'hoverProvider':true}");
    blk_document *document = document_new("one");
    uint32_t number = 0;
    TEST_CHECK(blk_lsp_document_open(
                   world.lsp, document, piece("file:///a"), piece("c"), &number) == BLK_OK);
    (void)their_read(BLK_ENCODING_UTF16);
    bk_lsp_sync_get(&world.lsp->sync, number)->version = INT32_MAX - 1;
    edit_one(document, 0, 0, "a");
    TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
    (void)their_read(BLK_ENCODING_UTF16);
    TEST_CHECK(theirs_version == INT32_MAX && is_same(document));
    const blk_lsp_question question = {
        .size = sizeof(question), .method = BLK_LSP_TEXT_DOCUMENT_HOVER, .document = number};
    uint32_t request = 0;
    for (uint32_t turn = 0; turn < 3; turn += 1) {
        edit_one(document, 0, 0, "b");
        TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_LIMIT_REACHED);
        TEST_CHECK(blk_lsp_question_ask(world.lsp, &question, &request) == BLK_LIMIT_REACHED);
        // What waits goes when something else was sent, and this one does not.
        TEST_CHECK(
            blk_lsp_tell(world.lsp, BLK_LSP_SET_TRACE, piece("{\"value\":\"off\"}")) == BLK_OK);
        (void)their_read(BLK_ENCODING_UTF16);
        TEST_CHECK(theirs_version == INT32_MAX && !is_same(document));
    }
    blk_lsp_document_close(world.lsp, number);
    TEST_CHECK(blk_lsp_document_open(
                   world.lsp, document, piece("file:///a"), piece("c"), &number) == BLK_OK);
    (void)their_read(BLK_ENCODING_UTF16);
    TEST_CHECK(theirs_version == 1 && is_same(document));
    TEST_CHECK(blk_lsp_question_ask(world.lsp, &question, &request) == BLK_INVALID);
    end(document, number);
}

typedef enum hold_end {
    HOLD_ANSWERED,
    HOLD_FAILED,
    HOLD_CANCELLED,
    HOLD_SAVED,
    HOLD_CLOSED,
    HOLD_ENDS,
} hold_end;

static void hold_ends(hold_end how, uint32_t request, uint32_t number) {
    char body[128];
    const char *said = how == HOLD_ANSWERED ? "'result':{'label':'a'}"
                                            : "'error':{'code':-32801,'message':'no'}";
    if (how == HOLD_ANSWERED || how == HOLD_FAILED) {
        (void)snprintf(body, sizeof(body), "{'id':%u,%s}", request, said);
        server_say(&world, body);
        const blk_lsp_event event = server_event(&world);
        TEST_CHECK(event.kind == (how == HOLD_ANSWERED ? BLK_LSP_ANSWERED : BLK_LSP_FAILED));
        TEST_CHECK(event.request == request && event.is_old == 0);
    } else if (how == HOLD_CANCELLED) {
        TEST_CHECK(blk_lsp_cancel(world.lsp, request) == BLK_OK);
        server_expect(&world, "$/cancelRequest");
    } else if (how == HOLD_SAVED) {
        TEST_CHECK(blk_lsp_document_saved(world.lsp, number) == BLK_OK);
    } else {
        blk_lsp_document_close(world.lsp, number);
        server_expect(&world, "textDocument/didClose");
    }
}

/// What changes waits for an answer that is only good with the text of when it was asked (#824).
static void changes_wait_for_an_answer(void) {
    for (hold_end how = HOLD_ANSWERED; how < HOLD_ENDS; how += 1) {
        server_open(&world, 0, 0);
        server_start(&world, "{'positionEncoding':'utf-8','hoverProvider':true,"
                             "'completionProvider':{'resolveProvider':true},"
                             "'textDocumentSync':{'openClose':true,'change':2,'save':true}}");
        blk_document *document = document_new("let m = HashMa");
        uint32_t number = 0;
        TEST_CHECK(blk_lsp_document_open(
                       world.lsp, document, piece("file:///a"), piece("rust"), &number) == BLK_OK);
        theirs_is_open = false;
        (void)their_read(BLK_ENCODING_UTF8);
        uint32_t request = 0;
        TEST_CHECK(blk_lsp_ask(world.lsp, BLK_LSP_COMPLETION_ITEM_RESOLVE,
                       piece("{\"label\":\"HashMap\"}"), 0, &request) == BLK_OK);
        server_expect(&world, "completionItem/resolve");
        TEST_CHECK(blk_lsp_document_hold(world.lsp, number, 0) == BLK_NOTHING_TO_DO);
        TEST_CHECK(blk_lsp_document_hold(world.lsp, number, request + 1U) == BLK_NOTHING_TO_DO);
        TEST_CHECK(blk_lsp_document_hold(world.lsp, number + 1U, request) == BLK_INVALID);
        TEST_CHECK(blk_lsp_document_hold(world.lsp, number, request) == BLK_OK);
        const blk_lsp_question question = {
            .size = sizeof(question), .method = BLK_LSP_TEXT_DOCUMENT_HOVER, .document = number};
        uint32_t asked = 0;
        for (uint32_t turn = 0; turn < 2; turn += 1) {
            edit_one(document, 14, 14, "p");
            TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
            TEST_CHECK(!server_next(&world));
            // It would be about the text of before.
            TEST_CHECK(blk_lsp_question_ask(world.lsp, &question, &asked) == BLK_LIMIT_REACHED);
        }
        hold_ends(how, request, number);
        if (how != HOLD_CLOSED) {
            TEST_CHECK(their_read(BLK_ENCODING_UTF8) == 0 && is_same(document));
            // From then on it is as before: only what changes goes, and at once.
            edit_one(document, 0, 0, "\n");
            TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
            TEST_CHECK(their_read(BLK_ENCODING_UTF8) == 1 && is_same(document));
            TEST_CHECK(blk_lsp_question_ask(world.lsp, &question, &asked) == BLK_OK);
            blk_lsp_document_close(world.lsp, number);
        }
        TEST_CHECK(blk_document_destroy(document) == BLK_OK);
        TEST_CHECK(world.memory.alive == 1);
        blk_lsp_destroy(world.lsp);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(always_the_same),
        TEST_CASE(changes_wait_for_an_answer),
        TEST_CASE(without_room),
        TEST_CASE(every_room_left),
        TEST_CASE(longer_than_the_room),
        TEST_CASE(around_all_of_the_room),
        TEST_CASE(too_long_for_going_again),
        TEST_CASE(nearly_full),
        TEST_CASE(opened_early_and_twice),
        TEST_CASE(among_many),
        TEST_CASE(the_same_disk),
        TEST_CASE(registered_later),
        TEST_CASE(nothing_to_tell),
        TEST_CASE(several_letters_at_once),
        TEST_CASE(registered_how),
        TEST_CASE(asked_without_telling),
        TEST_CASE(the_text_of_the_file),
        TEST_CASE(saved_before_the_answer),
        TEST_CASE(old_is_another_text),
        TEST_CASE(the_same_number_long_after),
        TEST_CASE(the_same_number_since_it_was_saved),
        TEST_CASE(no_more_versions),
        TEST_CASE(saved),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

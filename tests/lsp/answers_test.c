// What a server answers, as places and changes of the text.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/server.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static server world;
static blk_document *document;
static const blk_text *text;

// The columns of UTF-16 of the second line are 0, 2, 3 and 4.
#define TEXT "ab\n\xF0\x9F\x98\x80 \xC3\xB1x\nlast\n"
#define RANGE(line, start, end)                                                                    \
    "'range':{'start':{'line':" #line ",'character':" #start "},'end':{'line':" #line              \
    ",'character':" #end "}}"

static void begin(void) {
    server_open(&world, 0, 0);
    server_start(&world, "{}");
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator(&world.memory),
        .text = (const uint8_t *)TEXT,
        .text_bytes = strlen(TEXT),
        .text_bytes_max = 1U << 20U};
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    text = blk_document_text(document);
}

static void end(void) {
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    blk_lsp_destroy(world.lsp);
    TEST_CHECK(world.memory.alive == 0);
}

// The client gets this value.
static uint32_t say(const char *value) {
    char body[4096];
    const int32_t bytes = snprintf(body, sizeof(body),
        "{'jsonrpc':'2.0','method':'telemetry/event','params':{'value':%s}}", value);
    TEST_CHECK(bytes > 0 && (size_t)bytes < sizeof(body));
    server_say(&world, body);
    const blk_lsp_event event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_TOLD);
    return blk_lsp_value_of(world.lsp, event.value, "value");
}

static void a_reserved_that_is_not_zero(void) {
    begin();
    const blk_lsp_answer odd = {.lsp = world.lsp, .text = text, .value = say("[]"), .reserved = 1};
    uint32_t count = 9;
    uint32_t more = 9;
    uint8_t words[8];
    blk_lsp_signatures signatures = {.size = sizeof(signatures)};
    TEST_CHECK(blk_lsp_items_get(&odd, NULL, 0, &count) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_lsp_around_get(&odd, NULL, 0, &count) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_lsp_edits_get(&odd, NULL, 0, &count) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_lsp_files_get(&odd, NULL, 0, &count) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_lsp_references_get(&odd, NULL, 0, &count) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_lsp_symbols_get(&odd, NULL, NULL, 0, &count) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_lsp_folds_get(&odd, NULL, 0, &count) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_lsp_numbers_get(&odd, NULL, 0, &count) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_lsp_token_edits_get(&odd, NULL, 0, &count, NULL, 0) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_lsp_proposals_get(&odd, NULL, 0, &count, &more) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_lsp_suggestions_get(&odd, NULL, 0, &count) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_lsp_problems_get(&odd, 0, NULL, 0, &count) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_lsp_actions_get(&odd, NULL, 0, &count) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_lsp_signatures_get(&odd, &signatures) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_lsp_words_get(&odd, words, sizeof(words), &count, &more) == BLK_UNSUPPORTED);
    TEST_CHECK(count == 9 && more == 9);
    end();
}

static const blk_lsp_answer *from(uint32_t value) {
    static blk_lsp_answer answer;
    answer = (blk_lsp_answer){.lsp = world.lsp, .text = text, .place = 5, .value = value};
    return &answer;
}

static bool is_text(blk_piece piece, const char *wanted) {
    return piece.text_bytes == strlen(wanted) && memcmp(piece.text, wanted, strlen(wanted)) == 0;
}

static void items(void) {
    begin();
    blk_lsp_item found[3];
    uint32_t count = 9;
    uint32_t value = say("[{" RANGE(1, 2, 4) ",'kind':2},{'position':{'line':2,'character':1}},"
                                             "{'nothing':1},{" RANGE(9, 0, 1) "}]");
    TEST_CHECK(blk_lsp_items_get(from(value), found, 3, &count) == BLK_OK);
    TEST_CHECK(count == 3);
    TEST_CHECK(found[0].start == 7 && found[0].end == 10 && found[0].kind == 2);
    TEST_CHECK(found[1].start == 13 && found[1].end == 13 && found[1].kind == 0);
    // After the last line it is the end of the text.
    TEST_CHECK(found[2].start == strlen(TEXT) && found[2].end == strlen(TEXT));
    TEST_CHECK(blk_lsp_value_of(world.lsp, found[0].value, "kind") != BLK_LSP_NONE);
    // Only one fits, and it says how many there are.
    TEST_CHECK(blk_lsp_items_get(from(value), found, 1, &count) == BLK_LIMIT_REACHED);
    TEST_CHECK(count == 3);
    value = say("null");
    TEST_CHECK(blk_lsp_items_get(from(value), NULL, 0, &count) == BLK_OK && count == 0);
    TEST_CHECK(blk_lsp_items_get(from(BLK_LSP_NONE), NULL, 0, &count) == BLK_OK);
    TEST_CHECK(count == 0);
    end();
}

static void ranges_around(void) {
    begin();
    blk_range ranges[4];
    uint32_t count = 0;
    const uint32_t value = say(
        "{" RANGE(0, 1, 2) ",'parent':{" RANGE(0, 0, 2) ",'parent':{" RANGE(0, 0, 99) "}}}");
    TEST_CHECK(blk_lsp_around_get(from(value), ranges, 4, &count) == BLK_OK);
    TEST_CHECK(count == 3);
    TEST_CHECK(ranges[0].start == 1 && ranges[0].end == 2);
    TEST_CHECK(ranges[1].start == 0 && ranges[1].end == 2);
    TEST_CHECK(ranges[2].start == 0 && ranges[2].end == 2);
    TEST_CHECK(blk_lsp_around_get(from(value), ranges, 2, &count) == BLK_LIMIT_REACHED);
    end();
}

static void edits(void) {
    begin();
    blk_edit found[4];
    uint32_t count = 0;
    // They come in any order, and two at one place stay in theirs.
    uint32_t value = say("[{" RANGE(2, 0, 4) ",'newText':'z'},{" RANGE(0, 1,
        1) ",'newText':'1'},{" RANGE(0, 1, 1) ",'newText':'2'},{" RANGE(1, 0, 2) ",'newText':''}]");
    TEST_CHECK(blk_lsp_edits_get(from(value), found, 4, &count) == BLK_OK);
    TEST_CHECK(count == 4);
    TEST_CHECK(found[0].start == 1 && found[0].text[0] == '1');
    TEST_CHECK(found[1].start == 1 && found[1].text[0] == '2');
    TEST_CHECK(found[2].start == 3 && found[2].end == 7 && found[2].text_bytes == 0);
    TEST_CHECK(found[3].start == 12 && found[3].end == 16);
    // A command takes them as they are.
    const blk_command command = {.size = sizeof(command), .edits = found, .count = count};
    TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_OK);
    TEST_CHECK(blk_text_end(blk_document_text(document)).byte == strlen("a12b\n \xC3\xB1x\nz\n"));
    text = blk_document_text(document);
    value = say("[{" RANGE(0, 0, 2) ",'newText':''},{" RANGE(0, 1, 3) ",'newText':''}]");
    TEST_CHECK(blk_lsp_edits_get(from(value), found, 4, &count) == BLK_INVALID);
    TEST_CHECK(blk_lsp_edits_get(from(value), found, 1, &count) == BLK_LIMIT_REACHED);
    TEST_CHECK(count == 2);
    end();
}

// How a server says "up to the end", also with what a program writes for the largest number that it
// has (#816).
static void edits_up_to_the_end(void) {
    static const char *const ends[] = {"4", "4294967295", "4294967296", "9007199254740991",
        "18446744073709551616", "100000000000000000000000", "1.7976931348623157e+308", "1E10"};
    begin();
    for (uint32_t index = 0; index < sizeof(ends) / sizeof(ends[0]); index += 1) {
        char json[512];
        blk_edit found[2];
        uint32_t count = 0;
        // All of the text goes away, and another one comes.
        (void)snprintf(json, sizeof(json),
            "[{'range':{'start':{'line':0,'character':0},'end':{'line':%s,'character':0}},"
            "'newText':''},{" RANGE(0, 0, 0) ",'newText':'x'}]",
            ends[index]);
        uint32_t value = say(json);
        TEST_CHECK(blk_lsp_edits_get(from(value), found, 2, &count) == BLK_OK && count == 2);
        TEST_CHECK(found[0].start == 0 && found[0].end == 0 && found[0].text_bytes == 1);
        TEST_CHECK(found[1].start == 0 && found[1].end == strlen(TEXT));
        (void)snprintf(json, sizeof(json),
            "[{'range':{'start':{'line':0,'character':1},'end':{'line':0,'character':%s}},"
            "'newText':''}]",
            ends[index]);
        value = say(json);
        TEST_CHECK(blk_lsp_edits_get(from(value), found, 2, &count) == BLK_OK && count == 1);
        TEST_CHECK(found[0].start == 1 && found[0].end == 2);
    }
    end();
}

// Half of what a server wants to do is worse than nothing (#816).
static void edits_with_one_that_makes_no_sense(void) {
    static const char *const odd[] = {
        "{'range':{'start':{'line':0,'character':0},'end':{'line':-1,'character':0}},'newText':''}",
        "{'range':{'start':{'line':0,'character':-1},'end':{'line':0,'character':0}},'newText':''}",
        "{'range':{'start':{'line':0,'character':0},'end':{'line':1.5,'character':0}},"
        "'newText':''}",
        "{'range':{'start':{'line':0,'character':0},'end':{'line':-1e99,'character':0}},"
        "'newText':''}",
        "{'range':{'start':{'line':0,'character':0},'end':{'line':'1','character':0}},"
        "'newText':''}",
        "{'range':null,'newText':'x'}", "{'newText':'x'}", "{" RANGE(0, 0, 1) "}",
        "{" RANGE(0, 0, 1) ",'snippet':{'kind':'snippet','value':'$1'}}",
        "{" RANGE(0, 0, 1) ",'newText':null}", "null", "7"};
    begin();
    for (uint32_t index = 0; index < 3U * (sizeof(odd) / sizeof(odd[0])); index += 1) {
        static const char right[] = "{" RANGE(1, 0, 1) ",'newText':'y'}";
        const char *wrong = odd[index / 3U];
        const uint32_t kind = index % 3U; // Before, after, or alone.
        char json[512];
        (void)snprintf(json, sizeof(json), "[%s%s%s]", kind == 0 ? right : wrong,
            kind == 2 ? "" : ",", kind == 0 ? wrong : (kind == 1 ? right : ""));
        blk_edit found[2];
        uint32_t count = 0;
        const uint32_t value = say(json);
        const uint32_t all = kind == 2 ? 1 : 2;
        // An app that asks first how many there are knows that there is something.
        TEST_CHECK(blk_lsp_edits_get(from(value), NULL, 0, &count) == BLK_LIMIT_REACHED);
        TEST_CHECK(count == all);
        TEST_CHECK(blk_lsp_edits_get(from(value), found, 2, &count) == BLK_INVALID);
        TEST_CHECK(count == all);
    }
    end();
}

static void files(void) {
    begin();
    blk_lsp_file_edit found[4];
    uint32_t count = 0;
    uint32_t number = 0;
    const blk_piece address = {.text = (const uint8_t *)"file:///a", .text_bytes = 9};
    const blk_piece language = {.text = (const uint8_t *)"c", .text_bytes = 1};
    TEST_CHECK(blk_lsp_document_open(world.lsp, document, address, language, &number) == BLK_OK);
    uint32_t value = say(
        "{'changes':{'file:///x':[]},'documentChanges':["
        "{'textDocument':{'uri':'file:///a','version':77},'edits':[]},"
        "{'kind':'create','uri':'file:///n','options':{'ignoreIfExists':true}},"
        "{'kind':'rename','oldUri':'file:///n','newUri':'file:///m','options':{'overwrite':true}},"
        "{'kind':'delete','uri':'file:///m','options':{'recursive':true}}]}");
    TEST_CHECK(blk_lsp_files_get(from(value), found, 4, &count) == BLK_OK && count == 4);
    TEST_CHECK(found[0].kind == BLK_LSP_FILE_EDITED && found[0].document == number);
    TEST_CHECK(found[0].is_old == 1);
    TEST_CHECK(found[1].kind == BLK_LSP_FILE_CREATED);
    TEST_CHECK(found[1].flags == BLK_LSP_FILE_MAY_BE_THERE && found[1].edits == BLK_LSP_NONE);
    TEST_CHECK(found[2].kind == BLK_LSP_FILE_RENAMED && is_text(found[2].address_new, "file:///m"));
    TEST_CHECK(found[2].flags == BLK_LSP_FILE_OVERWRITES && is_text(found[2].address, "file:///n"));
    TEST_CHECK(found[3].kind == BLK_LSP_FILE_DELETED && found[3].flags == BLK_LSP_FILE_WITH_ALL);
    // The old way has no versions.
    value = say("{'changes':{'file:///a':[{" RANGE(0, 0, 1) ",'newText':'q'}],'file:///b':[]}}");
    TEST_CHECK(blk_lsp_files_get(from(value), found, 4, &count) == BLK_OK && count == 2);
    TEST_CHECK(found[0].document == number && found[0].is_old == 0);
    TEST_CHECK(found[1].document == 0 && is_text(found[1].address, "file:///b"));
    blk_edit edit = {.start = 9};
    TEST_CHECK(blk_lsp_edits_get(from(found[0].edits), &edit, 1, &count) == BLK_OK);
    TEST_CHECK(edit.start == 0 && edit.end == 1);
    // Whatever is done to it, the app knows which of its documents it is.
    value = say("{'documentChanges':[{'kind':'create','uri':'file:///a'},"
                "{'kind':'rename','oldUri':'file:///a','newUri':'file:///b'},"
                "{'kind':'delete','uri':'file:///a'},"
                "{'kind':'rename','oldUri':'file:///b','newUri':'file:///a'}]}");
    TEST_CHECK(blk_lsp_files_get(from(value), found, 4, &count) == BLK_OK && count == 4);
    for (uint32_t at = 0; at < 3U; at += 1) {
        TEST_CHECK(found[at].document == number && found[at].is_old == 0);
    }
    TEST_CHECK(found[3].document == 0); // It is of the old address.
    // One that makes no sense stops all of them: half of a change is worse than none.
    value = say("{'documentChanges':[{'kind':'burn','uri':'file:///a'}]}");
    TEST_CHECK(blk_lsp_files_get(from(value), found, 4, &count) == BLK_INVALID);
    value = say("{}");
    TEST_CHECK(blk_lsp_files_get(from(value), found, 4, &count) == BLK_OK && count == 0);
    blk_lsp_document_close(world.lsp, number);
    end();
}

static void references(void) {
    begin();
    blk_reference found[4];
    uint32_t count = 0;
    const uint32_t value = say("[{'uri':'file:///a'," RANGE(3, 4,
        5) "},"
           "{'targetUri':'file:///b','targetRange':{},'targetSelectionRange':{'start':{'line':1,"
           "'character':2},'end':{'line':3,'character':4}}},"
           "{'name':'s','location':{'uri':'file:///c'}},{'uri':'file:///d'}]");
    TEST_CHECK(blk_lsp_references_get(from(value), found, 4, &count) == BLK_OK && count == 3);
    TEST_CHECK(is_text(found[0].file, "file:///a") && found[0].line == 3 && found[0].unit == 4);
    TEST_CHECK(is_text(found[1].file, "file:///b") && found[1].line_end == 3);
    TEST_CHECK(is_text(found[2].file, "file:///c") && found[2].line == 0);
    // One that ends before it starts is turned, as `Range` of VS Code does.
    const uint32_t turned = say("[{'uri':'file:///a'," RANGE(3, 5, 4) "}]");
    TEST_CHECK(blk_lsp_references_get(from(turned), found, 4, &count) == BLK_OK && count == 1);
    TEST_CHECK(found[0].unit == 4 && found[0].unit_end == 5);
    // Half of a range is none, whichever half it is.
    const uint32_t half = say(
        "[{'name':'s','location':{'uri':'file:///a','range':{'start':{'line':3,'character':4}}}},"
        "{'name':'s','location':{'uri':'file:///a','range':{'end':{'line':3,'character':4}}}}]");
    TEST_CHECK(blk_lsp_references_get(from(half), found, 4, &count) == BLK_OK && count == 2);
    for (uint32_t at = 0; at < count; at += 1) {
        TEST_CHECK(found[at].line == 0 && found[at].unit == 0);
        TEST_CHECK(found[at].line_end == 0 && found[at].unit_end == 0);
    }
    // `definition` may be one alone.
    const uint32_t one = say("{'uri':'file:///a'," RANGE(3, 4, 5) "}");
    TEST_CHECK(blk_lsp_references_get(from(one), found, 4, &count) == BLK_OK && count == 1);
    end();
}

static void symbols(void) {
    begin();
    blk_symbol found[4];
    uint32_t values[4];
    uint32_t count = 0;
    uint32_t value = say("[{'name':'a'," RANGE(
        0, 0, 2) ",'data':[{'x':1}],'children':["
                 "{'name':'b'," RANGE(0, 0, 1) ",'children':[{'name':'c'," RANGE(
                     0, 0, 1) "}]}]},{'name':'d'," RANGE(1, 0, 2) ",'children':[]}]");
    TEST_CHECK(blk_lsp_symbols_get(from(value), found, values, 4, &count) == BLK_OK);
    TEST_CHECK(count == 4);
    TEST_CHECK(found[0].depth == 0 && found[1].depth == 1 && found[2].depth == 2);
    TEST_CHECK(found[3].depth == 0 && found[3].start == 3 && found[3].end == 7);
    TEST_CHECK(blk_lsp_value_of(world.lsp, values[3], "name") != BLK_LSP_NONE);
    TEST_CHECK(blk_symbols_mark(found, count, NULL, 0) == BLK_OK);
    TEST_CHECK(found[2].parent == 1 && found[3].parent == UINT32_MAX);
    value = say("[{'name':'a','location':{'uri':'file:///a'," RANGE(0, 0, 1) "}}]");
    TEST_CHECK(blk_lsp_symbols_get(from(value), found, values, 4, &count) == BLK_OK);
    TEST_CHECK(count == 1 && found[0].end == 1);
    value = say("[{'name':'a'}]");
    TEST_CHECK(blk_lsp_symbols_get(from(value), found, values, 4, &count) == BLK_INVALID);
    end();
}

// Trees of any shape, with things inside that look like symbols and are not.
static void symbols_of_any_tree(void) {
    begin();
    static const char *const others[] = {"", "'data':[{'children':[{}]}],",
        "'x':{'children':[{}]},", "'children ':[{}],", "'y':[[{}],{}],"};
    test_random random = {.state = 138};
    for (uint32_t round = 0; round < 300; round += 1) {
        char body[4000] = "[";
        uint32_t depths[20];
        uint32_t open = 0;
        uint32_t wanted = 0;
        bool needs_comma = false;
        while (wanted < 20) {
            if (open > 0 && test_random_next(&random) % 3U == 0) {
                test_text_add(body, sizeof(body), "]}");
                open -= 1;
                needs_comma = true;
                continue;
            }
            test_text_add(body, sizeof(body), needs_comma ? ",{" : "{");
            test_text_add(body, sizeof(body), others[test_random_next(&random) % 5U]);
            test_text_add(body, sizeof(body), RANGE(0, 0, 1));
            depths[wanted] = open;
            wanted += 1;
            needs_comma = test_random_next(&random) % 4U == 0;
            test_text_add(body, sizeof(body), needs_comma ? "}" : ",'children':[");
            open += needs_comma ? 0U : 1U;
        }
        for (; open > 0; open -= 1) test_text_add(body, sizeof(body), "]}");
        test_text_add(body, sizeof(body), "]");
        blk_symbol found[20];
        uint32_t values[20];
        uint32_t count = 0;
        TEST_CHECK(blk_lsp_symbols_get(from(say(body)), found, values, 20, &count) == BLK_OK);
        TEST_CHECK(count == wanted);
        for (uint32_t at = 0; at < count; at += 1) TEST_CHECK(found[at].depth == depths[at]);
    }
    end();
}

static void folds_and_numbers(void) {
    begin();
    blk_fold_given folds[4];
    uint32_t count = 0;
    uint32_t value = say("[{'startLine':1,'endLine':3,'kind':'comment'},{'startLine':-1},"
                         "{'startLine':2,'endLine':4,'kind':'mine'},"
                         "{'startLine':0,'endLine':9,'kind':'region'},"
                         "{'startLine':5,'endLine':6,'kind':'imports'}]");
    TEST_CHECK(blk_lsp_folds_get(from(value), folds, 4, &count) == BLK_OK && count == 4);
    TEST_CHECK(folds[0].start_line == 1 && folds[0].end_line == 3);
    TEST_CHECK(folds[0].kind == BLK_FOLD_COMMENT && folds[1].kind == BLK_FOLD_PLAIN);
    TEST_CHECK(folds[2].kind == BLK_FOLD_REGION && folds[3].kind == BLK_FOLD_IMPORTS);
    uint32_t numbers[5];
    value = say("[0,7,5,8,4294967295]");
    TEST_CHECK(blk_lsp_numbers_get(from(value), numbers, 5, &count) == BLK_OK && count == 5);
    TEST_CHECK(numbers[1] == 7 && numbers[4] == UINT32_MAX);
    TEST_CHECK(blk_lsp_numbers_get(from(value), numbers, 4, &count) == BLK_LIMIT_REACHED);
    TEST_CHECK(count == 5);
    value = say("[0,1.5]");
    TEST_CHECK(blk_lsp_numbers_get(from(value), numbers, 5, &count) == BLK_INVALID);
    blk_server_edit edits_found[2];
    value = say("[{'start':10,'deleteCount':1},{'start':5,'deleteCount':0,'data':[1,2,3,4,5]}]");
    TEST_CHECK(blk_lsp_token_edits_get(from(value), edits_found, 2, &count, numbers, 5) == BLK_OK);
    TEST_CHECK(count == 2 && edits_found[0].start == 5 && edits_found[0].count == 5);
    TEST_CHECK(edits_found[0].numbers[4] == 5 && edits_found[1].removed == 1);
    TEST_CHECK(edits_found[1].count == 0);
    TEST_CHECK(blk_lsp_token_edits_get(from(value), edits_found, 2, &count, numbers, 4) ==
               BLK_LIMIT_REACHED);
    end();
}

// Two edits at one place are in the order that `blk_server_change` wants, also when the numbers of
// the others leave no room and there is none for the ones that only take away.
static void token_edits_at_one_place(void) {
    begin();
    uint32_t numbers[10] = {0};
    blk_server_edit found[3];
    uint32_t count = 0;
    static const char *const both[] = {
        "[{'start':5,'deleteCount':0,'data':[1,2,3,4,5]},{'start':5,'deleteCount':5}]",
        "[{'start':5,'deleteCount':5},{'start':5,'deleteCount':0,'data':[1,2,3,4,5]}]"};
    for (uint32_t index = 0; index < 2; index += 1) {
        const uint32_t value = say(both[index]);
        for (uint32_t room = 5; room <= 10; room += 1) {
            TEST_CHECK(
                blk_lsp_token_edits_get(from(value), found, 3, &count, numbers, room) == BLK_OK);
            TEST_CHECK(count == 2 && found[0].removed == 0 && found[1].removed == 5);
            TEST_CHECK(found[0].count == 5 && found[0].numbers[4] == 5 && found[1].count == 0);
        }
    }
    // Two that write stay as they came.
    const uint32_t value = say("[{'start':5,'deleteCount':0,'data':[1,2,3,4,5]},"
                               "{'start':5,'deleteCount':0,'data':[6,7,8,9,10]},"
                               "{'start':0,'deleteCount':5}]");
    TEST_CHECK(blk_lsp_token_edits_get(from(value), found, 3, &count, numbers, 10) == BLK_OK);
    TEST_CHECK(found[0].start == 0 && found[1].numbers[0] == 1 && found[2].numbers[0] == 6);
    // With no numbers at all, nobody looks at where they would be.
    const uint32_t none = say("[{'start':5,'deleteCount':5},{'start':5,'deleteCount':5}]");
    TEST_CHECK(blk_lsp_token_edits_get(from(none), found, 3, &count, NULL, 0) == BLK_OK);
    TEST_CHECK(count == 2 && found[0].numbers == NULL && found[1].numbers == NULL);
    end();
}

// An app that reads what it kept of an event of before finds nothing, and does not end.
static void a_value_of_before(void) {
    begin();
    (void)say("[1,2,3,[4,5,6]]");
    const uint32_t old = say("[{'range':{'start':{'line':0,'character':0},'end':{'line':0,"
                             "'character':1}},'name':'a'}]") +
                         8U;
    (void)say("1");
    const blk_piece address = {.text = (const uint8_t *)"file:///a", .text_bytes = 9};
    const blk_piece language = {.text = (const uint8_t *)"c", .text_bytes = 1};
    const uint32_t values[] = {old, 1000, UINT32_MAX - 1U, BLK_LSP_NONE};
    for (uint32_t index = 0; index < sizeof(values) / sizeof(values[0]); index += 1) {
        const blk_lsp_answer *answer = from(values[index]);
        uint32_t count = 9;
        uint32_t more = 9;
        blk_lsp_signatures signatures = {.size = sizeof(signatures)};
        TEST_CHECK(blk_lsp_items_get(answer, NULL, 0, &count) == BLK_OK && count == 0);
        TEST_CHECK(blk_lsp_around_get(answer, NULL, 0, &count) == BLK_OK && count == 0);
        TEST_CHECK(blk_lsp_edits_get(answer, NULL, 0, &count) == BLK_OK && count == 0);
        TEST_CHECK(blk_lsp_files_get(answer, NULL, 0, &count) == BLK_OK && count == 0);
        TEST_CHECK(blk_lsp_references_get(answer, NULL, 0, &count) == BLK_OK && count == 0);
        TEST_CHECK(blk_lsp_symbols_get(answer, NULL, NULL, 0, &count) == BLK_OK && count == 0);
        TEST_CHECK(blk_lsp_folds_get(answer, NULL, 0, &count) == BLK_OK && count == 0);
        TEST_CHECK(blk_lsp_numbers_get(answer, NULL, 0, &count) == BLK_OK && count == 0);
        TEST_CHECK(blk_lsp_token_edits_get(answer, NULL, 0, &count, NULL, 0) == BLK_OK);
        TEST_CHECK(blk_lsp_proposals_get(answer, NULL, 0, &count, &more) == BLK_OK && count == 0);
        TEST_CHECK(blk_lsp_suggestions_get(answer, NULL, 0, &count) == BLK_OK && count == 0);
        TEST_CHECK(blk_lsp_problems_get(answer, 0, NULL, 0, &count) == BLK_OK && count == 0);
        TEST_CHECK(blk_lsp_actions_get(answer, NULL, 0, &count) == BLK_OK && count == 0);
        TEST_CHECK(blk_lsp_signatures_get(answer, &signatures) == BLK_OK && signatures.count == 0);
        TEST_CHECK(blk_lsp_words_get(answer, NULL, 0, &count, &more) == BLK_OK && count == 0);
        TEST_CHECK(blk_lsp_pattern_has(answer, address) == 0);
        TEST_CHECK(blk_lsp_selector_score(answer, address, language) == 0);
        blk_lsp_value what = {.size = sizeof(what)};
        TEST_CHECK(blk_lsp_value_get(world.lsp, values[index], &what) == BLK_INVALID);
    }
    end();
}

// Whatever does not fit, an app knows how much room it needs: of the edits, and of their numbers.
static void token_edits_that_do_not_fit(void) {
    begin();
    const uint32_t value = say(
        "[{'start':10,'deleteCount':1,'data':[1,2,3]},"
        "{'start':5,'deleteCount':0,'data':[4,5,6,7,8]},{'start':7,'deleteCount':2,'data':[9,0]}]");
    uint32_t numbers[10];
    blk_server_edit found[8];
    uint32_t count = 0;
    for (uint32_t room = 0; room <= 10; room += 1) {
        (void)memset(numbers, 0xFF, sizeof(numbers));
        const blk_result read = blk_lsp_token_edits_get(
            from(value), found, 8, &count, room == 0 ? NULL : numbers, room);
        TEST_CHECK(read == (room == 10 ? BLK_OK : BLK_LIMIT_REACHED) && count == 3);
        TEST_CHECK(found[0].count + found[1].count + found[2].count == 10);
        for (uint32_t at = room; at < 10; at += 1) TEST_CHECK(numbers[at] == UINT32_MAX);
        for (uint32_t at = 0; at < 3; at += 1) {
            const uint32_t *own = found[at].numbers;
            if (own == NULL) continue;
            TEST_CHECK(own >= numbers && own + found[at].count <= &numbers[room]);
        }
    }
    TEST_CHECK(found[0].start == 5 && found[0].numbers[4] == 8);
    TEST_CHECK(found[2].start == 10 && found[2].numbers[0] == 1);
    TEST_CHECK(blk_lsp_token_edits_get(from(value), NULL, 0, &count, NULL, 0) == BLK_LIMIT_REACHED);
    TEST_CHECK(count == 3);
    TEST_CHECK(
        blk_lsp_token_edits_get(from(value), found, 2, &count, numbers, 10) == BLK_LIMIT_REACHED);
    TEST_CHECK(count == 3 && found[1].count == 5);
    // One that is wrong after them is still wrong.
    const uint32_t wrong = say("[{'start':1,'deleteCount':0,'data':[1]},{'start':'a'}]");
    TEST_CHECK(blk_lsp_token_edits_get(from(wrong), found, 8, &count, NULL, 0) == BLK_INVALID);
    end();
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_reserved_that_is_not_zero),
        TEST_CASE(items),
        TEST_CASE(ranges_around),
        TEST_CASE(edits),
        TEST_CASE(edits_up_to_the_end),
        TEST_CASE(edits_with_one_that_makes_no_sense),
        TEST_CASE(files),
        TEST_CASE(references),
        TEST_CASE(symbols),
        TEST_CASE(symbols_of_any_tree),
        TEST_CASE(folds_and_numbers),
        TEST_CASE(token_edits_that_do_not_fit),
        TEST_CASE(token_edits_at_one_place),
        TEST_CASE(a_value_of_before),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

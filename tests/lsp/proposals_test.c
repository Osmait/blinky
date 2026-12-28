// What a server offers, as the core takes it.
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

#define TEXT "\xF0\x9F\x98\x80 \xC3\xB1x\nlast\n"
#define RANGE(start, end)                                                                          \
    "{'start':{'line':0,'character':" #start "},'end':{'line':0,'character':" #end "}}"

static void begin(const char *capabilities) {
    server_open(&world, 0, 0);
    server_start(&world, capabilities);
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

static const blk_lsp_answer *from(uint32_t value) {
    static blk_lsp_answer answer;
    answer = (blk_lsp_answer){.lsp = world.lsp, .text = text, .place = 5, .value = value};
    return &answer;
}

static bool is_text(blk_piece piece, const char *wanted) {
    return piece.text_bytes == strlen(wanted) && memcmp(piece.text, wanted, strlen(wanted)) == 0;
}

static void proposals(void) {
    begin("{}");
    blk_proposal found[4];
    uint32_t count = 0;
    uint32_t is_incomplete = 0;
    uint32_t value = say(
        "{'isIncomplete':true,'items':[{'label':'one','kind':3,'filterText':'f','sortText':'s',"
        "'insertText':'i','insertTextFormat':2,'preselect':true,'tags':[1]},"
        "{'label':'two','kind':99,'insertText':'no','insertTextMode':1,'textEdit':{'range':" RANGE(
            2, 4) ",'newText':'yes'},'additionalTextEdits':[{}]},{'kind':1},"
                  "{'label':'three','textEdit':{'insert':" RANGE(3, 4) ",'replace':" RANGE(
                      3, 5) ",'newText':''}}]}");
    TEST_CHECK(blk_lsp_proposals_get(from(value), found, 4, &count, &is_incomplete) == BLK_OK);
    TEST_CHECK(count == 3 && is_incomplete == 1);
    TEST_CHECK(is_text(found[0].label, "one") && is_text(found[0].filter, "f"));
    TEST_CHECK(is_text(found[0].sort, "s") && is_text(found[0].insert, "i"));
    TEST_CHECK(found[0].kind == BLK_PROPOSAL_FUNCTION);
    TEST_CHECK(found[0].flags ==
               (BLK_PROPOSAL_TEMPLATE | BLK_PROPOSAL_PRESELECTED | BLK_PROPOSAL_IS_DEPRECATED));
    TEST_CHECK(found[1].kind == BLK_PROPOSAL_PROPERTY && is_text(found[1].insert, "yes"));
    TEST_CHECK(
        found[1].flags == (BLK_PROPOSAL_RANGE | BLK_PROPOSAL_KEEPS_BLANKS | BLK_PROPOSAL_EDITS));
    TEST_CHECK(found[1].range_insert.start == 2 && found[1].range_replace.end == 4);
    // An empty text is not a missing one.
    TEST_CHECK(found[2].insert.text != NULL && found[2].insert.text_bytes == 0);
    TEST_CHECK(found[2].range_insert.end == 4 && found[2].range_replace.end == 5);
    value = say("{'itemDefaults':{'editRange':" RANGE(
        0, 2) ",'insertTextFormat':2},'items':["
              "{'label':'a','textEditText':'b','insertText':'c'},"
              "{'label':'d','insertText':'e','insertTextFormat':1}]}");
    TEST_CHECK(blk_lsp_proposals_get(from(value), found, 4, &count, &is_incomplete) == BLK_OK);
    TEST_CHECK(count == 2 && is_incomplete == 0);
    TEST_CHECK(is_text(found[0].insert, "b") && found[0].range_insert.end == 2);
    TEST_CHECK((found[0].flags & BLK_PROPOSAL_TEMPLATE) != 0);
    // With a usual range, `insertText` is not looked at.
    TEST_CHECK(is_text(found[1].insert, "d") && (found[1].flags & BLK_PROPOSAL_TEMPLATE) == 0);
    value = say("[{'label':'a'}]");
    TEST_CHECK(blk_lsp_proposals_get(from(value), found, 4, &count, &is_incomplete) == BLK_OK);
    TEST_CHECK(count == 1 && is_text(found[0].insert, "a") && found[0].flags == 0);
    end();
}

// The columns of the core are always the ones of UTF-16.
static void proposals_of_bytes(void) {
    begin("{'positionEncoding':'utf-8'}");
    blk_proposal found = {.id = 0};
    uint32_t count = 0;
    uint32_t is_incomplete = 0;
    TEST_CHECK(blk_lsp_encoding(world.lsp) == BLK_ENCODING_UTF8);
    const uint32_t value = say(
        "[{'label':'a','textEdit':{'range':" RANGE(5, 7) ",'newText':'b'}}]");
    TEST_CHECK(blk_lsp_proposals_get(from(value), &found, 1, &count, &is_incomplete) == BLK_OK);
    TEST_CHECK(count == 1 && found.range_insert.start == 3 && found.range_insert.end == 4);
    end();
}

static void suggestions(void) {
    begin("{}");
    blk_suggestion found[2];
    uint32_t count = 0;
    const uint32_t value = say("{'items':[{'insertText':'abc'},{'insertText':{'kind':'snippet'}},"
                               "{'insertText':'z','range':" RANGE(0, 2) "}]}");
    TEST_CHECK(blk_lsp_suggestions_get(from(value), found, 2, &count) == BLK_OK);
    TEST_CHECK(count == 2 && found[0].start == 5 && found[0].end == 5);
    TEST_CHECK(found[1].start == 0 && found[1].end == 4 && is_text(found[1].text, "z"));
    end();
}

// The core takes only `\n` in them, and refuses all of a list if one has another line break.
static void suggestions_of_windows(void) {
    begin("{}");
    blk_editor *editor = NULL;
    const blk_editor_options wanted = {.size = sizeof(wanted),
        .allocator = app_allocator(&world.memory),
        .document = document,
        .cursors_max = 4};
    TEST_CHECK(blk_editor_create(&wanted, &editor) == BLK_OK);
    blk_suggestions *seen = NULL;
    const blk_suggestions_options options = {
        .size = sizeof(options), .allocator = app_allocator(&world.memory), .editor = editor};
    TEST_CHECK(blk_suggestions_create(&options, &seen) == BLK_OK);
    const uint32_t value = say("[{'insertText':'a\\r\\n\\r\\rb\\n\\r\\n'},{'insertText':'\\r'},"
                               "{'insertText':'no \\\\r'},{'insertText':''}]");
    static const char *const texts[] = {"a\n\n\nb\n\n", "\n", "no \\r", ""};
    // The second time it is as it was left.
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        blk_suggestion found[4];
        uint32_t count = 0;
        TEST_CHECK(blk_lsp_suggestions_get(from(value), found, 4, &count) == BLK_OK && count == 4);
        for (uint32_t index = 0; index < 4; index += 1) {
            TEST_CHECK(is_text(found[index].text, texts[index]));
        }
        TEST_CHECK(blk_suggestions_set(seen, found, count, 0) == BLK_OK);
    }
    blk_suggestions_destroy(seen);
    blk_editor_destroy(editor);
    end();
}

static void problems_and_actions(void) {
    begin("{}");
    blk_problem problems[3];
    uint32_t count = 0;
    uint32_t value = say("[{'range':" RANGE(0, 2) ",'severity':4},{'range':" RANGE(
        3, 4) "},{'range':" RANGE(3, 4) ",'severity':0},{'message':'x'}]");
    TEST_CHECK(blk_lsp_problems_get(from(value), 7, problems, 3, &count) == BLK_OK);
    TEST_CHECK(count == 3 && problems[0].severity == 1 && problems[0].file == 7);
    TEST_CHECK(problems[1].severity == 4 && problems[2].severity == 4);
    TEST_CHECK(problems[1].start == 5 && problems[1].end == 7);
    blk_action actions[4];
    value = say("[{'title':'a','kind':'quickfix','isPreferred':true,'diagnostics':[{}]},"
                "{'title':'b','command':'c'},{'title':'d','disabled':{'reason':'e'},'tags':[1]},"
                "{'kind':'refactor'}]");
    TEST_CHECK(blk_lsp_actions_get(from(value), actions, 4, &count) == BLK_OK && count == 3);
    TEST_CHECK(is_text(actions[0].kind, "quickfix"));
    TEST_CHECK(actions[0].flags == (BLK_ACTION_SOLVES | BLK_ACTION_PREFERRED));
    TEST_CHECK(actions[1].flags == 0 && actions[1].kind.text_bytes == 0);
    TEST_CHECK(actions[2].flags == (BLK_ACTION_DISABLED | BLK_ACTION_OF_AI));
    end();
}

// The active one, and its parameter: its first letter, or a point if there is none.
static void signature_is(const char *value, uint32_t active, const char *parameter) {
    blk_lsp_signatures found = {.size = sizeof(found)};
    TEST_CHECK(blk_lsp_signatures_get(from(say(value)), &found) == BLK_OK);
    TEST_CHECK(found.active == active);
    TEST_CHECK((found.signature == BLK_LSP_NONE) == (found.count == 0));
    if (parameter == NULL) {
        TEST_CHECK(found.parameter == BLK_LSP_NONE);
        return;
    }
    blk_lsp_value label = {.size = sizeof(label)};
    const uint32_t node = blk_lsp_value_of(world.lsp, found.parameter, "label");
    TEST_CHECK(blk_lsp_value_get(world.lsp, node, &label) == BLK_OK);
    TEST_CHECK(is_text(label.text, parameter));
}

#define TWO "'parameters':[{'label':'p'},{'label':'q'}]"

static void signatures(void) {
    begin("{}");
    signature_is("null", BLK_LSP_NONE, NULL);
    signature_is("{'signatures':[]}", BLK_LSP_NONE, NULL);
    signature_is("{'signatures':[{'label':'a'}]}", 0, NULL);
    signature_is("{'signatures':[{" TWO "}]}", 0, "p");
    signature_is("{'signatures':[{},{" TWO "}],'activeSignature':1,'activeParameter':1}", 1, "q");
    signature_is("{'signatures':[{" TWO "}],'activeSignature':5,'activeParameter':5}", 0, NULL);
    signature_is("{'signatures':[{" TWO ",'activeParameter':1}],'activeParameter':0}", 0, "q");
    signature_is("{'signatures':[{" TWO ",'activeParameter':null}],'activeParameter':0}", 0, NULL);
    blk_lsp_signatures wrong = {.size = 1};
    TEST_CHECK(blk_lsp_signatures_get(from(BLK_LSP_NONE), &wrong) == BLK_INVALID);
    end();
}

static void words_are(const char *value, const char *wanted, uint32_t is_markdown) {
    uint8_t words[64];
    uint32_t bytes = 0;
    uint32_t markdown = 9;
    const uint32_t node = say(value);
    TEST_CHECK(blk_lsp_words_get(from(node), words, sizeof(words), &bytes, &markdown) == BLK_OK);
    if (bytes != strlen(wanted) || memcmp(words, wanted, bytes) != 0) {
        (void)fprintf(stderr, "%.*s\n", (int)bytes, (const char *)words);
        TEST_CHECK(false);
    }
    TEST_CHECK(markdown == is_markdown);
    // Exactly what it takes is enough, and one byte less is not.
    TEST_CHECK(blk_lsp_words_get(from(node), words, bytes, &bytes, &markdown) == BLK_OK);
    const uint32_t all = bytes;
    // And whatever room there is, it says how much it needs.
    for (uint32_t room = 0; room < all; room += 1) {
        bytes = 0;
        markdown = 9;
        TEST_CHECK(blk_lsp_words_get(from(node), room == 0 ? NULL : words, room, &bytes,
                       &markdown) == BLK_LIMIT_REACHED);
        TEST_CHECK(bytes == all && markdown == is_markdown);
    }
}

// A string alone is Markdown in a hover, as in the other ways to write the same.
static void words_of_a_hover(void) {
    static const struct {
        const char *value;
        const char *key;
        uint32_t is_markdown;
    } rows[] = {
        {"{'contents':'**b** `x`'}", "contents", 1},
        {"{'contents':['**b** `x`']}", "contents", 1},
        {"{'contents':{'kind':'markdown','value':'**b** `x`'}}", "contents", 1},
        {"{'range':null,'contents':'**b** `x`'}", "contents", 1},
        {"{'contents':{'kind':'plaintext','value':'**b** `x`'}}", "contents", 0},
        {"{'documentation':'**b** `x`'}", "documentation", 0},
        {"{'label':'contents','documentation':'**b** `x`'}", "documentation", 0},
        {"{'contentsText':'**b** `x`'}", "contentsText", 0},
    };
    begin("{}");
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        uint8_t found[64];
        uint32_t bytes = 0;
        uint32_t is_markdown = 9;
        const uint32_t node = blk_lsp_value_of(world.lsp, say(rows[index].value), rows[index].key);
        TEST_CHECK(node != BLK_LSP_NONE);
        TEST_CHECK(
            blk_lsp_words_get(from(node), found, sizeof(found), &bytes, &is_markdown) == BLK_OK);
        TEST_CHECK(is_text((blk_piece){.text = found, .text_bytes = bytes}, "**b** `x`"));
        TEST_CHECK(is_markdown == rows[index].is_markdown);
    }
    end();
}

// How many back quotes a line has that is only them, with the blanks that a fence may have.
static uint32_t fence_of(const char *line, size_t bytes) {
    size_t at = 0;
    while (at < bytes && at < 3 && line[at] == ' ') at += 1;
    const size_t start = at;
    while (at < bytes && line[at] == '`') at += 1;
    return at == bytes ? (uint32_t)(at - start) : 0;
}

// Whatever a code has, only the last line closes it.
static void words_of_any_code(void) {
    test_random random = {.state = 7};
    begin("{}");
    for (uint32_t round = 0; round < 2000; round += 1) {
        static const char *const parts[] = {"`", "`", "``", "```", " ", "\\n", "\\n", "a", "    "};
        char code[64];
        size_t size = 0;
        for (uint32_t left = 1U + (test_random_next(&random) % 12U); left > 0; left -= 1) {
            const char *part = parts[test_random_next(&random) % 9U];
            size += (size_t)snprintf(code + size, sizeof(code) - size, "%s", part);
            TEST_CHECK(size < sizeof(code));
        }
        char value[128];
        (void)snprintf(value, sizeof(value), "{'language':'c','value':'%s'}", code);
        char found[256];
        uint32_t bytes = 0;
        uint32_t is_markdown = 0;
        TEST_CHECK(blk_lsp_words_get(from(say(value)), (uint8_t *)found, sizeof(found), &bytes,
                       &is_markdown) == BLK_OK);
        const char *line = memchr(found, '\n', bytes);
        const uint32_t fence = (uint32_t)(line - found) - 1U; // Without the `c`.
        const char *end = found + bytes;
        while (line != NULL) {
            line += 1;
            const char *next = memchr(line, '\n', (size_t)(end - line));
            const size_t line_bytes = (size_t)((next == NULL ? end : next) - line);
            TEST_CHECK((fence_of(line, line_bytes) >= fence) == (next == NULL));
            line = next;
        }
    }
    end();
}

static void words(void) {
    begin("{}");
    words_are("'a *b*'", "a *b*", 0);
    words_are("{'kind':'plaintext','value':'a'}", "a", 0);
    words_are("{'kind':'markdown','value':'a'}", "a", 1);
    words_are("{'language':'c','value':'int a;'}", "```c\nint a;\n```", 1);
    // Its own back quotes do not close it, as in Monaco.
    words_are("{'language':'md','value':'```c\\na\\n```'}", "````md\n```c\na\n```\n````", 1);
    words_are("{'language':'md','value':'a\\n   `````'}", "``````md\na\n   `````\n``````", 1);
    words_are("{'language':'md','value':'a ````'}", "```md\na ````\n```", 1);
    words_are("{'language':'md','value':'    ````'}", "```md\n    ````\n```", 1);
    words_are("{'language':'md','value':'``'}", "```md\n``\n```", 1);
    words_are("['a',{'language':'c','value':'b'}]", "a\n\n```c\nb\n```", 1);
    words_are("['long','a','','b',{'value':'c'}]", "long\n\na\n\n\n\nb\n\nc", 1);
    words_are("[]", "", 1);
    words_are("null", "", 0);
    end();
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(proposals),
        TEST_CASE(proposals_of_bytes),
        TEST_CASE(suggestions),
        TEST_CASE(suggestions_of_windows),
        TEST_CASE(problems_and_actions),
        TEST_CASE(signatures),
        TEST_CASE(words),
        TEST_CASE(words_of_any_code),
        TEST_CASE(words_of_a_hover),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

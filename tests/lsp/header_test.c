// Every text and every struct with a `size` that an app gives to the module of language servers.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_lsp.h"

#include "api/header_rows.h"
#include "lsp/server.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static server world;
static blk_document *document;
static uint32_t asked;  // What the server waits for.
static uint32_t params; // What it said with that.

static blk_piece piece_of(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static void open(void) {
    server_open(&world, 0, 0);
    const blk_document_options options = {
        .size = sizeof(options), .allocator = app_allocator(&world.memory), .text_bytes_max = 4096};
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    server_start(&world, "{'hoverProvider':true,'textDocumentSync':2,'notebookDocumentSync':"
                         "{'notebookSelector':[{'notebook':'*'}]}}");
    server_say(&world, "{'id':1,'method':'workspace/configuration','params':{'pattern':'**/*.c',"
                       "'selector':[{'language':'c'}],'cells':[{'notebook':'jupyter'}]}}");
    const blk_lsp_event event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_ASKED);
    asked = event.request;
    params = event.value;
}

static void close(void) {
    blk_lsp_destroy(world.lsp);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    TEST_CHECK(world.memory.alive == 0);
}

static const header_world module = {.header = "blinky_lsp.h", .open = open, .close = close};

// Texts ------------------------------------------------------------------------------------------

// In a client of its own, as the other one has started.
static blk_result start_give(const blk_lsp_start *start) {
    const blk_lsp_options options = {
        .size = sizeof(options), .allocator = app_allocator(&world.memory)};
    blk_lsp *lsp = NULL;
    TEST_CHECK(blk_lsp_create(&options, &lsp) == BLK_OK);
    const blk_result result = blk_lsp_start_server(lsp, start);
    blk_lsp_destroy(lsp);
    return result;
}

#define START_FIELD(field)                                                                         \
    static blk_result start_##field(blk_piece piece) {                                             \
        return start_give(&(blk_lsp_start){.size = sizeof(blk_lsp_start), .field = piece});        \
    }
START_FIELD(name)
START_FIELD(version)
START_FIELD(folder)
START_FIELD(folder_name)
START_FIELD(options_json)
START_FIELD(locale)
START_FIELD(experimental_json)

static blk_result open_address(blk_piece piece) {
    uint32_t number = 0;
    return blk_lsp_document_open(world.lsp, document, piece, piece_of("c"), &number);
}

static blk_result open_language(blk_piece piece) {
    uint32_t number = 0;
    return blk_lsp_document_open(world.lsp, document, piece_of("file:///a.c"), piece, &number);
}

static blk_result find_address(blk_piece piece) {
    if (blk_lsp_document_find(world.lsp, piece_of("file:///a.c")) == 0) {
        TEST_CHECK(open_address(piece_of("file:///a.c")) == BLK_OK);
    }
    return header_found(blk_lsp_document_find(world.lsp, piece));
}

static blk_result book_open(blk_piece address, blk_piece type, blk_lsp_cell *cells) {
    const blk_lsp_notebook notebook = {.size = sizeof(notebook),
        .cells_count = 1,
        .cells = cells,
        .address = address,
        .type = type};
    uint32_t number = 0;
    return blk_lsp_notebook_open(world.lsp, &notebook, &number);
}

static blk_lsp_cell cell_of(blk_piece address, blk_piece language) {
    return (blk_lsp_cell){
        .document = document, .address = address, .language = language, .kind = BLK_LSP_CELL_CODE};
}

static blk_result cell_address(blk_piece piece) {
    blk_lsp_cell cell = cell_of(piece, piece_of("c"));
    return book_open(piece_of("file:///b.nb"), piece_of("jupyter"), &cell);
}

static blk_result cell_language(blk_piece piece) {
    blk_lsp_cell cell = cell_of(piece_of("cell:1"), piece);
    return book_open(piece_of("file:///b.nb"), piece_of("jupyter"), &cell);
}

static blk_result book_address(blk_piece piece) {
    blk_lsp_cell cell = cell_of(piece_of("cell:1"), piece_of("c"));
    return book_open(piece, piece_of("jupyter"), &cell);
}

static blk_result book_type(blk_piece piece) {
    blk_lsp_cell cell = cell_of(piece_of("cell:1"), piece_of("c"));
    return book_open(piece_of("file:///b.nb"), piece, &cell);
}

static blk_result question_give(blk_lsp_question *question) {
    uint32_t request = 0;
    question->size = sizeof(*question);
    question->method = BLK_LSP_TEXT_DOCUMENT_HOVER;
    question->document = blk_lsp_document_find(world.lsp, piece_of("file:///a.c"));
    if (question->document == 0) {
        TEST_CHECK(open_address(piece_of("file:///a.c")) == BLK_OK);
        question->document = blk_lsp_document_find(world.lsp, piece_of("file:///a.c"));
    }
    return blk_lsp_question_ask(world.lsp, question, &request);
}

static blk_result question_text(blk_piece piece) {
    return question_give(&(blk_lsp_question){.text = piece});
}

static blk_result question_json(blk_piece piece) {
    return question_give(&(blk_lsp_question){.json = piece});
}

static blk_result ask_params(blk_piece piece) {
    uint32_t request = 0;
    return blk_lsp_ask(world.lsp, BLK_LSP_TEXT_DOCUMENT_HOVER, piece, 0, &request);
}

static blk_result tell_params(blk_piece piece) {
    return blk_lsp_tell(world.lsp, BLK_LSP_SET_TRACE, piece);
}

static blk_result ask_named_name(blk_piece piece) {
    uint32_t request = 0;
    return blk_lsp_ask_named(world.lsp, piece, piece_of("{}"), 0, &request);
}

static blk_result ask_named_params(blk_piece piece) {
    uint32_t request = 0;
    return blk_lsp_ask_named(world.lsp, piece_of("own/ask"), piece, 0, &request);
}

static blk_result tell_named_name(blk_piece piece) {
    return blk_lsp_tell_named(world.lsp, piece, piece_of("{}"));
}

static blk_result tell_named_params(blk_piece piece) {
    return blk_lsp_tell_named(world.lsp, piece_of("own/tell"), piece);
}

static blk_result reply_result(blk_piece piece) {
    return blk_lsp_reply(world.lsp, asked, 0, piece);
}

// What the server asked has a pattern, a selector, and one of cells.
static blk_lsp_answer value_of(const char *key) {
    const uint32_t value = blk_lsp_value_of(world.lsp, params, key);
    TEST_CHECK(value != BLK_LSP_NONE);
    return (blk_lsp_answer){.lsp = world.lsp, .value = value};
}

static blk_result pattern_address(blk_piece piece) {
    const blk_lsp_answer from = value_of("pattern");
    return header_found(blk_lsp_pattern_has(&from, piece));
}

static blk_result score_address(blk_piece piece) {
    const blk_lsp_answer from = value_of("selector");
    return header_found(blk_lsp_selector_score(&from, piece, piece_of("c")));
}

static blk_result score_language(blk_piece piece) {
    const blk_lsp_answer from = value_of("selector");
    return header_found(blk_lsp_selector_score(&from, piece_of("file:///a.c"), piece));
}

static uint32_t cell_score(blk_piece address, blk_piece language, blk_piece book, blk_piece type) {
    const blk_lsp_answer from = value_of("cells");
    return blk_lsp_selector_score_cell(&from, address, language, book, type);
}

static blk_result score_cell_address(blk_piece piece) {
    return header_found(
        cell_score(piece, piece_of("c"), piece_of("file:///b.nb"), piece_of("jupyter")));
}

static blk_result score_cell_language(blk_piece piece) {
    return header_found(
        cell_score(piece_of("cell:1"), piece, piece_of("file:///b.nb"), piece_of("jupyter")));
}

static blk_result score_cell_notebook(blk_piece piece) {
    return header_found(cell_score(piece_of("cell:1"), piece_of("c"), piece, piece_of("jupyter")));
}

static blk_result score_cell_type(blk_piece piece) {
    return header_found(
        cell_score(piece_of("cell:1"), piece_of("c"), piece_of("file:///b.nb"), piece));
}

static const header_piece pieces[] = {
    {"blk_lsp_event", "message", NULL, NULL, HEADER_ANSWER},
    {"blk_lsp_start", "name", "app", start_name, HEADER_LETTERS},
    {"blk_lsp_start", "version", "1", start_version, HEADER_LETTERS},
    {"blk_lsp_start", "folder", "file:///a", start_folder, HEADER_LETTERS},
    {"blk_lsp_start", "folder_name", "a", start_folder_name, HEADER_LETTERS},
    {"blk_lsp_start", "options_json", "{}", start_options_json, HEADER_LETTERS},
    {"blk_lsp_start", "locale", "en", start_locale, HEADER_LETTERS},
    {"blk_lsp_start", "experimental_json", "{}", start_experimental_json, HEADER_LETTERS},
    {"blk_lsp_document_open", "address", "file:///a.c", open_address, HEADER_LETTERS},
    {"blk_lsp_document_open", "language", "c", open_language, HEADER_LETTERS},
    {"blk_lsp_document_find", "address", "file:///a.c", find_address, HEADER_LETTERS},
    {"blk_lsp_cell", "address", "cell:1", cell_address, HEADER_LETTERS},
    {"blk_lsp_cell", "language", "c", cell_language, HEADER_LETTERS},
    {"blk_lsp_notebook", "address", "file:///b.nb", book_address, HEADER_LETTERS},
    {"blk_lsp_notebook", "type", "jupyter", book_type, HEADER_LETTERS},
    {"blk_lsp_question", "text", "a", question_text, HEADER_LETTERS},
    {"blk_lsp_question", "json", "\"a\":1", question_json, HEADER_LETTERS},
    {"blk_lsp_ask", "params", "{}", ask_params, HEADER_LETTERS},
    {"blk_lsp_tell", "params", "{}", tell_params, HEADER_LETTERS},
    {"blk_lsp_ask_named", "name", "own/ask", ask_named_name, HEADER_LETTERS},
    {"blk_lsp_ask_named", "params", "{}", ask_named_params, HEADER_LETTERS},
    {"blk_lsp_tell_named", "name", "own/tell", tell_named_name, HEADER_LETTERS},
    {"blk_lsp_tell_named", "params", "{}", tell_named_params, HEADER_LETTERS},
    {"blk_lsp_reply", "result", "null", reply_result, HEADER_LETTERS},
    {"blk_lsp_value", "text", NULL, NULL, HEADER_ANSWER},
    {"blk_lsp_file_edit", "address", NULL, NULL, HEADER_ANSWER},
    {"blk_lsp_file_edit", "address_new", NULL, NULL, HEADER_ANSWER},
    {"blk_lsp_pattern_has", "address", "file:///a.c", pattern_address, HEADER_LETTERS},
    {"blk_lsp_selector_score", "address", "file:///a.c", score_address, HEADER_LETTERS},
    {"blk_lsp_selector_score", "language", "c", score_language, HEADER_LETTERS},
    {"blk_lsp_selector_score_cell", "address", "cell:1", score_cell_address, HEADER_LETTERS},
    {"blk_lsp_selector_score_cell", "language", "c", score_cell_language, HEADER_LETTERS},
    {"blk_lsp_selector_score_cell", "notebook", "file:///b.nb", score_cell_notebook,
        HEADER_LETTERS},
    {"blk_lsp_selector_score_cell", "type", "jupyter", score_cell_type, HEADER_LETTERS},
};

// Structs ----------------------------------------------------------------------------------------

static blk_result options_give(void *made) {
    blk_lsp *lsp = NULL;
    return blk_lsp_create(made, &lsp);
}

static blk_result event_give(void *made) {
    uint64_t taken = 0;
    return blk_lsp_read(world.lsp, NULL, 0, &taken, made);
}

static blk_result start_struct(void *made) {
    return start_give(made);
}

static blk_result notebook_give(void *made) {
    uint32_t number = 0;
    return blk_lsp_notebook_open(world.lsp, made, &number);
}

static blk_result cells_give(void *made) {
    return blk_lsp_notebook_changed(world.lsp, made);
}

static blk_result question_struct(void *made) {
    uint32_t request = 0;
    return blk_lsp_question_ask(world.lsp, made, &request);
}

static blk_result value_give(void *made) {
    return blk_lsp_value_get(world.lsp, 0, made);
}

static blk_result signatures_give(void *made) {
    const blk_lsp_answer from = value_of("selector");
    return blk_lsp_signatures_get(&from, made);
}

static const header_struct structs[] = {
    {"blk_lsp_create", "options", "blk_lsp_options", sizeof(blk_lsp_options), options_give},
    {"blk_lsp_read", "event", "blk_lsp_event", sizeof(blk_lsp_event), event_give},
    {"blk_lsp_start_server", "start", "blk_lsp_start", sizeof(blk_lsp_start), start_struct},
    {"blk_lsp_notebook_open", "notebook", "blk_lsp_notebook", sizeof(blk_lsp_notebook),
        notebook_give},
    {"blk_lsp_notebook_changed", "change", "blk_lsp_cells_change", sizeof(blk_lsp_cells_change),
        cells_give},
    {"blk_lsp_question_ask", "question", "blk_lsp_question", sizeof(blk_lsp_question),
        question_struct},
    {"blk_lsp_value_get", "what", "blk_lsp_value", sizeof(blk_lsp_value), value_give},
    {"blk_lsp_signatures_get", "signatures", "blk_lsp_signatures", sizeof(blk_lsp_signatures),
        signatures_give},
};

// Tests ------------------------------------------------------------------------------------------

static void a_wrong_text_is_refused_everywhere(void) {
    header_pieces_check(&module, pieces, sizeof(pieces) / sizeof(pieces[0]));
}

static void a_struct_of_another_version_is_refused_everywhere(void) {
    header_structs_check(&module, structs, sizeof(structs) / sizeof(structs[0]));
}

static void what_is_not_there_is_refused(void) {
    open();
    uint64_t taken = 0;
    uint32_t number = 0;
    blk_lsp_event event = {.size = sizeof(event)};
    TEST_CHECK(blk_lsp_read(world.lsp, NULL, 4, &taken, &event) == BLK_INVALID);
    TEST_CHECK(blk_lsp_read(world.lsp, NULL, 0, &taken, NULL) == BLK_INVALID);
    TEST_CHECK(blk_lsp_value_json(world.lsp, 0, NULL, 4, &number) == BLK_INVALID);
    TEST_CHECK(blk_lsp_notebook_open(world.lsp, NULL, &number) == BLK_INVALID);
    TEST_CHECK(blk_lsp_notebook_changed(world.lsp, NULL) == BLK_INVALID);
    TEST_CHECK(book_open(piece_of("file:///b.nb"), piece_of("jupyter"), NULL) == BLK_INVALID);
    blk_lsp_cell cell = cell_of(piece_of("cell:1"), piece_of("c"));
    cell.document = NULL;
    TEST_CHECK(book_open(piece_of("file:///b.nb"), piece_of("jupyter"), &cell) == BLK_INVALID);
    cell = cell_of(piece_of("cell:1"), piece_of("c"));
    TEST_CHECK(book_open(piece_of("file:///b.nb"), piece_of("jupyter"), &cell) == BLK_OK);
    close();
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(a_wrong_text_is_refused_everywhere),
        TEST_CASE(a_struct_of_another_version_is_refused_everywhere),
        TEST_CASE(what_is_not_there_is_refused)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

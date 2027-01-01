// A client of language servers. It is a library of its own, and an app that does not link it pays
// nothing. Everything here may still change: it needs `BLK_UNSTABLE`.
//
// It never reads or writes by itself. The app starts the server, gives its bytes to `blk_lsp_read`,
// and sends it what `blk_lsp_pending` has. So it works with a process, with a socket and with a
// server in the same app. It has no clock either: what takes too long, the app cancels.
//
// One thread at a time uses a client, and it is the one of its documents.
#ifndef BLINKY_LSP_H
#define BLINKY_LSP_H

#include "blinky.h"

#ifdef BLK_UNSTABLE

#ifdef __cplusplus
extern "C" {
#endif

typedef struct blk_lsp blk_lsp;

typedef struct blk_lsp_options {
    uint32_t size; // sizeof(blk_lsp_options)
    uint32_t
        message_bytes_max; // That comes. Zero is 16 MiB, 1 KiB the least. A longer one is skipped.
    uint32_t values_max;   // Of one message: 16 bytes each. Zero is 1,048,576.
    // That wait to be sent. Zero is 4 MiB, 16 KiB is the least and 1 GiB the most. A text that
    // takes more, with its escapes, is never told: twice the size of the largest file is enough for
    // almost any.
    uint32_t out_bytes_max;
    uint32_t requests_max;      // That wait, on each side. Zero is 256.
    uint32_t registrations_max; // What a server adds to what it can do. Zero is 256.
    uint32_t documents_max;     // Open at once, with the cells: 2.2 KiB each. Zero is 256.
    uint32_t notebooks_max;     // The same, and it is 2.2 KiB each too. Zero is 16.
    blk_allocator allocator;
    uint32_t flags; // BLK_LSP_GIVES_NAMED or zero.
    uint32_t reserved;
} blk_lsp_options;

// What a server asks with a method that the protocol does not have, as
// `workspace/executeClientCommand` of the one of Java, comes as BLK_LSP_ASKED, with BLK_LSP_NONE in
// `method` and its name in `message`. The app answers all of them, and the ones that it does not
// know with BLK_LSP_CODE_NO_METHOD. Without this the client says so by itself, and nothing comes.
//
// What it tells with a name of its own always comes, as BLK_LSP_TOLD, but for the names that start
// with `$/`, as `$/typescriptVersion`: the protocol lets a client ignore those, and they only come
// with this.
#define BLK_LSP_GIVES_NAMED 1U

// **Allocates**, once.
blk_result blk_lsp_create(const blk_lsp_options *options, blk_lsp **lsp);
void blk_lsp_destroy(blk_lsp *lsp);

// Bytes -------------------------------------------------------------------------------------------

// What waits to be sent. The app says how much of it was sent. It is good until the next call that
// may write: the ones that ask, tell or answer, and also `blk_lsp_read`, because the client answers
// some requests by itself, and `blk_lsp_sent`, because what waited for room goes then. So an app
// that reads while it is still writing these bytes, as with io_uring, writes a copy of them.
const uint8_t *blk_lsp_pending(const blk_lsp *lsp, uint32_t *bytes);
blk_result blk_lsp_sent(blk_lsp *lsp, uint32_t bytes);

// Events.
#define BLK_LSP_MORE 0U  // All the bytes were read, and nothing else happened.
#define BLK_LSP_READY 1U // The server started. `value` is its answer: `capabilities`, `serverInfo`.
#define BLK_LSP_ANSWERED 2U // `request` of the app. `value` is the result.
#define BLK_LSP_FAILED 3U   // `request` of the app has no answer. `code` says why.
#define BLK_LSP_ASKED 4U    // The server waits for `blk_lsp_reply` to `request`. `value` has what.
// Something of the server that waits for nothing, or that has its answer. `code` is zero, but for
// what the client refused by itself, which is BLK_LSP_CODE_FAILED: a registration that has no room
// or makes no sense, and then none of its message is there, or one to take back that is not there,
// and then the others of its message went.
#define BLK_LSP_TOLD 5U
// A message that nobody understands, or that is too long. If it is an answer to a request of the
// app that is BLK_LSP_FAILED, and a request of the server has an error as its answer.
#define BLK_LSP_SKIPPED 6U
#define BLK_LSP_STOPPED 7U // It ended as it was asked, and its process will. Nothing comes later.
// It ended by itself, or nobody can understand it any more. Nothing comes later here either: the
// app ends its process, closes what it opened, and makes another client if it wants the server
// again.
#define BLK_LSP_LOST 8U

// `code` is the one of the server, or one of these. `is_own_code` says which.
#define BLK_LSP_CODE_LOST (-1)     // The server is not there any more.
#define BLK_LSP_CODE_TOO_LONG (-2) // Its answer did not fit.
#define BLK_LSP_CODE_BROKEN (-3)   // Its answer is not JSON, or not UTF-8.
#define BLK_LSP_CODE_NO_METHOD (-32601)
#define BLK_LSP_CODE_INTERNAL (-32603)
#define BLK_LSP_CODE_CONTENT_CHANGED (-32801) // The text changed, and it is of no use.
#define BLK_LSP_CODE_CANCELLED (-32800)
#define BLK_LSP_CODE_FAILED (-32803)

#define BLK_LSP_NONE UINT32_MAX

typedef struct blk_lsp_event {
    uint32_t size;    // sizeof(blk_lsp_event)
    uint32_t kind;    // BLK_LSP_MORE and the others.
    uint32_t method;  // BLK_LSP_TEXT_DOCUMENT_HOVER and the others, or BLK_LSP_NONE.
    uint32_t request; // Zero if it has none.
    uint64_t tag;     // Of the request of the app.
    uint32_t value;   // The result, the parameters or the error. BLK_LSP_NONE if there is none.
    int32_t code;
    uint32_t document; // What it is about, or zero.
    uint32_t version;  // Of the document, when it was asked.
    // 1 if its text is another one now, or if it is closed. A server that does not want the changes
    // has the text of when the file was opened, or of the last `blk_lsp_document_saved`.
    uint32_t is_old;
    uint32_t is_own_code; // 1 if `code` is of this client. A server may use the same numbers.
    // With BLK_LSP_FAILED, what the server says. With BLK_LSP_TOLD and BLK_LSP_ASKED, the name of
    // the method: a server may tell something of its own, which has BLK_LSP_NONE in `method`, and
    // ask for it with BLK_LSP_GIVES_NAMED, which says which ones are left out without it. The
    // answer to `blk_lsp_ask_named` has BLK_LSP_NONE too, and the app knows it by its `tag`.
    blk_piece message;
} blk_lsp_event;

// Reads up to the next event. `*taken` is how many bytes it read, and the app comes back with the
// others until it answers BLK_LSP_MORE. Each request has one event at its end, unless the app
// cancelled it: the ones that wait fail with BLK_LSP_CODE_LOST before BLK_LSP_STOPPED or
// BLK_LSP_LOST, and among them may be `initialize` and `shutdown`, which the client asks by itself.
// One of these two comes once, and after it each call reads all the bytes and answers
// BLK_LSP_MORE.
//
// The values of an event and its texts are good until the next call.
blk_result blk_lsp_read(blk_lsp *lsp, const uint8_t *bytes, uint64_t bytes_count, uint64_t *taken,
    blk_lsp_event *event);

// The process of the server ended. The next events say what was lost. After BLK_LSP_STOPPED or
// BLK_LSP_LOST the app knows it, and there are none.
void blk_lsp_lose(blk_lsp *lsp);

// The life of a server ----------------------------------------------------------------------------

// The app asks for the problems of each text, with BLK_LSP_TEXT_DOCUMENT_DIAGNOSTIC: after it opens
// it, after each change, and when the server asks for BLK_LSP_WORKSPACE_DIAGNOSTIC_REFRESH. Without
// this the client does not say that it can, and every server sends them alone, as BLK_LSP_TOLD with
// BLK_LSP_TEXT_DOCUMENT_PUBLISH_DIAGNOSTICS.
//
// Some servers, as pyright, tell nothing to an app that says it, and rust-analyzer tells only what
// the compiler finds. What is asked and what comes alone are two lists, and a person sees both.
#define BLK_LSP_ASKS_PROBLEMS 1U

typedef struct blk_lsp_start {
    uint32_t size;     // sizeof(blk_lsp_start)
    uint32_t flags;    // BLK_LSP_ASKS_PROBLEMS or zero.
    int64_t process;   // The number of the process of the app, so the server ends with it. Or 0.
    blk_piece name;    // Of the app.
    blk_piece version; // Of the app.
    blk_piece folder;  // The address of its folder, as `file:///home/a/b`. It may be empty.
    blk_piece folder_name;  // That a person reads.
    blk_piece options_json; // `initializationOptions`, which each server says. It may be empty.
    blk_piece locale;       // As `en`. It may be empty.
    // `capabilities.experimental`: which messages of its own the app knows, as
    // `{"serverStatusNotification":true}` for rust-analyzer. Many servers only send them so. It may
    // be empty.
    blk_piece experimental_json;
} blk_lsp_start;

// Nothing else is asked until BLK_LSP_READY. A client starts once: another one is for the same
// server when it starts again.
blk_result blk_lsp_start_server(blk_lsp *lsp, const blk_lsp_start *start);

// BLK_LSP_STOPPED comes later. This has a place of its own, so it works also when `requests_max`
// requests wait. BLK_NOTHING_TO_DO if the server is not working, and BLK_LIMIT_REACHED if it did
// not read what was sent before, up to `out_bytes_max`: then the app ends its process.
blk_result blk_lsp_stop_server(blk_lsp *lsp);

// 1 if the server has a method, as it is now: it may add some later.
// What a server adds later is for any document here. If it is for some, the event of
// BLK_LSP_CLIENT_REGISTER_CAPABILITY has its `documentSelector`, for `blk_lsp_selector_score`.
uint32_t blk_lsp_has(const blk_lsp *lsp, uint32_t method);

// BLK_ENCODING_..., what it counts its columns in.
uint32_t blk_lsp_encoding(const blk_lsp *lsp);

// Documents ---------------------------------------------------------------------------------------

// The server has the text of each one, and gets only what changes in it. For that the client keeps
// one snapshot of each, so a document is closed here before it is destroyed, or it is BLK_BUSY.
//
// That snapshot is there until the next change is told. So in a document that is almost full a
// command may answer BLK_SNAPSHOT_HOLDS_MEMORY although the app has no snapshot, and then waiting
// does not help: the app reserves `missing_bytes` with `blk_document_reserve`, and tries again.

// `address` is as `file:///home/a/b.c`, with 2 KiB at most, and `language` as `c`. It may be opened
// before the server is ready. `*document_number` is never used again. BLK_INVALID if that address
// is open, and BLK_LIMIT_REACHED if there are too many. `file:///C:/a.c` and `file:///c%3A/a.c` are
// the same one. One that is too long for the server is open here all the same, and what is asked
// about it is BLK_UNSUPPORTED.
blk_result blk_lsp_document_open(blk_lsp *lsp, blk_document *document, blk_piece address,
    blk_piece language, uint32_t *document_number);

// After each command, undo or redo that changed the text, with none left out. After one that did
// not, as how lines end, nothing is sent. BLK_LIMIT_REACHED if there is no room for the changes:
// once there is, all of the text goes. BLK_UNSUPPORTED if all of it has to go and it is longer than
// `out_bytes_max`, or all the cells of its notebook are: nothing goes until it is shorter, and the
// app that wants it makes a client with more room.
//
// A server counts up to 2,147,483,647 changes of a text, or of a notebook with the ones of its
// cells. After them it is BLK_LIMIT_REACHED each time, also for `blk_lsp_notebook_changed`, and
// what is asked about that text too: the app closes it and opens it again.
blk_result blk_lsp_document_changed(blk_lsp *lsp, uint32_t document);

// After the app wrote the file. BLK_LIMIT_REACHED and BLK_UNSUPPORTED as above.
blk_result blk_lsp_document_saved(blk_lsp *lsp, uint32_t document);

// What changes in a document from now on waits until the server answers `request`, or until the app
// cancels it. It is for an answer that is only good with the text of when it was asked: with
// `completionItem/resolve`, rust-analyzer says no import once it was told of another text. The app
// calls `blk_lsp_document_changed` as always, and it is BLK_OK. When the request ends, all of the
// text goes, before the app sees the event. With `blk_lsp_document_saved` it goes at once.
//
// Meanwhile what is asked about the new text is BLK_LIMIT_REACHED. So it should be short, and as
// the client has no clock, the app cancels the request if it takes too long: a second is enough.
// Another request takes the place of this one. BLK_NOTHING_TO_DO if nobody waits for `request`,
// and BLK_INVALID if the document is not open.
blk_result blk_lsp_document_hold(blk_lsp *lsp, uint32_t document, uint32_t request);

void blk_lsp_document_close(blk_lsp *lsp, uint32_t document);

// The number of an address that a server says, or zero if it is not open.
uint32_t blk_lsp_document_find(const blk_lsp *lsp, blk_piece address);

// Notebooks ---------------------------------------------------------------------------------------

// Each cell is a document as the ones above, with its number, for all that is asked about it and
// for `blk_lsp_document_changed`. What a server gets is what it wants: some notebooks, and in them
// the cells of some languages. One that knows nothing of notebooks gets each cell as a document.
#define BLK_LSP_CELL_TEXT 1U // To read, as `markdown`.
#define BLK_LSP_CELL_CODE 2U

typedef struct blk_lsp_cell {
    blk_document *document;
    blk_piece address; // Of its own, as `cell:/a/b.ipynb#1`.
    blk_piece language;
    uint32_t kind;   // BLK_LSP_CELL_...
    uint32_t number; // It is written here.
} blk_lsp_cell;

typedef struct blk_lsp_notebook {
    uint32_t size; // sizeof(blk_lsp_notebook)
    uint32_t cells_count;
    blk_lsp_cell *cells;
    blk_piece address;
    blk_piece type; // As `jupyter-notebook`.
} blk_lsp_notebook;

// `*notebook_number` is never used again. BLK_INVALID if one of the addresses is open, and
// BLK_LIMIT_REACHED if there are too many. Then nothing changed.
blk_result blk_lsp_notebook_open(
    blk_lsp *lsp, const blk_lsp_notebook *notebook, uint32_t *notebook_number);

typedef struct blk_lsp_cells_change {
    uint32_t size; // sizeof(blk_lsp_cells_change)
    uint32_t notebook;
    uint32_t first;   // The place of the first cell that goes, or where the new ones come.
    uint32_t removed; // How many go. Their numbers are of no use any more.
    blk_lsp_cell *cells;
    uint32_t cells_count;
    uint32_t reserved;
} blk_lsp_cells_change;

// Some cells go, and others come in their place. A cell that moves goes in one call and comes in
// another, whatever the server does meanwhile. As `blk_lsp_notebook_open`. If there is no room to
// say it, the notebook is opened again once there is, and until then nobody asks about its cells.
// Until the server is told that a cell went, no other notebook may have it: BLK_LIMIT_REACHED.
blk_result blk_lsp_notebook_changed(blk_lsp *lsp, const blk_lsp_cells_change *change);

// After the app wrote the file.
blk_result blk_lsp_notebook_saved(blk_lsp *lsp, uint32_t notebook);

// With all of its cells. `blk_lsp_document_close` takes one of them out.
void blk_lsp_notebook_close(blk_lsp *lsp, uint32_t notebook);

// Asking ------------------------------------------------------------------------------------------

typedef struct blk_lsp_question {
    uint32_t size;     // sizeof(blk_lsp_question)
    uint32_t method;   // BLK_LSP_TEXT_DOCUMENT_HOVER and the others.
    uint32_t document; // For the methods of a document.
    uint32_t tab_size; // For the ones that format. Zero is 4.
    uint64_t start;    // Bytes of the text: the place, or where the range starts.
    uint64_t end;
    const blk_range *ranges; // For `selectionRange` and `rangesFormatting`, which have several.
    uint32_t ranges_count;
    uint32_t uses_tabs; // For the ones that format.
    // The new name of `rename`, what `workspace/symbol` looks for, the letter of
    // `onTypeFormatting`, or the `resultId` of the last answer.
    blk_piece text;
    // More keys with their values, as `"context":{"triggerKind":1}`. Without it, what a method
    // cannot be without has its usual value. If there is none it is BLK_INVALID: the `color` of
    // `colorPresentation`, the `context` of `inlineValue`, and what a method without a document is
    // about, as the `command` of `executeCommand`.
    blk_piece json;
    uint64_t tag; // Of the app. It comes back with the answer.
} blk_lsp_question;

// Asks, with the places as the server counts them. `request` is NULL for a method without an
// answer. As `blk_lsp_ask`, and BLK_LIMIT_REACHED too if the server does not have the text of now:
// it has it once more is sent. One that does not want to be told of the texts reads the files, and
// is asked. BLK_UNSUPPORTED too for a cell that the server does not want, and for a text that is
// longer than `out_bytes_max`, which it will not have.
blk_result blk_lsp_question_ask(blk_lsp *lsp, const blk_lsp_question *question, uint32_t *request);

// Asks with parameters that the app wrote. `params` is JSON and is not looked at, and it may be
// empty. `*request` is a number that is never used again. BLK_UNSUPPORTED if the server does not
// have the method, BLK_BUSY if it is not ready, and BLK_LIMIT_REACHED if too many wait. After
// 2,147,483,647 requests, with the ones of the server, it is always BLK_LIMIT_REACHED: the app
// makes another client.
blk_result blk_lsp_ask(
    blk_lsp *lsp, uint32_t method, blk_piece params, uint64_t tag, uint32_t *request);

// The same with one that has no answer.
blk_result blk_lsp_tell(blk_lsp *lsp, uint32_t method, blk_piece params);

// The same two for what a server has of its own, by its name, as `textDocument/switchSourceHeader`
// of clangd. Nobody looks at whether the server has it: one that does not have what is asked
// answers BLK_LSP_FAILED with BLK_LSP_CODE_NO_METHOD. The places of `params` are as the server
// counts them (`blk_lsp_encoding`). BLK_INVALID for a method of the protocol, which has a number.
blk_result blk_lsp_ask_named(
    blk_lsp *lsp, blk_piece name, blk_piece params, uint64_t tag, uint32_t *request);
blk_result blk_lsp_tell_named(blk_lsp *lsp, blk_piece name, blk_piece params);

// No event of it will come. BLK_NOTHING_TO_DO if it does not wait.
blk_result blk_lsp_cancel(blk_lsp *lsp, uint32_t request);

// Answers a BLK_LSP_ASKED. `result` is JSON, or the message if `code` is not zero. **The app looks
// at what this says**: with BLK_LIMIT_REACHED it does not fit in `out_bytes_max` with what waits to
// be sent, and the server still waits for it, so the app keeps it and gives it again after
// `blk_lsp_sent`. BLK_NOTHING_TO_DO if nobody waits for it any more.
blk_result blk_lsp_reply(blk_lsp *lsp, uint32_t request, int32_t code, blk_piece result);

// Values ------------------------------------------------------------------------------------------

// What a message has, for what no other function reads. BLK_LSP_NONE has nothing inside, so several
// of these can be joined.
#define BLK_LSP_KIND_NULL 0U
#define BLK_LSP_KIND_FALSE 1U
#define BLK_LSP_KIND_TRUE 2U
#define BLK_LSP_KIND_NUMBER 3U
#define BLK_LSP_KIND_TEXT 4U
#define BLK_LSP_KIND_LIST 5U
#define BLK_LSP_KIND_OBJECT 6U

typedef struct blk_lsp_value {
    uint32_t size;  // sizeof(blk_lsp_value)
    uint32_t kind;  // BLK_LSP_KIND_...
    uint32_t count; // Of a list, its items. Of an object, its keys.
    uint32_t first; // The first item. In an object, the first key: its value is the `next` of it.
    uint32_t next;  // What is after it and after all that it has inside.
    uint32_t reserved;
    blk_piece text; // Of a text without its quotes, or of a number.
} blk_lsp_value;

// BLK_INVALID if the last event has no such value.
blk_result blk_lsp_value_get(const blk_lsp *lsp, uint32_t value, blk_lsp_value *what);

// The value as JSON, to keep it, or to give it back to the server as `completionItem/resolve`
// wants. BLK_LIMIT_REACHED if it does not fit: then `*json_bytes` is how many bytes it needs, and
// what is in `json` is of no use.
blk_result blk_lsp_value_json(
    const blk_lsp *lsp, uint32_t value, uint8_t *json, uint32_t json_max, uint32_t *json_bytes);

// The value of a key, or BLK_LSP_NONE.
uint32_t blk_lsp_value_of(const blk_lsp *lsp, uint32_t value, const char *key);

// A whole number. BLK_INVALID if it is another thing.
blk_result blk_lsp_value_integer(const blk_lsp *lsp, uint32_t value, int64_t *number);

// Answers -----------------------------------------------------------------------------------------

// A value of the last event, to read it as what the core takes.
typedef struct blk_lsp_answer {
    const blk_lsp *lsp;
    // The one that the server had: the one of now, unless the event `is_old`. NULL is enough for
    // the functions that say nothing of places.
    const blk_text *text;
    uint64_t place; // Where the suggestions without a range go: the one that was asked.
    uint32_t value;
    uint32_t reserved; // Zero.
} blk_lsp_answer;

// These read a value. They **do not allocate**: the app says how many fit. `*count` is how many
// there are, also with BLK_LIMIT_REACHED, when only the first ones were written. Null is an empty
// list, and an item that makes no sense is left out, but for the lists where the others need it:
// there all of it is BLK_INVALID, and the function says so.
//
// As in Monaco, what is old is of no use, but for the colours, the proposals and the problems,
// which the core moves or checks. A place that is not in the text becomes the nearest one. The
// texts that come out are good until the next event.

// Something with a range: a highlight, a link, a lens, a colour, a hint, a problem, or the ranges
// of linked editing alone.
typedef struct blk_lsp_item {
    uint64_t start;
    uint64_t end;   // The same one for something with a place.
    uint32_t value; // All of it, for what else it says.
    uint32_t kind;  // Its `kind`, or zero.
} blk_lsp_item;

blk_result blk_lsp_items_get(
    const blk_lsp_answer *from, blk_lsp_item *items, uint32_t items_max, uint32_t *count);

// One of the lists of `selectionRange`: the ranges around a cursor, from the smallest one.
blk_result blk_lsp_around_get(
    const blk_lsp_answer *from, blk_range *ranges, uint32_t ranges_max, uint32_t *count);

// The edits of a text, in the order that a command wants. BLK_INVALID if two of them are over the
// same text or if one makes no sense, and then a server has a mistake: the others alone would leave
// half of what it wants. One with a `snippet` and no `newText` is so: this client does not say that
// it knows them. BLK_LIMIT_REACHED if there are more than `edits_max`: `*count` says how many.
blk_result blk_lsp_edits_get(
    const blk_lsp_answer *from, blk_edit *edits, uint32_t edits_max, uint32_t *count);

#define BLK_LSP_FILE_EDITED 0U
#define BLK_LSP_FILE_CREATED 1U
#define BLK_LSP_FILE_RENAMED 2U
#define BLK_LSP_FILE_DELETED 3U

#define BLK_LSP_FILE_OVERWRITES 1U
#define BLK_LSP_FILE_MAY_BE_THERE 2U // `ignoreIfExists`, or `ignoreIfNotExists`.
#define BLK_LSP_FILE_WITH_ALL 4U     // `recursive`

// What a `WorkspaceEdit` does to one file.
typedef struct blk_lsp_file_edit {
    blk_piece address;
    blk_piece address_new; // Of one that is renamed.
    uint32_t kind;         // BLK_LSP_FILE_...
    uint32_t flags;
    uint32_t document; // The number of the one in `address`, or zero if it is not open.
    // 1 if the edits are of another version of it, so they are of no use. If the server does not
    // say which one, it is the one that it had when it was asked. In what comes without being
    // asked, as `workspace/applyEdit`, nobody knows, and it is 0.
    uint32_t is_old;
    uint32_t edits; // The value for `blk_lsp_edits_get`.
    uint32_t reserved;
} blk_lsp_file_edit;

// In the order to do them. BLK_INVALID if one has no address or no edits: half of what a server
// wants to do is worse than nothing.
blk_result blk_lsp_files_get(
    const blk_lsp_answer *from, blk_lsp_file_edit *files, uint32_t files_max, uint32_t *count);

// Definitions, references, symbols of the workspace, and the symbols and calls of a hierarchy. The
// columns are the ones of the server. `id` is the value of each one.
blk_result blk_lsp_references_get(const blk_lsp_answer *from, blk_reference *references,
    uint32_t references_max, uint32_t *count);

// The symbols of a document, for `blk_symbols_mark` and `blk_sticky`. `values` has the value of
// each one, with its name and its kind. BLK_INVALID if one has no range: the ones inside of it
// would hang from another one.
blk_result blk_lsp_symbols_get(const blk_lsp_answer *from, blk_symbol *symbols, uint32_t *values,
    uint32_t symbols_max, uint32_t *count);

// For `blk_folds_give`.
blk_result blk_lsp_folds_get(
    const blk_lsp_answer *from, blk_fold_given *folds, uint32_t folds_max, uint32_t *count);

// The `data` of semantic tokens, for `blk_server_tokens`. BLK_INVALID if one is no such number.
blk_result blk_lsp_numbers_get(
    const blk_lsp_answer *from, uint32_t *numbers, uint32_t numbers_max, uint32_t *count);

// The `edits` of semantic tokens, in order, for `blk_server_change`. Their numbers go to `numbers`.
// With BLK_LIMIT_REACHED and room for all the edits, it is the numbers that do not fit: the `count`
// of all the edits together is the room that they need. BLK_INVALID if one has no place, or if one
// of its numbers is no such number.
blk_result blk_lsp_token_edits_get(const blk_lsp_answer *from, blk_server_edit *edits,
    uint32_t edits_max, uint32_t *count, uint32_t *numbers, uint32_t numbers_max);

// The proposals of `completion`, for a list of `blk_completion_answer_give`. `id` is the value of
// each one: an app that wants more of them later keeps their JSON, which goes as it is to
// `completionItem/resolve`. The letters that accept one are the `commitCharacters` of its value.
blk_result blk_lsp_proposals_get(const blk_lsp_answer *from, blk_proposal *proposals,
    uint32_t proposals_max, uint32_t *count, uint32_t *is_incomplete);

// The suggestions of `inlineCompletion`, for `blk_suggestions_set`. `id` is the value. In the text
// of each one a `\r\n` or a `\r` is a `\n`, and from then on in that value too.
blk_result blk_lsp_suggestions_get(const blk_lsp_answer *from, blk_suggestion *suggestions,
    uint32_t suggestions_max, uint32_t *count);

// The `diagnostics`, for `blk_problems_sort`: an error is 4 and an advice is 1. `id` is the value.
blk_result blk_lsp_problems_get(const blk_lsp_answer *from, uint32_t file, blk_problem *problems,
    uint32_t problems_max, uint32_t *count);

// The answer of `codeAction`, for `blk_actions_choose`. `id` is the value.
blk_result blk_lsp_actions_get(
    const blk_lsp_answer *from, blk_action *actions, uint32_t actions_max, uint32_t *count);

typedef struct blk_lsp_signatures {
    uint32_t size;      // sizeof(blk_lsp_signatures)
    uint32_t count;     // Zero if there are none, and then the others are BLK_LSP_NONE.
    uint32_t active;    // Which one is to be seen.
    uint32_t signature; // Its value.
    uint32_t parameter; // The value of the parameter to be seen, or BLK_LSP_NONE.
    uint32_t reserved;
} blk_lsp_signatures;

blk_result blk_lsp_signatures_get(const blk_lsp_answer *from, blk_lsp_signatures *signatures);

// What a person reads, as the `contents` of `hover` or the `documentation` of a proposal, which the
// protocol writes in five ways: here it is one text, in Markdown if `*is_markdown`. A string alone
// is Markdown in the `contents` of `hover`, and a text as it is anywhere else.
// BLK_LIMIT_REACHED if it does not fit: then `*words_bytes` is how many bytes it needs, and what is
// in `words` is of no use.
blk_result blk_lsp_words_get(const blk_lsp_answer *from, uint8_t *words, uint32_t words_max,
    uint32_t *words_bytes, uint32_t *is_markdown);

// Files -------------------------------------------------------------------------------------------

// `address` is as in `blk_lsp_document_open`. A pattern is a text as `**/*.{c,h}`, or a
// `RelativePattern`. As in Monaco, what is compared is the path: the scheme of `baseUri` does not
// count, and the `scheme` of a filter does. What is after a folder is always a glob, so `[id].tsx`
// there is `i.tsx` or `d.tsx`, and never a file that is called so.

// 1 if a file is what a `GlobPattern` says, as the ones that a server gives with
// `workspace/didChangeWatchedFiles` and with the operations of files. 0 if it is not, or if the
// value is no pattern.
uint32_t blk_lsp_pattern_has(const blk_lsp_answer *from, blk_piece address);

// How well a `DocumentSelector` goes with a document, as Monaco counts it: 10 if it says its
// language, its scheme or its pattern, 5 if it takes any, and 0 if it is not for it. A server
// registers each method with one, or with null, which is every document of that server: the app
// looks at that before (BLK_LSP_KIND_NULL), because here it is no selector, and it is 0.
uint32_t blk_lsp_selector_score(const blk_lsp_answer *from, blk_piece address, blk_piece language);

// The same for a cell of a notebook, which some selectors name.
uint32_t blk_lsp_selector_score_cell(const blk_lsp_answer *from, blk_piece address,
    blk_piece language, blk_piece notebook, blk_piece type);

// Methods -----------------------------------------------------------------------------------------

// The ones of version 3.18. A method keeps its number for ever, and a new one comes after the last.
// oracle/lsp.mjs writes this list.
// clang-format off
// methods: start
#define BLK_LSP_CANCEL_REQUEST 0U // $/cancelRequest
#define BLK_LSP_LOG_TRACE 1U // $/logTrace
#define BLK_LSP_PROGRESS 2U // $/progress
#define BLK_LSP_SET_TRACE 3U // $/setTrace
#define BLK_LSP_CALL_HIERARCHY_INCOMING_CALLS 4U // callHierarchy/incomingCalls
#define BLK_LSP_CALL_HIERARCHY_OUTGOING_CALLS 5U // callHierarchy/outgoingCalls
#define BLK_LSP_CLIENT_REGISTER_CAPABILITY 6U // client/registerCapability
#define BLK_LSP_CLIENT_UNREGISTER_CAPABILITY 7U // client/unregisterCapability
#define BLK_LSP_CODE_ACTION_RESOLVE 8U // codeAction/resolve
#define BLK_LSP_CODE_LENS_RESOLVE 9U // codeLens/resolve
#define BLK_LSP_COMPLETION_ITEM_RESOLVE 10U // completionItem/resolve
#define BLK_LSP_DOCUMENT_LINK_RESOLVE 11U // documentLink/resolve
#define BLK_LSP_EXIT 12U // exit
#define BLK_LSP_INITIALIZE 13U // initialize
#define BLK_LSP_INITIALIZED 14U // initialized
#define BLK_LSP_INLAY_HINT_RESOLVE 15U // inlayHint/resolve
#define BLK_LSP_NOTEBOOK_DOCUMENT_DID_CHANGE 16U // notebookDocument/didChange
#define BLK_LSP_NOTEBOOK_DOCUMENT_DID_CLOSE 17U // notebookDocument/didClose
#define BLK_LSP_NOTEBOOK_DOCUMENT_DID_OPEN 18U // notebookDocument/didOpen
#define BLK_LSP_NOTEBOOK_DOCUMENT_DID_SAVE 19U // notebookDocument/didSave
#define BLK_LSP_SHUTDOWN 20U // shutdown
#define BLK_LSP_TELEMETRY_EVENT 21U // telemetry/event
#define BLK_LSP_TEXT_DOCUMENT_CODE_ACTION 22U // textDocument/codeAction
#define BLK_LSP_TEXT_DOCUMENT_CODE_LENS 23U // textDocument/codeLens
#define BLK_LSP_TEXT_DOCUMENT_COLOR_PRESENTATION 24U // textDocument/colorPresentation
#define BLK_LSP_TEXT_DOCUMENT_COMPLETION 25U // textDocument/completion
#define BLK_LSP_TEXT_DOCUMENT_DECLARATION 26U // textDocument/declaration
#define BLK_LSP_TEXT_DOCUMENT_DEFINITION 27U // textDocument/definition
#define BLK_LSP_TEXT_DOCUMENT_DIAGNOSTIC 28U // textDocument/diagnostic
#define BLK_LSP_TEXT_DOCUMENT_DID_CHANGE 29U // textDocument/didChange
#define BLK_LSP_TEXT_DOCUMENT_DID_CLOSE 30U // textDocument/didClose
#define BLK_LSP_TEXT_DOCUMENT_DID_OPEN 31U // textDocument/didOpen
#define BLK_LSP_TEXT_DOCUMENT_DID_SAVE 32U // textDocument/didSave
#define BLK_LSP_TEXT_DOCUMENT_DOCUMENT_COLOR 33U // textDocument/documentColor
#define BLK_LSP_TEXT_DOCUMENT_DOCUMENT_HIGHLIGHT 34U // textDocument/documentHighlight
#define BLK_LSP_TEXT_DOCUMENT_DOCUMENT_LINK 35U // textDocument/documentLink
#define BLK_LSP_TEXT_DOCUMENT_DOCUMENT_SYMBOL 36U // textDocument/documentSymbol
#define BLK_LSP_TEXT_DOCUMENT_FOLDING_RANGE 37U // textDocument/foldingRange
#define BLK_LSP_TEXT_DOCUMENT_FORMATTING 38U // textDocument/formatting
#define BLK_LSP_TEXT_DOCUMENT_HOVER 39U // textDocument/hover
#define BLK_LSP_TEXT_DOCUMENT_IMPLEMENTATION 40U // textDocument/implementation
#define BLK_LSP_TEXT_DOCUMENT_INLAY_HINT 41U // textDocument/inlayHint
#define BLK_LSP_TEXT_DOCUMENT_INLINE_COMPLETION 42U // textDocument/inlineCompletion
#define BLK_LSP_TEXT_DOCUMENT_INLINE_VALUE 43U // textDocument/inlineValue
#define BLK_LSP_TEXT_DOCUMENT_LINKED_EDITING_RANGE 44U // textDocument/linkedEditingRange
#define BLK_LSP_TEXT_DOCUMENT_MONIKER 45U // textDocument/moniker
#define BLK_LSP_TEXT_DOCUMENT_ON_TYPE_FORMATTING 46U // textDocument/onTypeFormatting
#define BLK_LSP_TEXT_DOCUMENT_PREPARE_CALL_HIERARCHY 47U // textDocument/prepareCallHierarchy
#define BLK_LSP_TEXT_DOCUMENT_PREPARE_RENAME 48U // textDocument/prepareRename
#define BLK_LSP_TEXT_DOCUMENT_PREPARE_TYPE_HIERARCHY 49U // textDocument/prepareTypeHierarchy
#define BLK_LSP_TEXT_DOCUMENT_PUBLISH_DIAGNOSTICS 50U // textDocument/publishDiagnostics
#define BLK_LSP_TEXT_DOCUMENT_RANGE_FORMATTING 51U // textDocument/rangeFormatting
#define BLK_LSP_TEXT_DOCUMENT_RANGES_FORMATTING 52U // textDocument/rangesFormatting
#define BLK_LSP_TEXT_DOCUMENT_REFERENCES 53U // textDocument/references
#define BLK_LSP_TEXT_DOCUMENT_RENAME 54U // textDocument/rename
#define BLK_LSP_TEXT_DOCUMENT_SELECTION_RANGE 55U // textDocument/selectionRange
#define BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL 56U // textDocument/semanticTokens/full
#define BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL_DELTA 57U
#define BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_RANGE 58U // textDocument/semanticTokens/range
#define BLK_LSP_TEXT_DOCUMENT_SIGNATURE_HELP 59U // textDocument/signatureHelp
#define BLK_LSP_TEXT_DOCUMENT_TYPE_DEFINITION 60U // textDocument/typeDefinition
#define BLK_LSP_TEXT_DOCUMENT_WILL_SAVE 61U // textDocument/willSave
#define BLK_LSP_TEXT_DOCUMENT_WILL_SAVE_WAIT_UNTIL 62U // textDocument/willSaveWaitUntil
#define BLK_LSP_TYPE_HIERARCHY_SUBTYPES 63U // typeHierarchy/subtypes
#define BLK_LSP_TYPE_HIERARCHY_SUPERTYPES 64U // typeHierarchy/supertypes
#define BLK_LSP_WINDOW_LOG_MESSAGE 65U // window/logMessage
#define BLK_LSP_WINDOW_SHOW_DOCUMENT 66U // window/showDocument
#define BLK_LSP_WINDOW_SHOW_MESSAGE 67U // window/showMessage
#define BLK_LSP_WINDOW_SHOW_MESSAGE_REQUEST 68U // window/showMessageRequest
#define BLK_LSP_WINDOW_WORK_DONE_PROGRESS_CANCEL 69U // window/workDoneProgress/cancel
#define BLK_LSP_WINDOW_WORK_DONE_PROGRESS_CREATE 70U // window/workDoneProgress/create
#define BLK_LSP_WORKSPACE_APPLY_EDIT 71U // workspace/applyEdit
#define BLK_LSP_WORKSPACE_CODE_LENS_REFRESH 72U // workspace/codeLens/refresh
#define BLK_LSP_WORKSPACE_CONFIGURATION 73U // workspace/configuration
#define BLK_LSP_WORKSPACE_DIAGNOSTIC 74U // workspace/diagnostic
#define BLK_LSP_WORKSPACE_DIAGNOSTIC_REFRESH 75U // workspace/diagnostic/refresh
#define BLK_LSP_WORKSPACE_DID_CHANGE_CONFIGURATION 76U // workspace/didChangeConfiguration
#define BLK_LSP_WORKSPACE_DID_CHANGE_WATCHED_FILES 77U // workspace/didChangeWatchedFiles
#define BLK_LSP_WORKSPACE_DID_CHANGE_WORKSPACE_FOLDERS 78U // workspace/didChangeWorkspaceFolders
#define BLK_LSP_WORKSPACE_DID_CREATE_FILES 79U // workspace/didCreateFiles
#define BLK_LSP_WORKSPACE_DID_DELETE_FILES 80U // workspace/didDeleteFiles
#define BLK_LSP_WORKSPACE_DID_RENAME_FILES 81U // workspace/didRenameFiles
#define BLK_LSP_WORKSPACE_EXECUTE_COMMAND 82U // workspace/executeCommand
#define BLK_LSP_WORKSPACE_FOLDING_RANGE_REFRESH 83U // workspace/foldingRange/refresh
#define BLK_LSP_WORKSPACE_INLAY_HINT_REFRESH 84U // workspace/inlayHint/refresh
#define BLK_LSP_WORKSPACE_INLINE_VALUE_REFRESH 85U // workspace/inlineValue/refresh
#define BLK_LSP_WORKSPACE_SEMANTIC_TOKENS_REFRESH 86U // workspace/semanticTokens/refresh
#define BLK_LSP_WORKSPACE_SYMBOL 87U // workspace/symbol
#define BLK_LSP_WORKSPACE_TEXT_DOCUMENT_CONTENT 88U // workspace/textDocumentContent
#define BLK_LSP_WORKSPACE_TEXT_DOCUMENT_CONTENT_REFRESH 89U // workspace/textDocumentContent/refresh
#define BLK_LSP_WORKSPACE_WILL_CREATE_FILES 90U // workspace/willCreateFiles
#define BLK_LSP_WORKSPACE_WILL_DELETE_FILES 91U // workspace/willDeleteFiles
#define BLK_LSP_WORKSPACE_WILL_RENAME_FILES 92U // workspace/willRenameFiles
#define BLK_LSP_WORKSPACE_WORKSPACE_FOLDERS 93U // workspace/workspaceFolders
#define BLK_LSP_WORKSPACE_SYMBOL_RESOLVE 94U // workspaceSymbol/resolve
// methods: end
// clang-format on

#ifdef __cplusplus
}
#endif

#endif
#endif

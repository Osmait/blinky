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
    uint32_t size;              // sizeof(blk_lsp_options)
    uint32_t message_bytes_max; // That comes. Zero is 16 MiB. A longer one is skipped.
    uint32_t values_max;        // Of one message: 16 bytes each. Zero is 1,048,576.
    uint32_t out_bytes_max;     // That wait to be sent. Zero is 4 MiB.
    uint32_t requests_max;      // That wait, on each side. Zero is 256.
    uint32_t registrations_max; // What a server adds to what it can do. Zero is 256.
    uint32_t documents_max;     // Open at once: 2.2 KiB each. Zero is 256.
    uint32_t reserved;
    blk_allocator allocator;
} blk_lsp_options;

// **Allocates**, once.
blk_result blk_lsp_create(const blk_lsp_options *options, blk_lsp **lsp);
void blk_lsp_destroy(blk_lsp *lsp);

// Bytes -------------------------------------------------------------------------------------------

// What waits to be sent, until something else is asked, told or answered. The app says how much of
// it was sent.
const uint8_t *blk_lsp_pending(const blk_lsp *lsp, uint32_t *bytes);
blk_result blk_lsp_sent(blk_lsp *lsp, uint32_t bytes);

// Events.
#define BLK_LSP_MORE 0U  // All the bytes were read, and nothing else happened.
#define BLK_LSP_READY 1U // The server started. `value` is its answer: `capabilities`, `serverInfo`.
#define BLK_LSP_ANSWERED 2U // `request` of the app. `value` is the result.
#define BLK_LSP_FAILED 3U   // `request` of the app has no answer. `code` says why.
#define BLK_LSP_ASKED 4U    // The server waits for `blk_lsp_reply` to `request`. `value` has what.
#define BLK_LSP_TOLD 5U     // Something of the server that waits for nothing.
#define BLK_LSP_SKIPPED 6U  // A message that nobody understands, or that is too long.
#define BLK_LSP_STOPPED 7U  // It ended as it was asked, and its process will.
#define BLK_LSP_LOST 8U     // It ended by itself, or nobody can understand it any more.

// `code` is the one of the server, or one of these.
#define BLK_LSP_CODE_LOST (-1)     // The server is not there any more.
#define BLK_LSP_CODE_TOO_LONG (-2) // Its answer did not fit.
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
    uint32_t is_old;   // 1 if its text is another one now, or if it is closed.
    uint32_t reserved;
    blk_piece message; // With BLK_LSP_FAILED, what the server says.
} blk_lsp_event;

// Reads up to the next event. `*taken` is how many bytes it read, and the app comes back with the
// others until it answers BLK_LSP_MORE. After BLK_LSP_LOST each request that waited has failed.
//
// The values of an event and its texts are good until the next call.
blk_result blk_lsp_read(blk_lsp *lsp, const uint8_t *bytes, uint64_t bytes_count, uint64_t *taken,
    blk_lsp_event *event);

// The process of the server ended. The next events say what was lost.
void blk_lsp_lose(blk_lsp *lsp);

// The life of a server
// -----------------------------------------------------------------------------

typedef struct blk_lsp_start {
    uint32_t size; // sizeof(blk_lsp_start)
    uint32_t reserved;
    int64_t process;   // The number of the process of the app, so the server ends with it. Or 0.
    blk_piece name;    // Of the app.
    blk_piece version; // Of the app.
    blk_piece folder;  // The address of its folder, as `file:///home/a/b`. It may be empty.
    blk_piece folder_name;  // That a person reads.
    blk_piece options_json; // `initializationOptions`, which each server says. It may be empty.
    blk_piece locale;       // As `en`. It may be empty.
} blk_lsp_start;

// Nothing else is asked until BLK_LSP_READY. A client starts once: another one is for the same
// server when it starts again.
blk_result blk_lsp_start_server(blk_lsp *lsp, const blk_lsp_start *start);

// BLK_LSP_STOPPED comes later. BLK_NOTHING_TO_DO if it is not working.
blk_result blk_lsp_stop_server(blk_lsp *lsp);

// 1 if the server has a method, as it is now: it may add some later.
uint32_t blk_lsp_has(const blk_lsp *lsp, uint32_t method);

// BLK_ENCODING_..., what it counts its columns in.
uint32_t blk_lsp_encoding(const blk_lsp *lsp);

// Documents ---------------------------------------------------------------------------------------

// The server has the text of each one, and gets only what changes in it. For that the client keeps
// one snapshot of each, so a document is closed here before it is destroyed.

// `address` is as `file:///home/a/b.c`, with 2 KiB at most, and `language` as `c`. It may be opened
// before the server is ready. `*document_number` is never used again. BLK_INVALID if that address
// is open, and BLK_LIMIT_REACHED if there are too many.
blk_result blk_lsp_document_open(blk_lsp *lsp, blk_document *document, blk_piece address,
    blk_piece language, uint32_t *document_number);

// After each command, undo or redo that changed the text, with none left out. BLK_LIMIT_REACHED if
// there is no room for the changes: once there is, all of the text goes.
blk_result blk_lsp_document_changed(blk_lsp *lsp, uint32_t document);

// After the app wrote the file.
blk_result blk_lsp_document_saved(blk_lsp *lsp, uint32_t document);

void blk_lsp_document_close(blk_lsp *lsp, uint32_t document);

// The number of an address that a server says, or zero if it is not open.
uint32_t blk_lsp_document_find(const blk_lsp *lsp, blk_piece address);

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
    // cannot be without has its usual value.
    blk_piece json;
    uint64_t tag; // Of the app. It comes back with the answer.
} blk_lsp_question;

// Asks, with the places as the server counts them. `request` is NULL for a method without an
// answer. As `blk_lsp_ask`, and BLK_LIMIT_REACHED too if the server does not have the text of now.
blk_result blk_lsp_question_ask(blk_lsp *lsp, const blk_lsp_question *question, uint32_t *request);

// Asks with parameters that the app wrote. `params` is JSON and is not looked at, and it may be
// empty. `*request` is a number that is never used again. BLK_UNSUPPORTED if the server does not
// have the method, BLK_BUSY if it is not ready, and BLK_LIMIT_REACHED if too many wait.
blk_result blk_lsp_ask(
    blk_lsp *lsp, uint32_t method, blk_piece params, uint64_t tag, uint32_t *request);

// The same with one that has no answer.
blk_result blk_lsp_tell(blk_lsp *lsp, uint32_t method, blk_piece params);

// No event of it will come. BLK_NOTHING_TO_DO if it does not wait.
blk_result blk_lsp_cancel(blk_lsp *lsp, uint32_t request);

// Answers a BLK_LSP_ASKED. `result` is JSON, or the message if `code` is not zero.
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
// wants. BLK_LIMIT_REACHED if it does not fit.
blk_result blk_lsp_value_json(
    const blk_lsp *lsp, uint32_t value, uint8_t *json, uint32_t json_max, uint32_t *json_bytes);

// The value of a key, or BLK_LSP_NONE.
uint32_t blk_lsp_value_of(const blk_lsp *lsp, uint32_t value, const char *key);

// A whole number. BLK_INVALID if it is another thing.
blk_result blk_lsp_value_integer(const blk_lsp *lsp, uint32_t value, int64_t *number);

// Methods -----------------------------------------------------------------------------------------

// The ones of version 3.18. oracle/lsp.mjs writes this list.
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

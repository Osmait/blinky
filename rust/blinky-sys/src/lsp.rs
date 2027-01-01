// Written by `tools/rust` from `include/blinky_lsp.h`. Do not edit it.
use crate::prelude::*;

#[repr(C)]
pub struct blk_lsp {
    _inside: [u8; 0],
    _alone: Alone,
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_lsp_options {
    /// sizeof(blk_lsp_options)
    pub size: u32,
    /// That comes. Zero is 16 MiB, 1 KiB the least. A longer one is skipped.
    pub message_bytes_max: u32,
    /// Of one message: 16 bytes each. Zero is 1,048,576.
    pub values_max: u32,
    /// That wait to be sent. Zero is 4 MiB, 16 KiB is the least and 1 GiB the most. A text that
    /// takes more, with its escapes, is never told: twice the size of the largest file is enough for
    /// almost any.
    pub out_bytes_max: u32,
    /// That wait, on each side. Zero is 256.
    pub requests_max: u32,
    /// What a server adds to what it can do. Zero is 256.
    pub registrations_max: u32,
    /// Open at once, with the cells: 2.2 KiB each. Zero is 256.
    pub documents_max: u32,
    /// The same, and it is 2.2 KiB each too. Zero is 16.
    pub notebooks_max: u32,
    pub allocator: blk_allocator,
    /// BLK_LSP_GIVES_NAMED or zero.
    pub flags: u32,
    pub reserved: u32,
}
sized!(blk_lsp_options);
/// What a server asks with a method that the protocol does not have, as
/// `workspace/executeClientCommand` of the one of Java, comes as BLK_LSP_ASKED, with BLK_LSP_NONE in
/// `method` and its name in `message`. The app answers all of them, and the ones that it does not
/// know with BLK_LSP_CODE_NO_METHOD. Without this the client says so by itself, and nothing comes.
///
/// What it tells with a name of its own always comes, as BLK_LSP_TOLD, but for the names that start
/// with `$/`, as `$/typescriptVersion`: the protocol lets a client ignore those, and they only come
/// with this.
pub const BLK_LSP_GIVES_NAMED: u32 = 1;
extern "C" {
    /// **Allocates**, once.
    pub fn blk_lsp_create(options: *const blk_lsp_options, lsp: *mut *mut blk_lsp) -> blk_result;
}
extern "C" {
    pub fn blk_lsp_destroy(lsp: *mut blk_lsp);
}
extern "C" {
    /// What waits to be sent. The app says how much of it was sent. It is good until the next call that
    /// may write: the ones that ask, tell or answer, and also `blk_lsp_read`, because the client answers
    /// some requests by itself, and `blk_lsp_sent`, because what waited for room goes then. So an app
    /// that reads while it is still writing these bytes, as with io_uring, writes a copy of them.
    pub fn blk_lsp_pending(lsp: *const blk_lsp, bytes: *mut u32) -> *const u8;
}
extern "C" {
    pub fn blk_lsp_sent(lsp: *mut blk_lsp, bytes: u32) -> blk_result;
}
/// Events.
/// All the bytes were read, and nothing else happened.
pub const BLK_LSP_MORE: u32 = 0;
/// The server started. `value` is its answer: `capabilities`, `serverInfo`.
pub const BLK_LSP_READY: u32 = 1;
/// `request` of the app. `value` is the result.
pub const BLK_LSP_ANSWERED: u32 = 2;
/// `request` of the app has no answer. `code` says why.
pub const BLK_LSP_FAILED: u32 = 3;
/// The server waits for `blk_lsp_reply` to `request`. `value` has what.
pub const BLK_LSP_ASKED: u32 = 4;
/// Something of the server that waits for nothing, or that has its answer. `code` is zero, but for
/// what the client refused by itself, which is BLK_LSP_CODE_FAILED: a registration that has no room
/// or makes no sense, and then none of its message is there, or one to take back that is not there,
/// and then the others of its message went.
pub const BLK_LSP_TOLD: u32 = 5;
/// A message that nobody understands, or that is too long. If it is an answer to a request of the
/// app that is BLK_LSP_FAILED, and a request of the server has an error as its answer.
pub const BLK_LSP_SKIPPED: u32 = 6;
/// It ended as it was asked, and its process will. Nothing comes later.
pub const BLK_LSP_STOPPED: u32 = 7;
/// It ended by itself, or nobody can understand it any more. Nothing comes later here either: the
/// app ends its process, closes what it opened, and makes another client if it wants the server
/// again.
pub const BLK_LSP_LOST: u32 = 8;
/// `code` is the one of the server, or one of these. `is_own_code` says which.
/// The server is not there any more.
pub const BLK_LSP_CODE_LOST: blk_result = -1;
/// Its answer did not fit.
pub const BLK_LSP_CODE_TOO_LONG: blk_result = -2;
/// Its answer is not JSON, or not UTF-8.
pub const BLK_LSP_CODE_BROKEN: blk_result = -3;
pub const BLK_LSP_CODE_NO_METHOD: blk_result = -32601;
pub const BLK_LSP_CODE_INTERNAL: blk_result = -32603;
/// The text changed, and it is of no use.
pub const BLK_LSP_CODE_CONTENT_CHANGED: blk_result = -32801;
pub const BLK_LSP_CODE_CANCELLED: blk_result = -32800;
pub const BLK_LSP_CODE_FAILED: blk_result = -32803;
pub const BLK_LSP_NONE: u32 = u32::MAX;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_lsp_event {
    /// sizeof(blk_lsp_event)
    pub size: u32,
    /// BLK_LSP_MORE and the others.
    pub kind: u32,
    /// BLK_LSP_TEXT_DOCUMENT_HOVER and the others, or BLK_LSP_NONE.
    pub method: u32,
    /// Zero if it has none.
    pub request: u32,
    /// Of the request of the app.
    pub tag: u64,
    /// The result, the parameters or the error. BLK_LSP_NONE if there is none.
    pub value: u32,
    pub code: i32,
    /// What it is about, or zero.
    pub document: u32,
    /// Of the document, when it was asked.
    pub version: u32,
    /// 1 if its text is another one now, or if it is closed. A server that does not want the changes
    /// has the text of when the file was opened, or of the last `blk_lsp_document_saved`.
    pub is_old: u32,
    /// 1 if `code` is of this client. A server may use the same numbers.
    pub is_own_code: u32,
    /// With BLK_LSP_FAILED, what the server says. With BLK_LSP_TOLD and BLK_LSP_ASKED, the name of
    /// the method: a server may tell something of its own, which has BLK_LSP_NONE in `method`, and
    /// ask for it with BLK_LSP_GIVES_NAMED, which says which ones are left out without it. The
    /// answer to `blk_lsp_ask_named` has BLK_LSP_NONE too, and the app knows it by its `tag`.
    pub message: blk_piece,
}
sized!(blk_lsp_event);
extern "C" {
    /// Reads up to the next event. `*taken` is how many bytes it read, and the app comes back with the
    /// others until it answers BLK_LSP_MORE. Each request has one event at its end, unless the app
    /// cancelled it: the ones that wait fail with BLK_LSP_CODE_LOST before BLK_LSP_STOPPED or
    /// BLK_LSP_LOST, and among them may be `initialize` and `shutdown`, which the client asks by itself.
    /// One of these two comes once, and after it each call reads all the bytes and answers
    /// BLK_LSP_MORE.
    ///
    /// The values of an event and its texts are good until the next call.
    pub fn blk_lsp_read(lsp: *mut blk_lsp, bytes: *const u8, bytes_count: u64, taken: *mut u64, event: *mut blk_lsp_event) -> blk_result;
}
extern "C" {
    /// The process of the server ended. The next events say what was lost. After BLK_LSP_STOPPED or
    /// BLK_LSP_LOST the app knows it, and there are none.
    pub fn blk_lsp_lose(lsp: *mut blk_lsp);
}
/// The app asks for the problems of each text, with BLK_LSP_TEXT_DOCUMENT_DIAGNOSTIC: after it opens
/// it, after each change, and when the server asks for BLK_LSP_WORKSPACE_DIAGNOSTIC_REFRESH. Without
/// this the client does not say that it can, and every server sends them alone, as BLK_LSP_TOLD with
/// BLK_LSP_TEXT_DOCUMENT_PUBLISH_DIAGNOSTICS.
///
/// Some servers, as pyright, tell nothing to an app that says it, and rust-analyzer tells only what
/// the compiler finds. What is asked and what comes alone are two lists, and a person sees both.
pub const BLK_LSP_ASKS_PROBLEMS: u32 = 1;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_lsp_start {
    /// sizeof(blk_lsp_start)
    pub size: u32,
    /// BLK_LSP_ASKS_PROBLEMS or zero.
    pub flags: u32,
    /// The number of the process of the app, so the server ends with it. Or 0.
    pub process: i64,
    /// Of the app.
    pub name: blk_piece,
    /// Of the app.
    pub version: blk_piece,
    /// The address of its folder, as `file:///home/a/b`. It may be empty.
    pub folder: blk_piece,
    /// That a person reads.
    pub folder_name: blk_piece,
    /// `initializationOptions`, which each server says. It may be empty.
    pub options_json: blk_piece,
    /// As `en`. It may be empty.
    pub locale: blk_piece,
    /// `capabilities.experimental`: which messages of its own the app knows, as
    /// `{"serverStatusNotification":true}` for rust-analyzer. Many servers only send them so. It may
    /// be empty.
    pub experimental_json: blk_piece,
}
sized!(blk_lsp_start);
extern "C" {
    /// Nothing else is asked until BLK_LSP_READY. A client starts once: another one is for the same
    /// server when it starts again.
    pub fn blk_lsp_start_server(lsp: *mut blk_lsp, start: *const blk_lsp_start) -> blk_result;
}
extern "C" {
    /// BLK_LSP_STOPPED comes later. This has a place of its own, so it works also when `requests_max`
    /// requests wait. BLK_NOTHING_TO_DO if the server is not working, and BLK_LIMIT_REACHED if it did
    /// not read what was sent before, up to `out_bytes_max`: then the app ends its process.
    pub fn blk_lsp_stop_server(lsp: *mut blk_lsp) -> blk_result;
}
extern "C" {
    /// 1 if the server has a method, as it is now: it may add some later.
    /// What a server adds later is for any document here. If it is for some, the event of
    /// BLK_LSP_CLIENT_REGISTER_CAPABILITY has its `documentSelector`, for `blk_lsp_selector_score`.
    pub fn blk_lsp_has(lsp: *const blk_lsp, method: u32) -> u32;
}
extern "C" {
    /// BLK_ENCODING_..., what it counts its columns in.
    pub fn blk_lsp_encoding(lsp: *const blk_lsp) -> u32;
}
extern "C" {
    /// `address` is as `file:///home/a/b.c`, with 2 KiB at most, and `language` as `c`. It may be opened
    /// before the server is ready. `*document_number` is never used again. BLK_INVALID if that address
    /// is open, and BLK_LIMIT_REACHED if there are too many. `file:///C:/a.c` and `file:///c%3A/a.c` are
    /// the same one. One that is too long for the server is open here all the same, and what is asked
    /// about it is BLK_UNSUPPORTED.
    pub fn blk_lsp_document_open(lsp: *mut blk_lsp, document: *mut blk_document, address: blk_piece, language: blk_piece, document_number: *mut u32) -> blk_result;
}
extern "C" {
    /// After each command, undo or redo that changed the text, with none left out. After one that did
    /// not, as how lines end, nothing is sent. BLK_LIMIT_REACHED if there is no room for the changes:
    /// once there is, all of the text goes. BLK_UNSUPPORTED if all of it has to go and it is longer than
    /// `out_bytes_max`, or all the cells of its notebook are: nothing goes until it is shorter, and the
    /// app that wants it makes a client with more room.
    ///
    /// A server counts up to 2,147,483,647 changes of a text, or of a notebook with the ones of its
    /// cells. After them it is BLK_LIMIT_REACHED each time, also for `blk_lsp_notebook_changed`, and
    /// what is asked about that text too: the app closes it and opens it again.
    pub fn blk_lsp_document_changed(lsp: *mut blk_lsp, document: u32) -> blk_result;
}
extern "C" {
    /// After the app wrote the file. BLK_LIMIT_REACHED and BLK_UNSUPPORTED as above.
    pub fn blk_lsp_document_saved(lsp: *mut blk_lsp, document: u32) -> blk_result;
}
extern "C" {
    /// What changes in a document from now on waits until the server answers `request`, or until the app
    /// cancels it. It is for an answer that is only good with the text of when it was asked: with
    /// `completionItem/resolve`, rust-analyzer says no import once it was told of another text. The app
    /// calls `blk_lsp_document_changed` as always, and it is BLK_OK. When the request ends, all of the
    /// text goes, before the app sees the event. With `blk_lsp_document_saved` it goes at once.
    ///
    /// Meanwhile what is asked about the new text is BLK_LIMIT_REACHED. So it should be short, and as
    /// the client has no clock, the app cancels the request if it takes too long: a second is enough.
    /// Another request takes the place of this one. BLK_NOTHING_TO_DO if nobody waits for `request`,
    /// and BLK_INVALID if the document is not open.
    pub fn blk_lsp_document_hold(lsp: *mut blk_lsp, document: u32, request: u32) -> blk_result;
}
extern "C" {
    pub fn blk_lsp_document_close(lsp: *mut blk_lsp, document: u32);
}
extern "C" {
    /// The number of an address that a server says, or zero if it is not open.
    pub fn blk_lsp_document_find(lsp: *const blk_lsp, address: blk_piece) -> u32;
}
/// Each cell is a document as the ones above, with its number, for all that is asked about it and
/// for `blk_lsp_document_changed`. What a server gets is what it wants: some notebooks, and in them
/// the cells of some languages. One that knows nothing of notebooks gets each cell as a document.
/// To read, as `markdown`.
pub const BLK_LSP_CELL_TEXT: u32 = 1;
pub const BLK_LSP_CELL_CODE: u32 = 2;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_lsp_cell {
    pub document: *mut blk_document,
    /// Of its own, as `cell:/a/b.ipynb#1`.
    pub address: blk_piece,
    pub language: blk_piece,
    /// BLK_LSP_CELL_...
    pub kind: u32,
    /// It is written here.
    pub number: u32,
}
plain!(blk_lsp_cell);
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_lsp_notebook {
    /// sizeof(blk_lsp_notebook)
    pub size: u32,
    pub cells_count: u32,
    pub cells: *mut blk_lsp_cell,
    pub address: blk_piece,
    /// As `jupyter-notebook`.
    pub r#type: blk_piece,
}
sized!(blk_lsp_notebook);
extern "C" {
    /// `*notebook_number` is never used again. BLK_INVALID if one of the addresses is open, and
    /// BLK_LIMIT_REACHED if there are too many. Then nothing changed.
    pub fn blk_lsp_notebook_open(lsp: *mut blk_lsp, notebook: *const blk_lsp_notebook, notebook_number: *mut u32) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_lsp_cells_change {
    /// sizeof(blk_lsp_cells_change)
    pub size: u32,
    pub notebook: u32,
    /// The place of the first cell that goes, or where the new ones come.
    pub first: u32,
    /// How many go. Their numbers are of no use any more.
    pub removed: u32,
    pub cells: *mut blk_lsp_cell,
    pub cells_count: u32,
    pub reserved: u32,
}
sized!(blk_lsp_cells_change);
extern "C" {
    /// Some cells go, and others come in their place. A cell that moves goes in one call and comes in
    /// another, whatever the server does meanwhile. As `blk_lsp_notebook_open`. If there is no room to
    /// say it, the notebook is opened again once there is, and until then nobody asks about its cells.
    /// Until the server is told that a cell went, no other notebook may have it: BLK_LIMIT_REACHED.
    pub fn blk_lsp_notebook_changed(lsp: *mut blk_lsp, change: *const blk_lsp_cells_change) -> blk_result;
}
extern "C" {
    /// After the app wrote the file.
    pub fn blk_lsp_notebook_saved(lsp: *mut blk_lsp, notebook: u32) -> blk_result;
}
extern "C" {
    /// With all of its cells. `blk_lsp_document_close` takes one of them out.
    pub fn blk_lsp_notebook_close(lsp: *mut blk_lsp, notebook: u32);
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_lsp_question {
    /// sizeof(blk_lsp_question)
    pub size: u32,
    /// BLK_LSP_TEXT_DOCUMENT_HOVER and the others.
    pub method: u32,
    /// For the methods of a document.
    pub document: u32,
    /// For the ones that format. Zero is 4.
    pub tab_size: u32,
    /// Bytes of the text: the place, or where the range starts.
    pub start: u64,
    pub end: u64,
    /// For `selectionRange` and `rangesFormatting`, which have several.
    pub ranges: *const blk_range,
    pub ranges_count: u32,
    /// For the ones that format.
    pub uses_tabs: u32,
    /// The new name of `rename`, what `workspace/symbol` looks for, the letter of
    /// `onTypeFormatting`, or the `resultId` of the last answer.
    pub text: blk_piece,
    /// More keys with their values, as `"context":{"triggerKind":1}`. Without it, what a method
    /// cannot be without has its usual value. If there is none it is BLK_INVALID: the `color` of
    /// `colorPresentation`, the `context` of `inlineValue`, and what a method without a document is
    /// about, as the `command` of `executeCommand`.
    pub json: blk_piece,
    /// Of the app. It comes back with the answer.
    pub tag: u64,
}
sized!(blk_lsp_question);
extern "C" {
    /// Asks, with the places as the server counts them. `request` is NULL for a method without an
    /// answer. As `blk_lsp_ask`, and BLK_LIMIT_REACHED too if the server does not have the text of now:
    /// it has it once more is sent. One that does not want to be told of the texts reads the files, and
    /// is asked. BLK_UNSUPPORTED too for a cell that the server does not want, and for a text that is
    /// longer than `out_bytes_max`, which it will not have.
    pub fn blk_lsp_question_ask(lsp: *mut blk_lsp, question: *const blk_lsp_question, request: *mut u32) -> blk_result;
}
extern "C" {
    /// Asks with parameters that the app wrote. `params` is JSON and is not looked at, and it may be
    /// empty. `*request` is a number that is never used again. BLK_UNSUPPORTED if the server does not
    /// have the method, BLK_BUSY if it is not ready, and BLK_LIMIT_REACHED if too many wait. After
    /// 2,147,483,647 requests, with the ones of the server, it is always BLK_LIMIT_REACHED: the app
    /// makes another client.
    pub fn blk_lsp_ask(lsp: *mut blk_lsp, method: u32, params: blk_piece, tag: u64, request: *mut u32) -> blk_result;
}
extern "C" {
    /// The same with one that has no answer.
    pub fn blk_lsp_tell(lsp: *mut blk_lsp, method: u32, params: blk_piece) -> blk_result;
}
extern "C" {
    /// The same two for what a server has of its own, by its name, as `textDocument/switchSourceHeader`
    /// of clangd. Nobody looks at whether the server has it: one that does not have what is asked
    /// answers BLK_LSP_FAILED with BLK_LSP_CODE_NO_METHOD. The places of `params` are as the server
    /// counts them (`blk_lsp_encoding`). BLK_INVALID for a method of the protocol, which has a number.
    pub fn blk_lsp_ask_named(lsp: *mut blk_lsp, name: blk_piece, params: blk_piece, tag: u64, request: *mut u32) -> blk_result;
}
extern "C" {
    pub fn blk_lsp_tell_named(lsp: *mut blk_lsp, name: blk_piece, params: blk_piece) -> blk_result;
}
extern "C" {
    /// No event of it will come. BLK_NOTHING_TO_DO if it does not wait.
    pub fn blk_lsp_cancel(lsp: *mut blk_lsp, request: u32) -> blk_result;
}
extern "C" {
    /// Answers a BLK_LSP_ASKED. `result` is JSON, or the message if `code` is not zero. **The app looks
    /// at what this says**: with BLK_LIMIT_REACHED it does not fit in `out_bytes_max` with what waits to
    /// be sent, and the server still waits for it, so the app keeps it and gives it again after
    /// `blk_lsp_sent`. BLK_NOTHING_TO_DO if nobody waits for it any more.
    pub fn blk_lsp_reply(lsp: *mut blk_lsp, request: u32, code: i32, result: blk_piece) -> blk_result;
}
/// What a message has, for what no other function reads. BLK_LSP_NONE has nothing inside, so several
/// of these can be joined.
pub const BLK_LSP_KIND_NULL: u32 = 0;
pub const BLK_LSP_KIND_FALSE: u32 = 1;
pub const BLK_LSP_KIND_TRUE: u32 = 2;
pub const BLK_LSP_KIND_NUMBER: u32 = 3;
pub const BLK_LSP_KIND_TEXT: u32 = 4;
pub const BLK_LSP_KIND_LIST: u32 = 5;
pub const BLK_LSP_KIND_OBJECT: u32 = 6;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_lsp_value {
    /// sizeof(blk_lsp_value)
    pub size: u32,
    /// BLK_LSP_KIND_...
    pub kind: u32,
    /// Of a list, its items. Of an object, its keys.
    pub count: u32,
    /// The first item. In an object, the first key: its value is the `next` of it.
    pub first: u32,
    /// What is after it and after all that it has inside.
    pub next: u32,
    pub reserved: u32,
    /// Of a text without its quotes, or of a number.
    pub text: blk_piece,
}
sized!(blk_lsp_value);
extern "C" {
    /// BLK_INVALID if the last event has no such value.
    pub fn blk_lsp_value_get(lsp: *const blk_lsp, value: u32, what: *mut blk_lsp_value) -> blk_result;
}
extern "C" {
    /// The value as JSON, to keep it, or to give it back to the server as `completionItem/resolve`
    /// wants. BLK_LIMIT_REACHED if it does not fit: then `*json_bytes` is how many bytes it needs, and
    /// what is in `json` is of no use.
    pub fn blk_lsp_value_json(lsp: *const blk_lsp, value: u32, json: *mut u8, json_max: u32, json_bytes: *mut u32) -> blk_result;
}
extern "C" {
    /// The value of a key, or BLK_LSP_NONE.
    pub fn blk_lsp_value_of(lsp: *const blk_lsp, value: u32, key: *const c_char) -> u32;
}
extern "C" {
    /// A whole number. BLK_INVALID if it is another thing.
    pub fn blk_lsp_value_integer(lsp: *const blk_lsp, value: u32, number: *mut i64) -> blk_result;
}
/// A value of the last event, to read it as what the core takes.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_lsp_answer {
    pub lsp: *const blk_lsp,
    /// The one that the server had: the one of now, unless the event `is_old`. NULL is enough for
    /// the functions that say nothing of places.
    pub text: *const blk_text,
    /// Where the suggestions without a range go: the one that was asked.
    pub place: u64,
    pub value: u32,
    /// Zero.
    pub reserved: u32,
}
plain!(blk_lsp_answer);
/// Something with a range: a highlight, a link, a lens, a colour, a hint, a problem, or the ranges
/// of linked editing alone.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_lsp_item {
    pub start: u64,
    /// The same one for something with a place.
    pub end: u64,
    /// All of it, for what else it says.
    pub value: u32,
    /// Its `kind`, or zero.
    pub kind: u32,
}
plain!(blk_lsp_item);
extern "C" {
    pub fn blk_lsp_items_get(from: *const blk_lsp_answer, items: *mut blk_lsp_item, items_max: u32, count: *mut u32) -> blk_result;
}
extern "C" {
    /// One of the lists of `selectionRange`: the ranges around a cursor, from the smallest one.
    pub fn blk_lsp_around_get(from: *const blk_lsp_answer, ranges: *mut blk_range, ranges_max: u32, count: *mut u32) -> blk_result;
}
extern "C" {
    /// The edits of a text, in the order that a command wants. BLK_INVALID if two of them are over the
    /// same text or if one makes no sense, and then a server has a mistake: the others alone would leave
    /// half of what it wants. One with a `snippet` and no `newText` is so: this client does not say that
    /// it knows them. BLK_LIMIT_REACHED if there are more than `edits_max`: `*count` says how many.
    pub fn blk_lsp_edits_get(from: *const blk_lsp_answer, edits: *mut blk_edit, edits_max: u32, count: *mut u32) -> blk_result;
}
pub const BLK_LSP_FILE_EDITED: u32 = 0;
pub const BLK_LSP_FILE_CREATED: u32 = 1;
pub const BLK_LSP_FILE_RENAMED: u32 = 2;
pub const BLK_LSP_FILE_DELETED: u32 = 3;
pub const BLK_LSP_FILE_OVERWRITES: u32 = 1;
/// `ignoreIfExists`, or `ignoreIfNotExists`.
pub const BLK_LSP_FILE_MAY_BE_THERE: u32 = 2;
/// `recursive`
pub const BLK_LSP_FILE_WITH_ALL: u32 = 4;
/// What a `WorkspaceEdit` does to one file.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_lsp_file_edit {
    pub address: blk_piece,
    /// Of one that is renamed.
    pub address_new: blk_piece,
    /// BLK_LSP_FILE_...
    pub kind: u32,
    pub flags: u32,
    /// The number of the one in `address`, or zero if it is not open.
    pub document: u32,
    /// 1 if the edits are of another version of it, so they are of no use. If the server does not
    /// say which one, it is the one that it had when it was asked. In what comes without being
    /// asked, as `workspace/applyEdit`, nobody knows, and it is 0.
    pub is_old: u32,
    /// The value for `blk_lsp_edits_get`.
    pub edits: u32,
    pub reserved: u32,
}
plain!(blk_lsp_file_edit);
extern "C" {
    /// In the order to do them. BLK_INVALID if one has no address or no edits: half of what a server
    /// wants to do is worse than nothing.
    pub fn blk_lsp_files_get(from: *const blk_lsp_answer, files: *mut blk_lsp_file_edit, files_max: u32, count: *mut u32) -> blk_result;
}
extern "C" {
    /// Definitions, references, symbols of the workspace, and the symbols and calls of a hierarchy. The
    /// columns are the ones of the server. `id` is the value of each one.
    pub fn blk_lsp_references_get(from: *const blk_lsp_answer, references: *mut blk_reference, references_max: u32, count: *mut u32) -> blk_result;
}
extern "C" {
    /// The symbols of a document, for `blk_symbols_mark` and `blk_sticky`. `values` has the value of
    /// each one, with its name and its kind. BLK_INVALID if one has no range: the ones inside of it
    /// would hang from another one.
    pub fn blk_lsp_symbols_get(from: *const blk_lsp_answer, symbols: *mut blk_symbol, values: *mut u32, symbols_max: u32, count: *mut u32) -> blk_result;
}
extern "C" {
    /// For `blk_folds_give`.
    pub fn blk_lsp_folds_get(from: *const blk_lsp_answer, folds: *mut blk_fold_given, folds_max: u32, count: *mut u32) -> blk_result;
}
extern "C" {
    /// The `data` of semantic tokens, for `blk_server_tokens`. BLK_INVALID if one is no such number.
    pub fn blk_lsp_numbers_get(from: *const blk_lsp_answer, numbers: *mut u32, numbers_max: u32, count: *mut u32) -> blk_result;
}
extern "C" {
    /// The `edits` of semantic tokens, in order, for `blk_server_change`. Their numbers go to `numbers`.
    /// With BLK_LIMIT_REACHED and room for all the edits, it is the numbers that do not fit: the `count`
    /// of all the edits together is the room that they need. BLK_INVALID if one has no place, or if one
    /// of its numbers is no such number.
    pub fn blk_lsp_token_edits_get(from: *const blk_lsp_answer, edits: *mut blk_server_edit, edits_max: u32, count: *mut u32, numbers: *mut u32, numbers_max: u32) -> blk_result;
}
extern "C" {
    /// The proposals of `completion`, for a list of `blk_completion_answer_give`. `id` is the value of
    /// each one: an app that wants more of them later keeps their JSON, which goes as it is to
    /// `completionItem/resolve`. The letters that accept one are the `commitCharacters` of its value.
    pub fn blk_lsp_proposals_get(from: *const blk_lsp_answer, proposals: *mut blk_proposal, proposals_max: u32, count: *mut u32, is_incomplete: *mut u32) -> blk_result;
}
extern "C" {
    /// The suggestions of `inlineCompletion`, for `blk_suggestions_set`. `id` is the value. In the text
    /// of each one a `\r\n` or a `\r` is a `\n`, and from then on in that value too.
    pub fn blk_lsp_suggestions_get(from: *const blk_lsp_answer, suggestions: *mut blk_suggestion, suggestions_max: u32, count: *mut u32) -> blk_result;
}
extern "C" {
    /// The `diagnostics`, for `blk_problems_sort`: an error is 4 and an advice is 1. `id` is the value.
    pub fn blk_lsp_problems_get(from: *const blk_lsp_answer, file: u32, problems: *mut blk_problem, problems_max: u32, count: *mut u32) -> blk_result;
}
extern "C" {
    /// The answer of `codeAction`, for `blk_actions_choose`. `id` is the value.
    pub fn blk_lsp_actions_get(from: *const blk_lsp_answer, actions: *mut blk_action, actions_max: u32, count: *mut u32) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_lsp_signatures {
    /// sizeof(blk_lsp_signatures)
    pub size: u32,
    /// Zero if there are none, and then the others are BLK_LSP_NONE.
    pub count: u32,
    /// Which one is to be seen.
    pub active: u32,
    /// Its value.
    pub signature: u32,
    /// The value of the parameter to be seen, or BLK_LSP_NONE.
    pub parameter: u32,
    pub reserved: u32,
}
sized!(blk_lsp_signatures);
extern "C" {
    pub fn blk_lsp_signatures_get(from: *const blk_lsp_answer, signatures: *mut blk_lsp_signatures) -> blk_result;
}
extern "C" {
    /// What a person reads, as the `contents` of `hover` or the `documentation` of a proposal, which the
    /// protocol writes in five ways: here it is one text, in Markdown if `*is_markdown`. A string alone
    /// is Markdown in the `contents` of `hover`, and a text as it is anywhere else.
    /// BLK_LIMIT_REACHED if it does not fit: then `*words_bytes` is how many bytes it needs, and what is
    /// in `words` is of no use.
    pub fn blk_lsp_words_get(from: *const blk_lsp_answer, words: *mut u8, words_max: u32, words_bytes: *mut u32, is_markdown: *mut u32) -> blk_result;
}
extern "C" {
    /// 1 if a file is what a `GlobPattern` says, as the ones that a server gives with
    /// `workspace/didChangeWatchedFiles` and with the operations of files. 0 if it is not, or if the
    /// value is no pattern.
    pub fn blk_lsp_pattern_has(from: *const blk_lsp_answer, address: blk_piece) -> u32;
}
extern "C" {
    /// How well a `DocumentSelector` goes with a document, as Monaco counts it: 10 if it says its
    /// language, its scheme or its pattern, 5 if it takes any, and 0 if it is not for it. A server
    /// registers each method with one, or with null, which is every document of that server: the app
    /// looks at that before (BLK_LSP_KIND_NULL), because here it is no selector, and it is 0.
    pub fn blk_lsp_selector_score(from: *const blk_lsp_answer, address: blk_piece, language: blk_piece) -> u32;
}
extern "C" {
    /// The same for a cell of a notebook, which some selectors name.
    pub fn blk_lsp_selector_score_cell(from: *const blk_lsp_answer, address: blk_piece, language: blk_piece, notebook: blk_piece, r#type: blk_piece) -> u32;
}
/// The ones of version 3.18. A method keeps its number for ever, and a new one comes after the last.
/// oracle/lsp.mjs writes this list.
/// clang-format off
/// methods: start
/// $/cancelRequest
pub const BLK_LSP_CANCEL_REQUEST: u32 = 0;
/// $/logTrace
pub const BLK_LSP_LOG_TRACE: u32 = 1;
/// $/progress
pub const BLK_LSP_PROGRESS: u32 = 2;
/// $/setTrace
pub const BLK_LSP_SET_TRACE: u32 = 3;
/// callHierarchy/incomingCalls
pub const BLK_LSP_CALL_HIERARCHY_INCOMING_CALLS: u32 = 4;
/// callHierarchy/outgoingCalls
pub const BLK_LSP_CALL_HIERARCHY_OUTGOING_CALLS: u32 = 5;
/// client/registerCapability
pub const BLK_LSP_CLIENT_REGISTER_CAPABILITY: u32 = 6;
/// client/unregisterCapability
pub const BLK_LSP_CLIENT_UNREGISTER_CAPABILITY: u32 = 7;
/// codeAction/resolve
pub const BLK_LSP_CODE_ACTION_RESOLVE: u32 = 8;
/// codeLens/resolve
pub const BLK_LSP_CODE_LENS_RESOLVE: u32 = 9;
/// completionItem/resolve
pub const BLK_LSP_COMPLETION_ITEM_RESOLVE: u32 = 10;
/// documentLink/resolve
pub const BLK_LSP_DOCUMENT_LINK_RESOLVE: u32 = 11;
/// exit
pub const BLK_LSP_EXIT: u32 = 12;
/// initialize
pub const BLK_LSP_INITIALIZE: u32 = 13;
/// initialized
pub const BLK_LSP_INITIALIZED: u32 = 14;
/// inlayHint/resolve
pub const BLK_LSP_INLAY_HINT_RESOLVE: u32 = 15;
/// notebookDocument/didChange
pub const BLK_LSP_NOTEBOOK_DOCUMENT_DID_CHANGE: u32 = 16;
/// notebookDocument/didClose
pub const BLK_LSP_NOTEBOOK_DOCUMENT_DID_CLOSE: u32 = 17;
/// notebookDocument/didOpen
pub const BLK_LSP_NOTEBOOK_DOCUMENT_DID_OPEN: u32 = 18;
/// notebookDocument/didSave
pub const BLK_LSP_NOTEBOOK_DOCUMENT_DID_SAVE: u32 = 19;
/// shutdown
pub const BLK_LSP_SHUTDOWN: u32 = 20;
/// telemetry/event
pub const BLK_LSP_TELEMETRY_EVENT: u32 = 21;
/// textDocument/codeAction
pub const BLK_LSP_TEXT_DOCUMENT_CODE_ACTION: u32 = 22;
/// textDocument/codeLens
pub const BLK_LSP_TEXT_DOCUMENT_CODE_LENS: u32 = 23;
/// textDocument/colorPresentation
pub const BLK_LSP_TEXT_DOCUMENT_COLOR_PRESENTATION: u32 = 24;
/// textDocument/completion
pub const BLK_LSP_TEXT_DOCUMENT_COMPLETION: u32 = 25;
/// textDocument/declaration
pub const BLK_LSP_TEXT_DOCUMENT_DECLARATION: u32 = 26;
/// textDocument/definition
pub const BLK_LSP_TEXT_DOCUMENT_DEFINITION: u32 = 27;
/// textDocument/diagnostic
pub const BLK_LSP_TEXT_DOCUMENT_DIAGNOSTIC: u32 = 28;
/// textDocument/didChange
pub const BLK_LSP_TEXT_DOCUMENT_DID_CHANGE: u32 = 29;
/// textDocument/didClose
pub const BLK_LSP_TEXT_DOCUMENT_DID_CLOSE: u32 = 30;
/// textDocument/didOpen
pub const BLK_LSP_TEXT_DOCUMENT_DID_OPEN: u32 = 31;
/// textDocument/didSave
pub const BLK_LSP_TEXT_DOCUMENT_DID_SAVE: u32 = 32;
/// textDocument/documentColor
pub const BLK_LSP_TEXT_DOCUMENT_DOCUMENT_COLOR: u32 = 33;
/// textDocument/documentHighlight
pub const BLK_LSP_TEXT_DOCUMENT_DOCUMENT_HIGHLIGHT: u32 = 34;
/// textDocument/documentLink
pub const BLK_LSP_TEXT_DOCUMENT_DOCUMENT_LINK: u32 = 35;
/// textDocument/documentSymbol
pub const BLK_LSP_TEXT_DOCUMENT_DOCUMENT_SYMBOL: u32 = 36;
/// textDocument/foldingRange
pub const BLK_LSP_TEXT_DOCUMENT_FOLDING_RANGE: u32 = 37;
/// textDocument/formatting
pub const BLK_LSP_TEXT_DOCUMENT_FORMATTING: u32 = 38;
/// textDocument/hover
pub const BLK_LSP_TEXT_DOCUMENT_HOVER: u32 = 39;
/// textDocument/implementation
pub const BLK_LSP_TEXT_DOCUMENT_IMPLEMENTATION: u32 = 40;
/// textDocument/inlayHint
pub const BLK_LSP_TEXT_DOCUMENT_INLAY_HINT: u32 = 41;
/// textDocument/inlineCompletion
pub const BLK_LSP_TEXT_DOCUMENT_INLINE_COMPLETION: u32 = 42;
/// textDocument/inlineValue
pub const BLK_LSP_TEXT_DOCUMENT_INLINE_VALUE: u32 = 43;
/// textDocument/linkedEditingRange
pub const BLK_LSP_TEXT_DOCUMENT_LINKED_EDITING_RANGE: u32 = 44;
/// textDocument/moniker
pub const BLK_LSP_TEXT_DOCUMENT_MONIKER: u32 = 45;
/// textDocument/onTypeFormatting
pub const BLK_LSP_TEXT_DOCUMENT_ON_TYPE_FORMATTING: u32 = 46;
/// textDocument/prepareCallHierarchy
pub const BLK_LSP_TEXT_DOCUMENT_PREPARE_CALL_HIERARCHY: u32 = 47;
/// textDocument/prepareRename
pub const BLK_LSP_TEXT_DOCUMENT_PREPARE_RENAME: u32 = 48;
/// textDocument/prepareTypeHierarchy
pub const BLK_LSP_TEXT_DOCUMENT_PREPARE_TYPE_HIERARCHY: u32 = 49;
/// textDocument/publishDiagnostics
pub const BLK_LSP_TEXT_DOCUMENT_PUBLISH_DIAGNOSTICS: u32 = 50;
/// textDocument/rangeFormatting
pub const BLK_LSP_TEXT_DOCUMENT_RANGE_FORMATTING: u32 = 51;
/// textDocument/rangesFormatting
pub const BLK_LSP_TEXT_DOCUMENT_RANGES_FORMATTING: u32 = 52;
/// textDocument/references
pub const BLK_LSP_TEXT_DOCUMENT_REFERENCES: u32 = 53;
/// textDocument/rename
pub const BLK_LSP_TEXT_DOCUMENT_RENAME: u32 = 54;
/// textDocument/selectionRange
pub const BLK_LSP_TEXT_DOCUMENT_SELECTION_RANGE: u32 = 55;
/// textDocument/semanticTokens/full
pub const BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL: u32 = 56;
pub const BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL_DELTA: u32 = 57;
/// textDocument/semanticTokens/range
pub const BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_RANGE: u32 = 58;
/// textDocument/signatureHelp
pub const BLK_LSP_TEXT_DOCUMENT_SIGNATURE_HELP: u32 = 59;
/// textDocument/typeDefinition
pub const BLK_LSP_TEXT_DOCUMENT_TYPE_DEFINITION: u32 = 60;
/// textDocument/willSave
pub const BLK_LSP_TEXT_DOCUMENT_WILL_SAVE: u32 = 61;
/// textDocument/willSaveWaitUntil
pub const BLK_LSP_TEXT_DOCUMENT_WILL_SAVE_WAIT_UNTIL: u32 = 62;
/// typeHierarchy/subtypes
pub const BLK_LSP_TYPE_HIERARCHY_SUBTYPES: u32 = 63;
/// typeHierarchy/supertypes
pub const BLK_LSP_TYPE_HIERARCHY_SUPERTYPES: u32 = 64;
/// window/logMessage
pub const BLK_LSP_WINDOW_LOG_MESSAGE: u32 = 65;
/// window/showDocument
pub const BLK_LSP_WINDOW_SHOW_DOCUMENT: u32 = 66;
/// window/showMessage
pub const BLK_LSP_WINDOW_SHOW_MESSAGE: u32 = 67;
/// window/showMessageRequest
pub const BLK_LSP_WINDOW_SHOW_MESSAGE_REQUEST: u32 = 68;
/// window/workDoneProgress/cancel
pub const BLK_LSP_WINDOW_WORK_DONE_PROGRESS_CANCEL: u32 = 69;
/// window/workDoneProgress/create
pub const BLK_LSP_WINDOW_WORK_DONE_PROGRESS_CREATE: u32 = 70;
/// workspace/applyEdit
pub const BLK_LSP_WORKSPACE_APPLY_EDIT: u32 = 71;
/// workspace/codeLens/refresh
pub const BLK_LSP_WORKSPACE_CODE_LENS_REFRESH: u32 = 72;
/// workspace/configuration
pub const BLK_LSP_WORKSPACE_CONFIGURATION: u32 = 73;
/// workspace/diagnostic
pub const BLK_LSP_WORKSPACE_DIAGNOSTIC: u32 = 74;
/// workspace/diagnostic/refresh
pub const BLK_LSP_WORKSPACE_DIAGNOSTIC_REFRESH: u32 = 75;
/// workspace/didChangeConfiguration
pub const BLK_LSP_WORKSPACE_DID_CHANGE_CONFIGURATION: u32 = 76;
/// workspace/didChangeWatchedFiles
pub const BLK_LSP_WORKSPACE_DID_CHANGE_WATCHED_FILES: u32 = 77;
/// workspace/didChangeWorkspaceFolders
pub const BLK_LSP_WORKSPACE_DID_CHANGE_WORKSPACE_FOLDERS: u32 = 78;
/// workspace/didCreateFiles
pub const BLK_LSP_WORKSPACE_DID_CREATE_FILES: u32 = 79;
/// workspace/didDeleteFiles
pub const BLK_LSP_WORKSPACE_DID_DELETE_FILES: u32 = 80;
/// workspace/didRenameFiles
pub const BLK_LSP_WORKSPACE_DID_RENAME_FILES: u32 = 81;
/// workspace/executeCommand
pub const BLK_LSP_WORKSPACE_EXECUTE_COMMAND: u32 = 82;
/// workspace/foldingRange/refresh
pub const BLK_LSP_WORKSPACE_FOLDING_RANGE_REFRESH: u32 = 83;
/// workspace/inlayHint/refresh
pub const BLK_LSP_WORKSPACE_INLAY_HINT_REFRESH: u32 = 84;
/// workspace/inlineValue/refresh
pub const BLK_LSP_WORKSPACE_INLINE_VALUE_REFRESH: u32 = 85;
/// workspace/semanticTokens/refresh
pub const BLK_LSP_WORKSPACE_SEMANTIC_TOKENS_REFRESH: u32 = 86;
/// workspace/symbol
pub const BLK_LSP_WORKSPACE_SYMBOL: u32 = 87;
/// workspace/textDocumentContent
pub const BLK_LSP_WORKSPACE_TEXT_DOCUMENT_CONTENT: u32 = 88;
/// workspace/textDocumentContent/refresh
pub const BLK_LSP_WORKSPACE_TEXT_DOCUMENT_CONTENT_REFRESH: u32 = 89;
/// workspace/willCreateFiles
pub const BLK_LSP_WORKSPACE_WILL_CREATE_FILES: u32 = 90;
/// workspace/willDeleteFiles
pub const BLK_LSP_WORKSPACE_WILL_DELETE_FILES: u32 = 91;
/// workspace/willRenameFiles
pub const BLK_LSP_WORKSPACE_WILL_RENAME_FILES: u32 = 92;
/// workspace/workspaceFolders
pub const BLK_LSP_WORKSPACE_WORKSPACE_FOLDERS: u32 = 93;
/// workspaceSymbol/resolve
pub const BLK_LSP_WORKSPACE_SYMBOL_RESOLVE: u32 = 94;

/// The size of each struct and the place of each field, for the tests.
#[doc(hidden)]
pub const LAYOUT: &[Layout] = &[
    ("blk_lsp_options", size_of::<blk_lsp_options>(), &[
        ("size", offset_of!(blk_lsp_options, size)),
        ("message_bytes_max", offset_of!(blk_lsp_options, message_bytes_max)),
        ("values_max", offset_of!(blk_lsp_options, values_max)),
        ("out_bytes_max", offset_of!(blk_lsp_options, out_bytes_max)),
        ("requests_max", offset_of!(blk_lsp_options, requests_max)),
        ("registrations_max", offset_of!(blk_lsp_options, registrations_max)),
        ("documents_max", offset_of!(blk_lsp_options, documents_max)),
        ("notebooks_max", offset_of!(blk_lsp_options, notebooks_max)),
        ("allocator", offset_of!(blk_lsp_options, allocator)),
        ("flags", offset_of!(blk_lsp_options, flags)),
        ("reserved", offset_of!(blk_lsp_options, reserved)),
    ]),
    ("blk_lsp_event", size_of::<blk_lsp_event>(), &[
        ("size", offset_of!(blk_lsp_event, size)),
        ("kind", offset_of!(blk_lsp_event, kind)),
        ("method", offset_of!(blk_lsp_event, method)),
        ("request", offset_of!(blk_lsp_event, request)),
        ("tag", offset_of!(blk_lsp_event, tag)),
        ("value", offset_of!(blk_lsp_event, value)),
        ("code", offset_of!(blk_lsp_event, code)),
        ("document", offset_of!(blk_lsp_event, document)),
        ("version", offset_of!(blk_lsp_event, version)),
        ("is_old", offset_of!(blk_lsp_event, is_old)),
        ("is_own_code", offset_of!(blk_lsp_event, is_own_code)),
        ("message", offset_of!(blk_lsp_event, message)),
    ]),
    ("blk_lsp_start", size_of::<blk_lsp_start>(), &[
        ("size", offset_of!(blk_lsp_start, size)),
        ("flags", offset_of!(blk_lsp_start, flags)),
        ("process", offset_of!(blk_lsp_start, process)),
        ("name", offset_of!(blk_lsp_start, name)),
        ("version", offset_of!(blk_lsp_start, version)),
        ("folder", offset_of!(blk_lsp_start, folder)),
        ("folder_name", offset_of!(blk_lsp_start, folder_name)),
        ("options_json", offset_of!(blk_lsp_start, options_json)),
        ("locale", offset_of!(blk_lsp_start, locale)),
        ("experimental_json", offset_of!(blk_lsp_start, experimental_json)),
    ]),
    ("blk_lsp_cell", size_of::<blk_lsp_cell>(), &[
        ("document", offset_of!(blk_lsp_cell, document)),
        ("address", offset_of!(blk_lsp_cell, address)),
        ("language", offset_of!(blk_lsp_cell, language)),
        ("kind", offset_of!(blk_lsp_cell, kind)),
        ("number", offset_of!(blk_lsp_cell, number)),
    ]),
    ("blk_lsp_notebook", size_of::<blk_lsp_notebook>(), &[
        ("size", offset_of!(blk_lsp_notebook, size)),
        ("cells_count", offset_of!(blk_lsp_notebook, cells_count)),
        ("cells", offset_of!(blk_lsp_notebook, cells)),
        ("address", offset_of!(blk_lsp_notebook, address)),
        ("type", offset_of!(blk_lsp_notebook, r#type)),
    ]),
    ("blk_lsp_cells_change", size_of::<blk_lsp_cells_change>(), &[
        ("size", offset_of!(blk_lsp_cells_change, size)),
        ("notebook", offset_of!(blk_lsp_cells_change, notebook)),
        ("first", offset_of!(blk_lsp_cells_change, first)),
        ("removed", offset_of!(blk_lsp_cells_change, removed)),
        ("cells", offset_of!(blk_lsp_cells_change, cells)),
        ("cells_count", offset_of!(blk_lsp_cells_change, cells_count)),
        ("reserved", offset_of!(blk_lsp_cells_change, reserved)),
    ]),
    ("blk_lsp_question", size_of::<blk_lsp_question>(), &[
        ("size", offset_of!(blk_lsp_question, size)),
        ("method", offset_of!(blk_lsp_question, method)),
        ("document", offset_of!(blk_lsp_question, document)),
        ("tab_size", offset_of!(blk_lsp_question, tab_size)),
        ("start", offset_of!(blk_lsp_question, start)),
        ("end", offset_of!(blk_lsp_question, end)),
        ("ranges", offset_of!(blk_lsp_question, ranges)),
        ("ranges_count", offset_of!(blk_lsp_question, ranges_count)),
        ("uses_tabs", offset_of!(blk_lsp_question, uses_tabs)),
        ("text", offset_of!(blk_lsp_question, text)),
        ("json", offset_of!(blk_lsp_question, json)),
        ("tag", offset_of!(blk_lsp_question, tag)),
    ]),
    ("blk_lsp_value", size_of::<blk_lsp_value>(), &[
        ("size", offset_of!(blk_lsp_value, size)),
        ("kind", offset_of!(blk_lsp_value, kind)),
        ("count", offset_of!(blk_lsp_value, count)),
        ("first", offset_of!(blk_lsp_value, first)),
        ("next", offset_of!(blk_lsp_value, next)),
        ("reserved", offset_of!(blk_lsp_value, reserved)),
        ("text", offset_of!(blk_lsp_value, text)),
    ]),
    ("blk_lsp_answer", size_of::<blk_lsp_answer>(), &[
        ("lsp", offset_of!(blk_lsp_answer, lsp)),
        ("text", offset_of!(blk_lsp_answer, text)),
        ("place", offset_of!(blk_lsp_answer, place)),
        ("value", offset_of!(blk_lsp_answer, value)),
        ("reserved", offset_of!(blk_lsp_answer, reserved)),
    ]),
    ("blk_lsp_item", size_of::<blk_lsp_item>(), &[
        ("start", offset_of!(blk_lsp_item, start)),
        ("end", offset_of!(blk_lsp_item, end)),
        ("value", offset_of!(blk_lsp_item, value)),
        ("kind", offset_of!(blk_lsp_item, kind)),
    ]),
    ("blk_lsp_file_edit", size_of::<blk_lsp_file_edit>(), &[
        ("address", offset_of!(blk_lsp_file_edit, address)),
        ("address_new", offset_of!(blk_lsp_file_edit, address_new)),
        ("kind", offset_of!(blk_lsp_file_edit, kind)),
        ("flags", offset_of!(blk_lsp_file_edit, flags)),
        ("document", offset_of!(blk_lsp_file_edit, document)),
        ("is_old", offset_of!(blk_lsp_file_edit, is_old)),
        ("edits", offset_of!(blk_lsp_file_edit, edits)),
        ("reserved", offset_of!(blk_lsp_file_edit, reserved)),
    ]),
    ("blk_lsp_signatures", size_of::<blk_lsp_signatures>(), &[
        ("size", offset_of!(blk_lsp_signatures, size)),
        ("count", offset_of!(blk_lsp_signatures, count)),
        ("active", offset_of!(blk_lsp_signatures, active)),
        ("signature", offset_of!(blk_lsp_signatures, signature)),
        ("parameter", offset_of!(blk_lsp_signatures, parameter)),
        ("reserved", offset_of!(blk_lsp_signatures, reserved)),
    ]),
];

/// Each number of the header, for the tests.
#[doc(hidden)]
pub const NUMBERS: &[(&str, i64)] = &[
    ("BLK_LSP_GIVES_NAMED", BLK_LSP_GIVES_NAMED as i64),
    ("BLK_LSP_MORE", BLK_LSP_MORE as i64),
    ("BLK_LSP_READY", BLK_LSP_READY as i64),
    ("BLK_LSP_ANSWERED", BLK_LSP_ANSWERED as i64),
    ("BLK_LSP_FAILED", BLK_LSP_FAILED as i64),
    ("BLK_LSP_ASKED", BLK_LSP_ASKED as i64),
    ("BLK_LSP_TOLD", BLK_LSP_TOLD as i64),
    ("BLK_LSP_SKIPPED", BLK_LSP_SKIPPED as i64),
    ("BLK_LSP_STOPPED", BLK_LSP_STOPPED as i64),
    ("BLK_LSP_LOST", BLK_LSP_LOST as i64),
    ("BLK_LSP_CODE_LOST", BLK_LSP_CODE_LOST as i64),
    ("BLK_LSP_CODE_TOO_LONG", BLK_LSP_CODE_TOO_LONG as i64),
    ("BLK_LSP_CODE_BROKEN", BLK_LSP_CODE_BROKEN as i64),
    ("BLK_LSP_CODE_NO_METHOD", BLK_LSP_CODE_NO_METHOD as i64),
    ("BLK_LSP_CODE_INTERNAL", BLK_LSP_CODE_INTERNAL as i64),
    ("BLK_LSP_CODE_CONTENT_CHANGED", BLK_LSP_CODE_CONTENT_CHANGED as i64),
    ("BLK_LSP_CODE_CANCELLED", BLK_LSP_CODE_CANCELLED as i64),
    ("BLK_LSP_CODE_FAILED", BLK_LSP_CODE_FAILED as i64),
    ("BLK_LSP_NONE", BLK_LSP_NONE as i64),
    ("BLK_LSP_ASKS_PROBLEMS", BLK_LSP_ASKS_PROBLEMS as i64),
    ("BLK_LSP_CELL_TEXT", BLK_LSP_CELL_TEXT as i64),
    ("BLK_LSP_CELL_CODE", BLK_LSP_CELL_CODE as i64),
    ("BLK_LSP_KIND_NULL", BLK_LSP_KIND_NULL as i64),
    ("BLK_LSP_KIND_FALSE", BLK_LSP_KIND_FALSE as i64),
    ("BLK_LSP_KIND_TRUE", BLK_LSP_KIND_TRUE as i64),
    ("BLK_LSP_KIND_NUMBER", BLK_LSP_KIND_NUMBER as i64),
    ("BLK_LSP_KIND_TEXT", BLK_LSP_KIND_TEXT as i64),
    ("BLK_LSP_KIND_LIST", BLK_LSP_KIND_LIST as i64),
    ("BLK_LSP_KIND_OBJECT", BLK_LSP_KIND_OBJECT as i64),
    ("BLK_LSP_FILE_EDITED", BLK_LSP_FILE_EDITED as i64),
    ("BLK_LSP_FILE_CREATED", BLK_LSP_FILE_CREATED as i64),
    ("BLK_LSP_FILE_RENAMED", BLK_LSP_FILE_RENAMED as i64),
    ("BLK_LSP_FILE_DELETED", BLK_LSP_FILE_DELETED as i64),
    ("BLK_LSP_FILE_OVERWRITES", BLK_LSP_FILE_OVERWRITES as i64),
    ("BLK_LSP_FILE_MAY_BE_THERE", BLK_LSP_FILE_MAY_BE_THERE as i64),
    ("BLK_LSP_FILE_WITH_ALL", BLK_LSP_FILE_WITH_ALL as i64),
    ("BLK_LSP_CANCEL_REQUEST", BLK_LSP_CANCEL_REQUEST as i64),
    ("BLK_LSP_LOG_TRACE", BLK_LSP_LOG_TRACE as i64),
    ("BLK_LSP_PROGRESS", BLK_LSP_PROGRESS as i64),
    ("BLK_LSP_SET_TRACE", BLK_LSP_SET_TRACE as i64),
    ("BLK_LSP_CALL_HIERARCHY_INCOMING_CALLS", BLK_LSP_CALL_HIERARCHY_INCOMING_CALLS as i64),
    ("BLK_LSP_CALL_HIERARCHY_OUTGOING_CALLS", BLK_LSP_CALL_HIERARCHY_OUTGOING_CALLS as i64),
    ("BLK_LSP_CLIENT_REGISTER_CAPABILITY", BLK_LSP_CLIENT_REGISTER_CAPABILITY as i64),
    ("BLK_LSP_CLIENT_UNREGISTER_CAPABILITY", BLK_LSP_CLIENT_UNREGISTER_CAPABILITY as i64),
    ("BLK_LSP_CODE_ACTION_RESOLVE", BLK_LSP_CODE_ACTION_RESOLVE as i64),
    ("BLK_LSP_CODE_LENS_RESOLVE", BLK_LSP_CODE_LENS_RESOLVE as i64),
    ("BLK_LSP_COMPLETION_ITEM_RESOLVE", BLK_LSP_COMPLETION_ITEM_RESOLVE as i64),
    ("BLK_LSP_DOCUMENT_LINK_RESOLVE", BLK_LSP_DOCUMENT_LINK_RESOLVE as i64),
    ("BLK_LSP_EXIT", BLK_LSP_EXIT as i64),
    ("BLK_LSP_INITIALIZE", BLK_LSP_INITIALIZE as i64),
    ("BLK_LSP_INITIALIZED", BLK_LSP_INITIALIZED as i64),
    ("BLK_LSP_INLAY_HINT_RESOLVE", BLK_LSP_INLAY_HINT_RESOLVE as i64),
    ("BLK_LSP_NOTEBOOK_DOCUMENT_DID_CHANGE", BLK_LSP_NOTEBOOK_DOCUMENT_DID_CHANGE as i64),
    ("BLK_LSP_NOTEBOOK_DOCUMENT_DID_CLOSE", BLK_LSP_NOTEBOOK_DOCUMENT_DID_CLOSE as i64),
    ("BLK_LSP_NOTEBOOK_DOCUMENT_DID_OPEN", BLK_LSP_NOTEBOOK_DOCUMENT_DID_OPEN as i64),
    ("BLK_LSP_NOTEBOOK_DOCUMENT_DID_SAVE", BLK_LSP_NOTEBOOK_DOCUMENT_DID_SAVE as i64),
    ("BLK_LSP_SHUTDOWN", BLK_LSP_SHUTDOWN as i64),
    ("BLK_LSP_TELEMETRY_EVENT", BLK_LSP_TELEMETRY_EVENT as i64),
    ("BLK_LSP_TEXT_DOCUMENT_CODE_ACTION", BLK_LSP_TEXT_DOCUMENT_CODE_ACTION as i64),
    ("BLK_LSP_TEXT_DOCUMENT_CODE_LENS", BLK_LSP_TEXT_DOCUMENT_CODE_LENS as i64),
    ("BLK_LSP_TEXT_DOCUMENT_COLOR_PRESENTATION", BLK_LSP_TEXT_DOCUMENT_COLOR_PRESENTATION as i64),
    ("BLK_LSP_TEXT_DOCUMENT_COMPLETION", BLK_LSP_TEXT_DOCUMENT_COMPLETION as i64),
    ("BLK_LSP_TEXT_DOCUMENT_DECLARATION", BLK_LSP_TEXT_DOCUMENT_DECLARATION as i64),
    ("BLK_LSP_TEXT_DOCUMENT_DEFINITION", BLK_LSP_TEXT_DOCUMENT_DEFINITION as i64),
    ("BLK_LSP_TEXT_DOCUMENT_DIAGNOSTIC", BLK_LSP_TEXT_DOCUMENT_DIAGNOSTIC as i64),
    ("BLK_LSP_TEXT_DOCUMENT_DID_CHANGE", BLK_LSP_TEXT_DOCUMENT_DID_CHANGE as i64),
    ("BLK_LSP_TEXT_DOCUMENT_DID_CLOSE", BLK_LSP_TEXT_DOCUMENT_DID_CLOSE as i64),
    ("BLK_LSP_TEXT_DOCUMENT_DID_OPEN", BLK_LSP_TEXT_DOCUMENT_DID_OPEN as i64),
    ("BLK_LSP_TEXT_DOCUMENT_DID_SAVE", BLK_LSP_TEXT_DOCUMENT_DID_SAVE as i64),
    ("BLK_LSP_TEXT_DOCUMENT_DOCUMENT_COLOR", BLK_LSP_TEXT_DOCUMENT_DOCUMENT_COLOR as i64),
    ("BLK_LSP_TEXT_DOCUMENT_DOCUMENT_HIGHLIGHT", BLK_LSP_TEXT_DOCUMENT_DOCUMENT_HIGHLIGHT as i64),
    ("BLK_LSP_TEXT_DOCUMENT_DOCUMENT_LINK", BLK_LSP_TEXT_DOCUMENT_DOCUMENT_LINK as i64),
    ("BLK_LSP_TEXT_DOCUMENT_DOCUMENT_SYMBOL", BLK_LSP_TEXT_DOCUMENT_DOCUMENT_SYMBOL as i64),
    ("BLK_LSP_TEXT_DOCUMENT_FOLDING_RANGE", BLK_LSP_TEXT_DOCUMENT_FOLDING_RANGE as i64),
    ("BLK_LSP_TEXT_DOCUMENT_FORMATTING", BLK_LSP_TEXT_DOCUMENT_FORMATTING as i64),
    ("BLK_LSP_TEXT_DOCUMENT_HOVER", BLK_LSP_TEXT_DOCUMENT_HOVER as i64),
    ("BLK_LSP_TEXT_DOCUMENT_IMPLEMENTATION", BLK_LSP_TEXT_DOCUMENT_IMPLEMENTATION as i64),
    ("BLK_LSP_TEXT_DOCUMENT_INLAY_HINT", BLK_LSP_TEXT_DOCUMENT_INLAY_HINT as i64),
    ("BLK_LSP_TEXT_DOCUMENT_INLINE_COMPLETION", BLK_LSP_TEXT_DOCUMENT_INLINE_COMPLETION as i64),
    ("BLK_LSP_TEXT_DOCUMENT_INLINE_VALUE", BLK_LSP_TEXT_DOCUMENT_INLINE_VALUE as i64),
    ("BLK_LSP_TEXT_DOCUMENT_LINKED_EDITING_RANGE", BLK_LSP_TEXT_DOCUMENT_LINKED_EDITING_RANGE as i64),
    ("BLK_LSP_TEXT_DOCUMENT_MONIKER", BLK_LSP_TEXT_DOCUMENT_MONIKER as i64),
    ("BLK_LSP_TEXT_DOCUMENT_ON_TYPE_FORMATTING", BLK_LSP_TEXT_DOCUMENT_ON_TYPE_FORMATTING as i64),
    ("BLK_LSP_TEXT_DOCUMENT_PREPARE_CALL_HIERARCHY", BLK_LSP_TEXT_DOCUMENT_PREPARE_CALL_HIERARCHY as i64),
    ("BLK_LSP_TEXT_DOCUMENT_PREPARE_RENAME", BLK_LSP_TEXT_DOCUMENT_PREPARE_RENAME as i64),
    ("BLK_LSP_TEXT_DOCUMENT_PREPARE_TYPE_HIERARCHY", BLK_LSP_TEXT_DOCUMENT_PREPARE_TYPE_HIERARCHY as i64),
    ("BLK_LSP_TEXT_DOCUMENT_PUBLISH_DIAGNOSTICS", BLK_LSP_TEXT_DOCUMENT_PUBLISH_DIAGNOSTICS as i64),
    ("BLK_LSP_TEXT_DOCUMENT_RANGE_FORMATTING", BLK_LSP_TEXT_DOCUMENT_RANGE_FORMATTING as i64),
    ("BLK_LSP_TEXT_DOCUMENT_RANGES_FORMATTING", BLK_LSP_TEXT_DOCUMENT_RANGES_FORMATTING as i64),
    ("BLK_LSP_TEXT_DOCUMENT_REFERENCES", BLK_LSP_TEXT_DOCUMENT_REFERENCES as i64),
    ("BLK_LSP_TEXT_DOCUMENT_RENAME", BLK_LSP_TEXT_DOCUMENT_RENAME as i64),
    ("BLK_LSP_TEXT_DOCUMENT_SELECTION_RANGE", BLK_LSP_TEXT_DOCUMENT_SELECTION_RANGE as i64),
    ("BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL", BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL as i64),
    ("BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL_DELTA", BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL_DELTA as i64),
    ("BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_RANGE", BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_RANGE as i64),
    ("BLK_LSP_TEXT_DOCUMENT_SIGNATURE_HELP", BLK_LSP_TEXT_DOCUMENT_SIGNATURE_HELP as i64),
    ("BLK_LSP_TEXT_DOCUMENT_TYPE_DEFINITION", BLK_LSP_TEXT_DOCUMENT_TYPE_DEFINITION as i64),
    ("BLK_LSP_TEXT_DOCUMENT_WILL_SAVE", BLK_LSP_TEXT_DOCUMENT_WILL_SAVE as i64),
    ("BLK_LSP_TEXT_DOCUMENT_WILL_SAVE_WAIT_UNTIL", BLK_LSP_TEXT_DOCUMENT_WILL_SAVE_WAIT_UNTIL as i64),
    ("BLK_LSP_TYPE_HIERARCHY_SUBTYPES", BLK_LSP_TYPE_HIERARCHY_SUBTYPES as i64),
    ("BLK_LSP_TYPE_HIERARCHY_SUPERTYPES", BLK_LSP_TYPE_HIERARCHY_SUPERTYPES as i64),
    ("BLK_LSP_WINDOW_LOG_MESSAGE", BLK_LSP_WINDOW_LOG_MESSAGE as i64),
    ("BLK_LSP_WINDOW_SHOW_DOCUMENT", BLK_LSP_WINDOW_SHOW_DOCUMENT as i64),
    ("BLK_LSP_WINDOW_SHOW_MESSAGE", BLK_LSP_WINDOW_SHOW_MESSAGE as i64),
    ("BLK_LSP_WINDOW_SHOW_MESSAGE_REQUEST", BLK_LSP_WINDOW_SHOW_MESSAGE_REQUEST as i64),
    ("BLK_LSP_WINDOW_WORK_DONE_PROGRESS_CANCEL", BLK_LSP_WINDOW_WORK_DONE_PROGRESS_CANCEL as i64),
    ("BLK_LSP_WINDOW_WORK_DONE_PROGRESS_CREATE", BLK_LSP_WINDOW_WORK_DONE_PROGRESS_CREATE as i64),
    ("BLK_LSP_WORKSPACE_APPLY_EDIT", BLK_LSP_WORKSPACE_APPLY_EDIT as i64),
    ("BLK_LSP_WORKSPACE_CODE_LENS_REFRESH", BLK_LSP_WORKSPACE_CODE_LENS_REFRESH as i64),
    ("BLK_LSP_WORKSPACE_CONFIGURATION", BLK_LSP_WORKSPACE_CONFIGURATION as i64),
    ("BLK_LSP_WORKSPACE_DIAGNOSTIC", BLK_LSP_WORKSPACE_DIAGNOSTIC as i64),
    ("BLK_LSP_WORKSPACE_DIAGNOSTIC_REFRESH", BLK_LSP_WORKSPACE_DIAGNOSTIC_REFRESH as i64),
    ("BLK_LSP_WORKSPACE_DID_CHANGE_CONFIGURATION", BLK_LSP_WORKSPACE_DID_CHANGE_CONFIGURATION as i64),
    ("BLK_LSP_WORKSPACE_DID_CHANGE_WATCHED_FILES", BLK_LSP_WORKSPACE_DID_CHANGE_WATCHED_FILES as i64),
    ("BLK_LSP_WORKSPACE_DID_CHANGE_WORKSPACE_FOLDERS", BLK_LSP_WORKSPACE_DID_CHANGE_WORKSPACE_FOLDERS as i64),
    ("BLK_LSP_WORKSPACE_DID_CREATE_FILES", BLK_LSP_WORKSPACE_DID_CREATE_FILES as i64),
    ("BLK_LSP_WORKSPACE_DID_DELETE_FILES", BLK_LSP_WORKSPACE_DID_DELETE_FILES as i64),
    ("BLK_LSP_WORKSPACE_DID_RENAME_FILES", BLK_LSP_WORKSPACE_DID_RENAME_FILES as i64),
    ("BLK_LSP_WORKSPACE_EXECUTE_COMMAND", BLK_LSP_WORKSPACE_EXECUTE_COMMAND as i64),
    ("BLK_LSP_WORKSPACE_FOLDING_RANGE_REFRESH", BLK_LSP_WORKSPACE_FOLDING_RANGE_REFRESH as i64),
    ("BLK_LSP_WORKSPACE_INLAY_HINT_REFRESH", BLK_LSP_WORKSPACE_INLAY_HINT_REFRESH as i64),
    ("BLK_LSP_WORKSPACE_INLINE_VALUE_REFRESH", BLK_LSP_WORKSPACE_INLINE_VALUE_REFRESH as i64),
    ("BLK_LSP_WORKSPACE_SEMANTIC_TOKENS_REFRESH", BLK_LSP_WORKSPACE_SEMANTIC_TOKENS_REFRESH as i64),
    ("BLK_LSP_WORKSPACE_SYMBOL", BLK_LSP_WORKSPACE_SYMBOL as i64),
    ("BLK_LSP_WORKSPACE_TEXT_DOCUMENT_CONTENT", BLK_LSP_WORKSPACE_TEXT_DOCUMENT_CONTENT as i64),
    ("BLK_LSP_WORKSPACE_TEXT_DOCUMENT_CONTENT_REFRESH", BLK_LSP_WORKSPACE_TEXT_DOCUMENT_CONTENT_REFRESH as i64),
    ("BLK_LSP_WORKSPACE_WILL_CREATE_FILES", BLK_LSP_WORKSPACE_WILL_CREATE_FILES as i64),
    ("BLK_LSP_WORKSPACE_WILL_DELETE_FILES", BLK_LSP_WORKSPACE_WILL_DELETE_FILES as i64),
    ("BLK_LSP_WORKSPACE_WILL_RENAME_FILES", BLK_LSP_WORKSPACE_WILL_RENAME_FILES as i64),
    ("BLK_LSP_WORKSPACE_WORKSPACE_FOLDERS", BLK_LSP_WORKSPACE_WORKSPACE_FOLDERS as i64),
    ("BLK_LSP_WORKSPACE_SYMBOL_RESOLVE", BLK_LSP_WORKSPACE_SYMBOL_RESOLVE as i64),
];

# Proposals and language servers

These are two parts, and an app can use one without the other. The **proposals** are of `blinky.h`: when to ask, which ones
match what is written, in which order, and what accepting one does. The **client** is a library of its own, `blinky_lsp`,
which speaks the protocol of language servers. The app is between them, with whatever other sources it has.

```cmake
target_link_libraries(app PRIVATE blinky::blinky blinky::blinky_lsp)
```

## Proposals

The core asks nobody and has no clock. After anything that the editor did, read `blk_completion_state`:

- If `is_quick`, a letter was typed: call `blk_completion_tick` after a moment, 10 ms in Monaco.
- If `request` is a number that you have not seen, ask your sources, and give what they say with that number. It may come
  later, from anywhere, and an old one does nothing.
- If `seen` is `BLK_COMPLETION_OPEN`, show `count` of them, from `blk_completion_get`.

```c
#define BLK_UNSTABLE
#include "app.h"

#include <blinky_lsp.h>

#define IMPORTS_MAX 16
#define IMPORT_BYTES_MAX 4096

// The other edits of a proposal, which the server says apart.
typedef struct import {
    uint32_t item;    // The `id` of the proposal,
    uint32_t request; // and the question about it, while the answer does not come.
    bool is_here;     // The answer came before Enter.
    bool is_late;     // Enter came before the answer.
    uint32_t count;
    blk_unit_edit edits[IMPORTS_MAX];
    uint8_t text[IMPORT_BYTES_MAX]; // What they write.
} import;

typedef struct app {
    blk_document *document;
    blk_editor *editor;
    blk_picks *picks; // What was accepted before. One for all the editors.
    blk_completion *completion;
    blk_lsp *lsp;
    uint32_t file;     // Its number in the client.
    uint32_t asked;    // What the proposals asked for,
    uint32_t question; // and the number of that question to the server.
    import import;     // Of the proposal that is selected, or of the last one that was accepted.
    blk_snapshot *asked_text; // The text of when the proposals were asked for.
    blk_proposal *proposals;  // PROPOSALS_MAX of them, for the answers.
} app;

// What `items_max` of the core is with zero.
#define PROPOSALS_MAX 10000

static blk_piece piece_of(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static void proposals_follow(app *self) {
    blk_completion_state state = {.size = sizeof(state)};
    check(blk_completion_state_get(self->completion, &state), "ask for the state");
    if (state.request == 0 || state.request == self->asked) return;
    self->asked = state.request;
    blk_selection cursor;
    (void)blk_editor_selections(self->editor, &cursor, 1);
    const blk_lsp_question question = {.size = sizeof(question),
        .method = BLK_LSP_TEXT_DOCUMENT_COMPLETION,
        .document = self->file,
        .start = cursor.cursor,
        .end = cursor.cursor};
    check(blk_lsp_question_ask(self->lsp, &question, &self->question), "ask the server");
    if (self->asked_text != NULL) blk_snapshot_release(self->asked_text);
    check(blk_snapshot_take(self->document, &self->asked_text), "keep the text");
}
```

## The client

It never reads nor writes: it takes bytes and gives bytes, so it works with a process, with a socket or with anything else.
The app starts the server, and moves them:

- What `blk_lsp_pending` has goes to the server, and `blk_lsp_sent` says how much of it went.
- What the server says goes to `blk_lsp_read`, which stops at each event.

The client knows what the server has of each text, and in which units it counts the columns. The app gives places of the
document, and gets places of the document.

```c
static void import_ask(app *self); // These two are below, with the imports.
static void import_read(app *self, const blk_lsp_event *event);

static void event_do(app *self, const blk_lsp_event *event) {
    if (event->kind == BLK_LSP_READY) (void)printf("the server is ready\n");
    if (event->kind == BLK_LSP_LOST) (void)printf("the server ended\n");
    if (event->request != 0 && event->request == self->import.request) import_read(self, event);
    if (event->request == 0 || event->request != self->question) return;
    if (event->kind != BLK_LSP_ANSWERED) return;
    // `is_old` says that the text changed meanwhile, and the places are of the one that was asked
    // about.
    const blk_lsp_answer from = {
        .lsp = self->lsp, .text = blk_snapshot_text(self->asked_text), .value = event->value};
    uint32_t count = 0;
    uint32_t is_incomplete = 0;
    const blk_result result =
        blk_lsp_proposals_get(&from, self->proposals, PROPOSALS_MAX, &count, &is_incomplete);
    if (result == BLK_LIMIT_REACHED) {
        count = PROPOSALS_MAX;
        is_incomplete = 1; // So that the core asks again after the next letter.
    }
    const blk_completion_list list = {
        .is_incomplete = is_incomplete, .proposals = self->proposals, .count = count};
    const blk_completion_answer answer = {
        .size = sizeof(answer), .request = self->asked, .lists = &list, .lists_count = 1};
    (void)blk_completion_answer_give(self->completion, &answer);
    import_ask(self);
}

// What came from the server, whole or in parts.
static void server_listen(app *self, const uint8_t *bytes, uint64_t count) {
    blk_lsp_event event = {.size = sizeof(event)};
    do {
        uint64_t taken = 0;
        check(blk_lsp_read(self->lsp, bytes, count, &taken, &event), "read the server");
        bytes += taken;
        count -= taken;
        event_do(self, &event);
    } while (event.kind != BLK_LSP_MORE);
}
```

Give all the proposals that the server says. It gives them in its own order, many hundreds of them, and the core is who
finds the ones that match and sorts them: with the first 100 alone, the word that the person types may not be there and no
list opens. If an app does cut them, `is_incomplete` has to say so.

To close a server, `blk_lsp_stop_server` asks it to end, and what `blk_lsp_pending` has goes to it as always. Then
`BLK_LSP_STOPPED` comes, and its process ends by itself. An app that closes waits for that for a second or two, and no more: a
server that hangs has to be ended.

A server may end by itself, or write something that nobody understands, as a line of its log. Then all the questions that
wait fail, and `BLK_LSP_LOST` comes once. When the process ends, the app says so with `blk_lsp_lose`, and reads once more with
no bytes to get those events. That client is of no use any more, and the editor goes on without it: end the process, close
the documents of the client, and destroy it. To have the server again, make another client, start it, and open the same
documents. Do not do it for ever: one that ends some times in few minutes will end again, and a person should know.

All the text of a file goes when it opens, so `out_bytes_max` of the client is also the longest file that the server gets,
with its escapes. With zero it is 4 MiB. For a longer one, `blk_lsp_question_ask` and `blk_lsp_document_changed` answer
`BLK_UNSUPPORTED`, and an app that wants it makes the client with twice the size of the file.

## Imports that come later

A proposal with `BLK_PROPOSAL_EDITS` has other edits, as the line that imports it. The app reads them with the answer
(`blk_lsp_edits_get`), and gives them in `edits` when somebody accepts it.

But some servers, as rust-analyzer, leave them out of the list, and say them only when the app asks for that proposal with
`completionItem/resolve`: **an app that does not ask writes `HashMap` without its `use`**. If `blk_lsp_has` knows
`BLK_LSP_COMPLETION_ITEM_RESOLVE`, ask for the one that is selected, each time that it is another one, and most of the times
the answer is there before Enter. The question is the proposal, as the server said it:

```c
static void import_ask(app *self) {
    import *own = &self->import;
    // What is here, or on its way, is of the one that was selected before.
    if (own->request != 0) (void)blk_lsp_cancel(self->lsp, own->request);
    *own = (import){.request = 0};
    blk_completion_state state = {.size = sizeof(state)};
    check(blk_completion_state_get(self->completion, &state), "ask for the state");
    if (state.selected == BLK_COMPLETION_NONE) return;
    if (blk_lsp_has(self->lsp, BLK_LSP_COMPLETION_ITEM_RESOLVE) == 0) return;
    blk_completion_item item;
    check(blk_completion_get(self->completion, state.selected, &item), "look at one");
    // Its `id` is the value of the answer. That goes away with the next event, so an app where the
    // arrows choose another one keeps the JSON of all of them.
    uint8_t json[1024];
    blk_piece params = {.text = json};
    uint32_t bytes = 0;
    check(blk_lsp_value_json(self->lsp, item.id, json, sizeof(json), &bytes), "copy it");
    params.text_bytes = bytes;
    const uint32_t method = BLK_LSP_COMPLETION_ITEM_RESOLVE;
    check(blk_lsp_ask(self->lsp, method, params, 0, &own->request), "ask for the rest of it");
    own->item = item.id;
}
```

The answer comes before Enter or after it, and **an app needs both ways**:

- **Before.** Nothing is accepted yet, so `blk_completion_late_edits` has nothing to do with them. The app keeps the edits, and
  gives them in `edits` when somebody accepts that proposal. What they write is of the client and goes away with its next event,
  so it keeps a copy.
- **After.** The proposal goes in at once with `BLK_ACCEPT_LATE`, and its edits go in when they come, with
  `blk_completion_late_edits`.

```c
static void import_read(app *self, const blk_lsp_event *event) {
    import *own = &self->import;
    own->request = 0;
    if (event->kind != BLK_LSP_ANSWERED) return; // It stays without them. Tell the person.
    const blk_text *text = blk_snapshot_text(self->asked_text);
    const blk_lsp_answer from = {.lsp = self->lsp,
        .text = text,
        .value = blk_lsp_value_of(self->lsp, event->value, "additionalTextEdits")};
    blk_edit edits[IMPORTS_MAX];
    check(blk_lsp_edits_get(&from, edits, IMPORTS_MAX, &own->count), "read its edits");
    uint64_t bytes = 0;
    for (uint32_t at = 0; at < own->count; at += 1) {
        const blk_edit *edit = &edits[at];
        blk_position start;
        blk_position end;
        check(blk_text_position_of(text, edit->start, BLK_ENCODING_UTF16, &start), "find it");
        check(blk_text_position_of(text, edit->end, BLK_ENCODING_UTF16, &end), "find its end");
        if (edit->text_bytes > IMPORT_BYTES_MAX - bytes) return; // As if it had not come.
        uint8_t *copy = &own->text[bytes];
        if (edit->text_bytes > 0) memcpy(copy, edit->text, (size_t)edit->text_bytes);
        bytes += edit->text_bytes;
        own->edits[at] = (blk_unit_edit){.range = {.line = (uint32_t)start.line,
                                             .start = (uint32_t)start.column,
                                             .line_end = (uint32_t)end.line,
                                             .end = (uint32_t)end.column},
            .text = {.text = copy, .text_bytes = edit->text_bytes}};
    }
    own->is_here = !own->is_late;
    if (own->is_here) return; // For when somebody accepts it.
    // BLK_NOTHING_TO_DO if somebody took the proposal out meanwhile.
    const blk_result done =
        blk_completion_late_edits(self->completion, own->edits, own->count, NULL);
    if (done != BLK_NOTHING_TO_DO) check(done, "put the import");
    check(blk_lsp_document_changed(self->lsp, self->file), "tell the server");
}

// Enter, or Tab.
static void proposal_accept(app *self) {
    blk_completion_state state = {.size = sizeof(state)};
    check(blk_completion_state_get(self->completion, &state), "ask for the state");
    if (state.selected == BLK_COMPLETION_NONE) return;
    blk_completion_item item;
    check(blk_completion_get(self->completion, state.selected, &item), "look at one");
    import *own = &self->import;
    const bool is_its = own->item == item.id; // And not of another one that was selected before.
    blk_completion_accept accept = {.size = sizeof(accept), .at = state.selected};
    if (is_its && own->is_here) {
        accept.edits = own->edits;
        accept.edits_count = own->count;
    } else if (is_its && own->request != 0) {
        check(blk_lsp_document_hold(self->lsp, self->file, own->request), "keep the server's text");
        accept.flags = BLK_ACCEPT_LATE;
        own->is_late = true;
    }
    check(blk_completion_accept_one(self->completion, &accept, NULL), "accept");
    check(blk_lsp_document_changed(self->lsp, self->file), "tell the server");
}
```

Three things are easy to get wrong:

1. **The server may only answer for the text of the list.** rust-analyzer says no import once it was told of another one, and
   accepting is a change. `blk_lsp_document_hold` keeps the text that the server has until that question is answered. The
   app calls it before it accepts, only if the answer is still to come, and goes on calling `blk_lsp_document_changed` as always.
2. **It has to be short.** Meanwhile nothing else can be asked about that text: more proposals, the arguments of a function
   and a format are `BLK_LIMIT_REACHED`, so the app asks again when it ends. The client has no clock: after a second, call
   `blk_lsp_cancel`, and the server gets all of the text. A save does not wait either.
3. **The places are of the text of the list**, and not of the one of now, in both ways. Take a snapshot when you ask for the
   proposals, and keep it until the list closes and its imports are in.

## All of it

After each command that changed the text, with none left out, `blk_lsp_document_changed` tells the server. Here a letter
is typed, and the rest is what a real app does when it waits for its events:

<!-- c
// A server in the same program. It says the word that the person types after 1,000 others.
static const char *server_words(void) {
    static char words[32768];
    memcpy(words, "[", 2);
    for (uint32_t at = 0; at < 1000; at += 1) {
        char word[32];
        const int bytes = snprintf(word, sizeof(word), "{\"label\":\"value%u\"},", (unsigned)at);
        memcpy(&words[1 + strlen(&words[1])], word, (size_t)bytes + 1);
    }
    const char *last = "{\"label\":\"printf\",\"kind\":3,\"insertText\":\"printf($0);\","
                       "\"insertTextFormat\":2},{\"label\":\"scanf\",\"kind\":3}]";
    memcpy(&words[strlen(words)], last, strlen(last) + 1);
    return words;
}

static void server_say(app *self, const char *json) {
    static char message[40000];
    const int bytes = snprintf(
        message, sizeof(message), "Content-Length: %zu\r\n\r\n%s", strlen(json), json);
    server_listen(self, (const uint8_t *)message, (uint64_t)bytes);
}

static void server_wait(app *self) {
    static char asked[65536];
    uint32_t bytes = 0;
    const uint8_t *pending = blk_lsp_pending(self->lsp, &bytes);
    if (bytes >= sizeof(asked)) exit(EXIT_FAILURE);
    memcpy(asked, pending, bytes);
    asked[bytes] = '\0';
    check(blk_lsp_sent(self->lsp, bytes), "send");
    const char *result = NULL;
    const char *method = strstr(asked, "\"initialize\"");
    if (method != NULL) {
        result = "{\"capabilities\":{\"textDocumentSync\":2,"
                 "\"completionProvider\":{\"resolveProvider\":true}}}";
    } else if (strstr(asked, "\"completionItem/resolve\"") != NULL) {
        method = strstr(asked, "\"completionItem/resolve\"");
        // As rust-analyzer: none if it knows of another text.
        result = strstr(asked, "\"textDocument/didChange\"") != NULL
                     ? "{\"label\":\"printf\"}"
                     : "{\"label\":\"printf\",\"additionalTextEdits\":[{\"newText\":"
                       "\"#include <stdio.h>\\n\",\"range\":{\"start\":{\"line\":0,"
                       "\"character\":0},\"end\":{\"line\":0,\"character\":0}}}]}";
    } else {
        method = strstr(asked, "\"textDocument/completion\"");
        result = server_words();
    }
    if (method == NULL) return;
    // The number of the message where the method is.
    const char *number = strstr(asked, "\"id\":");
    for (const char *next = number; next != NULL && next < method;) {
        number = next;
        next = strstr(next + 1, "\"id\":");
    }
    if (number == NULL) exit(EXIT_FAILURE);
    static char json[33000];
    (void)snprintf(json, sizeof(json), "{\"jsonrpc\":\"2.0\",\"id\":%d,\"result\":%s}",
        (int)strtol(number + strlen("\"id\":"), NULL, 10), result);
    server_say(self, json);
}
-->

```c
static void letter_type(app *self, const char *letter) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = (const uint8_t *)letter,
        .text_bytes = strlen(letter)};
    check(blk_editor_do(self->editor, &command, NULL), "type");
    check(blk_lsp_document_changed(self->lsp, self->file), "tell the server");
    blk_completion_state state = {.size = sizeof(state)};
    check(blk_completion_state_get(self->completion, &state), "ask for the state");
    uint32_t line = 0;
    if (state.is_quick != 0) check(blk_completion_tick(self->completion, &line), "tick");
    proposals_follow(self);
}

static void app_open(app *self) {
    self->proposals = calloc(PROPOSALS_MAX, sizeof(blk_proposal));
    if (self->proposals == NULL) exit(EXIT_FAILURE);
    self->document = document_open("");
    const blk_editor_options editor_options = {.size = sizeof(editor_options),
        .allocator = app_allocator,
        .document = self->document};
    check(blk_editor_create(&editor_options, &self->editor), "make an editor");
    const blk_picks_options picks_options = {
        .size = sizeof(picks_options), .allocator = app_allocator};
    check(blk_picks_create(&picks_options, &self->picks), "make the picks");
    blk_completion_options options = {.size = sizeof(options),
        .allocator = app_allocator,
        .editor = self->editor,
        .picks = self->picks};
    check(blk_completion_create(&options, &self->completion), "make the proposals");
    // One source, the server, and the letters that open it: `triggerCharacters` of its answer.
    const blk_piece letters = piece_of(".");
    check(blk_completion_sources_set(self->completion, &letters, 1), "say the sources");
    blk_editor_focus_set(self->editor, 1); // Without the keyboard, nothing is proposed.

    const blk_lsp_options lsp_options = {.size = sizeof(lsp_options), .allocator = app_allocator};
    check(blk_lsp_create(&lsp_options, &self->lsp), "make a client");
    const blk_lsp_start start = {.size = sizeof(start), .name = piece_of("guide")};
    check(blk_lsp_start_server(self->lsp, &start), "start");
    server_wait(self);
    check(blk_lsp_document_open(self->lsp, self->document, piece_of("file:///a.c"), piece_of("c"),
              &self->file),
        "open the file");
}

// Somebody types a letter, and accepts what the server says.
static void person_write(bool is_import_first) {
    app self = {.document = NULL};
    app_open(&self);
    letter_type(&self, "p");
    server_wait(&self); // The proposals come, and the app asks what the first one has to import.

    blk_completion_state state = {.size = sizeof(state)};
    check(blk_completion_state_get(self.completion, &state), "ask for the state");
    for (uint32_t at = 0; at < state.count; at += 1) {
        blk_completion_item item;
        check(blk_completion_get(self.completion, at, &item), "look at one");
        (void)printf("%s %.*s\n", at == state.selected ? ">" : " ", (int)item.label.text_bytes,
            (const char *)item.label.text);
    }
    // Most of the times, the import is here before Enter.
    if (is_import_first) server_wait(&self);
    proposal_accept(&self);
    text_print(blk_document_text(self.document));
    (void)printf("\n");
    if (!is_import_first) {
        (void)printf("and then\n");
        server_wait(&self);
        text_print(blk_document_text(self.document));
        (void)printf("\n");
    }

    // The process of the server ends without being asked. That is said once.
    blk_lsp_lose(self.lsp);
    server_listen(&self, NULL, 0);
    server_listen(&self, NULL, 0);
    blk_lsp_document_close(self.lsp, self.file); // Before the document: it keeps a snapshot.
    blk_lsp_destroy(self.lsp);
    blk_completion_destroy(self.completion);
    blk_picks_destroy(self.picks);
    blk_editor_destroy(self.editor);
    blk_snapshot_release(self.asked_text);
    check(blk_document_destroy(self.document), "close");
    free(self.proposals);
}

int main(void) {
    (void)printf("The import before Enter:\n");
    person_write(true);
    (void)printf("Enter before the import:\n");
    person_write(false);
    return 0;
}
```

```output
The import before Enter:
the server is ready
> printf
#include <stdio.h>
printf();
the server ended
Enter before the import:
the server is ready
> printf
printf();
and then
#include <stdio.h>
printf();
the server ended
```

## The rest

- `blk_completion_select`, `blk_completion_cancel` and `is_enter` of the state are for the arrows, Escape and Enter.
- `blk_lsp_question_ask` asks for everything that has a place: `BLK_LSP_TEXT_DOCUMENT_HOVER`, definitions, formatting.
  `blk_lsp_has` says whether the server knows it. `blk_lsp_items_get` and the ones after it read each answer as what the core
  takes.
- What a server has of its own goes by its name: `blk_lsp_ask_named` with `textDocument/switchSourceHeader` asks clangd for
  the header of a file. With `BLK_LSP_GIVES_NAMED` in the options, what the server asks with a name of its own comes too, and
  the app answers all of it. Many servers only tell their own things to an app that says that it knows them: that goes in
  `experimental_json` of `blk_lsp_start`.
- Errors come alone, as `BLK_LSP_TOLD` with `BLK_LSP_TEXT_DOCUMENT_PUBLISH_DIAGNOSTICS`, and go to decorations
  ([Marks and decorations](marks.md)). An app may ask for them too, and then it says so with `BLK_LSP_ASKS_PROBLEMS` in the
  `flags` of `blk_lsp_start`. Some servers send none by themselves to an app that says it: it has to ask with
  `BLK_LSP_TEXT_DOCUMENT_DIAGNOSTIC` after it opens a text, after each change, and when the server asks for
  `BLK_LSP_WORKSPACE_DIAGNOSTIC_REFRESH`. What is asked and what comes alone are two lists, and a person sees both.
- `examples/terminal.c` does all of this with a real server, also when the arrows choose another proposal or the import does
  not come, and `examples/terminal_server.c` is its process and its pipes.

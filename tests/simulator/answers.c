// What the core asks and who answers it: the language server if it has the text, or the app itself.
// Either way it comes later, when the text may be another one.
#include "simulator/server.h"
#include "simulator/simulator.h"

#include "blinky.h"
#include "blinky_lsp.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ITEMS_MAX 8U
#define EDITS_MAX 8U
#define NUMBERS_MAX 32U
#define FILES_MAX 4U

#define ANSWERED (SIM_LIMITS | SIM_BIT(BLK_NOTHING_TO_DO) | SIM_BIT(BLK_INVALID))

// Giving an answer to the core --------------------------------------------------------------------

static void answer_proposals(sim *self, sim_editor *editor, uint32_t request, uint64_t sources,
    const blk_completion_list *said) {
    blk_completion_list lists[2];
    uint32_t count = 0;
    for (uint32_t source = 0; source < 2; source += 1) {
        if ((sources >> source & 1U) == 0) continue;
        lists[count] = count == 0 ? *said : (blk_completion_list){.proposals = NULL};
        lists[count].source = source;
        count += 1;
    }
    const blk_completion_answer answer = {
        .size = sizeof(answer), .request = request, .lists = lists, .lists_count = count};
    const blk_result done = blk_completion_answer_give(editor->completion, &answer);
    // It was asked at a place of the text before the sequence.
    TEST_CHECK(!editor->is_open || done != BLK_OK);
    sim_did(self, "blk_completion_answer_give", done,
        ANSWERED | (editor->is_open ? SIM_BIT(BLK_BUSY) : 0U));
}

static void answer_signatures(
    sim *self, sim_editor *editor, uint32_t request, uint32_t count, uint32_t active) {
    const blk_result done = blk_signatures_answer(editor->signatures, request, count, active);
    TEST_CHECK((done == BLK_BUSY) == editor->is_open);
    sim_did(self, "blk_signatures_answer", done, SIM_BIT(BLK_NOTHING_TO_DO) | SIM_BIT(BLK_BUSY));
}

static void answer_format(
    sim *self, sim_editor *editor, uint32_t request, const blk_edit *edits, uint32_t count) {
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        const bool is_busy = sim_is_busy(self, editor->of);
        blk_editor_answer answer = {.size = sizeof(answer)};
        const blk_result done = blk_formatting_answer(
            editor->formatting, request, edits, count, &answer);
        if (answer.undo_forgotten > 0) editor->of->may_forget = true;
        TEST_CHECK(done != BLK_BUSY || is_busy);
        TEST_CHECK(turn == 0 || done != BLK_NOTHING_TO_DO); // The answer was still good.
        sim_did(self, "blk_formatting_answer", done, ANSWERED | SIM_BIT(BLK_BUSY));
        if (done != BLK_LIMIT_REACHED || answer.missing_bytes == 0) return;
        // It can be given again, once there is room.
        if (!sim_gives_room(self) || !sim_reserve(self, editor->of, answer.missing_bytes)) return;
    }
}

// The app answers by itself -----------------------------------------------------------------------

void sim_proposals_give(sim *self, sim_editor *editor, uint32_t request) {
    static const char *const labels[] = {"foo", "one", "x", "forEach", "a", "bar"};
    // It has more places than an editor of here takes.
    static const char places[] =
        "$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1"
        "$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1";
    static const char *const inserts[] = {"foo", "one($1)$0", "x\ny", "", "a.b", "foo foo", places};
    blk_completion_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_completion_state_get(editor->completion, &state) == BLK_OK);
    blk_proposal proposals[ITEMS_MAX];
    const uint32_t count = sim_choose(self, ITEMS_MAX + 1U);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t flags = sim_choose(self, 4) / 3U * BLK_PROPOSAL_RANGE;
        const uint32_t start = state.unit - (state.unit < 2 ? state.unit : sim_choose(self, 3));
        const blk_unit_range range = {
            .line = state.line, .start = start, .line_end = state.line, .end = state.unit};
        proposals[index] = (blk_proposal){.label = sim_piece(labels[sim_choose(self, 6)]),
            .insert = sim_piece(inserts[sim_choose(self, 7)]),
            .range_insert = range,
            .range_replace = range,
            .kind = sim_choose(self, BLK_PROPOSAL_KINDS),
            .id = index,
            .flags = flags | (sim_choose(self, 2) * BLK_PROPOSAL_TEMPLATE)};
    }
    const blk_completion_list list = {
        .proposals = proposals, .count = count, .is_incomplete = sim_choose(self, 2)};
    // It says the number that it was asked with, also when it is another one now.
    answer_proposals(self, editor, request, state.request == request ? state.sources : 1U, &list);
}

static void app_proposals_event(sim *self, const sim_event *event) {
    sim_editor *editor = sim_editor_of(self, event->who);
    if (editor == NULL || editor->completion == NULL) return;
    sim_proposals_give(self, editor, event->request);
}

static void app_signatures_event(sim *self, const sim_event *event) {
    sim_editor *editor = sim_editor_of(self, event->who);
    if (editor == NULL || editor->signatures == NULL) return;
    const uint32_t count = sim_choose(self, 3);
    answer_signatures(self, editor, event->request, count, sim_choose(self, 3));
}

/// Edits in order, some of them out of what was asked.
static void app_format_event(sim *self, const sim_event *event) {
    sim_editor *editor = sim_editor_of(self, event->who);
    if (editor == NULL || editor->formatting == NULL) return;
    blk_edit edits[EDITS_MAX];
    const uint32_t wanted = 1U + sim_choose(self, 3);
    uint32_t count = 0;
    uint64_t end = 0;
    for (uint32_t index = 0; index < wanted; index += 1) {
        const blk_range range = sim_range(self, editor->of);
        if (index > 0 && range.start <= end) continue;
        const blk_piece text = sim_words(self);
        edits[count] = (blk_edit){.start = range.start,
            .end = range.end,
            .text = text.text,
            .text_bytes = text.text_bytes,
            .flags = sim_choose(self, 2)};
        end = range.end;
        count += 1;
    }
    answer_format(self, editor, event->request, edits, count);
}

static void app_tick_event(sim *self, const sim_event *event) {
    sim_editor *editor = sim_editor_of(self, event->who);
    if (editor == NULL) return;
    if (event->request == 1) {
        if (editor->signatures == NULL) return;
        blk_signatures_tick(editor->signatures);
        sim_done(self, "blk_signatures_tick");
        return;
    }
    if (editor->completion == NULL) return;
    uint32_t line = 0;
    sim_did(self, "blk_completion_tick", blk_completion_tick(editor->completion, &line),
        SIM_BIT(BLK_NOTHING_TO_DO) | SIM_BIT(BLK_BUSY) | SIM_BIT(BLK_NEEDS_TOKENS));
}

// The server answers ------------------------------------------------------------------------------

static blk_lsp *answer_lsp(const sim *self) {
    return self->server->wire.lsp;
}

/// Asks the server. False if it cannot be asked now, and the app has to do it.
static bool answer_ask(sim *self, sim_document *of, const sim_server_asked *asked) {
    if (of->server == 0 || of->is_untold) return false;
    uint32_t request = 0;
    const blk_lsp_question question = {.size = sizeof(question),
        .method = asked->method,
        .document = of->server,
        .start = asked->place,
        .end = of->model.text_bytes,
        .text = sim_piece(";"),
        .tag = sim_number(self)};
    const blk_result done = blk_lsp_question_ask(answer_lsp(self), &question, &request);
    sim_say(
        self, "  ask method %u -> %s, request %u", asked->method, blk_result_name(done), request);
    TEST_CHECK(
        done == BLK_OK || done == BLK_BUSY || done == BLK_LIMIT_REACHED || done == BLK_UNSUPPORTED);
    if (done != BLK_OK) return false;
    for (uint32_t index = 0; index < SIM_SERVER_REQUESTS; index += 1) {
        sim_server_asked *place = &self->server->asked[index];
        if (place->request != 0) continue;
        *place = *asked;
        place->request = request;
        place->document = of->number;
        place->hash = sim_hash(of->model.text, of->model.text_bytes);
        place->version = of->model.version;
        return true;
    }
    TEST_CHECK(false); // The client has no more than those.
    return false;
}

static void answer_failed(sim *self, const sim_server_asked *asked, sim_editor *editor) {
    if (editor == NULL) return;
    const blk_completion_list none = {.proposals = NULL};
    if (asked->method == BLK_LSP_TEXT_DOCUMENT_COMPLETION && editor->completion != NULL) {
        answer_proposals(self, editor, asked->core_request, asked->sources, &none);
    }
    if (asked->method == BLK_LSP_TEXT_DOCUMENT_SIGNATURE_HELP && editor->signatures != NULL) {
        answer_signatures(self, editor, asked->core_request, 0, 0);
    }
}

static void answer_folds(
    sim *self, sim_editor *editor, const blk_lsp_answer *from, const sim_server_asked *asked) {
    blk_fold_given folds[ITEMS_MAX];
    uint32_t count = 0;
    TEST_CHECK(blk_lsp_folds_get(from, folds, ITEMS_MAX, &count) == BLK_OK);
    if (editor->folds == NULL) return;
    sim_did(self, "blk_folds_give", blk_folds_give(editor->folds, asked->version, folds, count),
        ANSWERED | SIM_BIT(BLK_BUSY));
}

static uint32_t answer_value(void *context, uint32_t type, uint32_t modifiers) {
    (void)context;
    return type + modifiers;
}

static void answer_tokens(
    sim *self, sim_document *of, const blk_lsp_answer *from, const sim_server_asked *asked) {
    uint32_t numbers[NUMBERS_MAX];
    uint32_t count = 0;
    const uint32_t data = blk_lsp_value_of(from->lsp, from->value, "data");
    blk_lsp_answer list = *from;
    list.value = data;
    TEST_CHECK(blk_lsp_numbers_get(&list, numbers, NUMBERS_MAX, &count) == BLK_OK);
    const blk_server_tokens said = {.size = sizeof(said),
        .encoding = blk_lsp_encoding(from->lsp),
        .numbers = numbers,
        .count = count,
        .value_of = answer_value};
    blk_given_token tokens[NUMBERS_MAX / 5U];
    uint32_t wrong = 0;
    TEST_CHECK(blk_server_tokens_read(from->text, &said, tokens, &count, &wrong) == BLK_OK);
    const blk_given_answer answer = {.size = sizeof(answer),
        .count = count,
        .version = asked->version,
        .end = of->model.text_bytes,
        .tokens = tokens};
    sim_given_set(self, of, &answer);
}

/// All the edits that the server wrote, or none if it says that nobody can do one of them.
static blk_result answer_edits(const blk_lsp_answer *from, blk_edit *edits, uint32_t *count) {
    blk_lsp_value list = {.size = sizeof(list)};
    TEST_CHECK(blk_lsp_value_get(from->lsp, from->value, &list) == BLK_OK);
    bool has_odd = false;
    uint32_t value = list.first;
    for (uint32_t index = 0; index < list.count; index += 1) {
        blk_lsp_value item = {.size = sizeof(item)};
        TEST_CHECK(blk_lsp_value_get(from->lsp, value, &item) == BLK_OK);
        has_odd = has_odd || blk_lsp_value_of(from->lsp, value, "isOdd") != BLK_LSP_NONE;
        value = item.next;
    }
    const blk_result done = blk_lsp_edits_get(from, edits, EDITS_MAX, count);
    TEST_CHECK(done == (has_odd ? BLK_INVALID : BLK_OK));
    TEST_CHECK(*count == list.count);
    return done;
}

static void answer_good(
    sim *self, const sim_server_asked *asked, sim_editor *editor, const blk_lsp_answer *from) {
    uint32_t count = 0;
    if (asked->method == BLK_LSP_TEXT_DOCUMENT_COMPLETION) {
        if (editor->completion == NULL) return; // It ended before the answer, which has no edits.
        blk_proposal proposals[ITEMS_MAX];
        blk_completion_list list = {.proposals = proposals};
        TEST_CHECK(blk_lsp_proposals_get(
                       from, proposals, ITEMS_MAX, &list.count, &list.is_incomplete) == BLK_OK);
        answer_proposals(self, editor, asked->core_request, asked->sources, &list);
    } else if (asked->method == BLK_LSP_TEXT_DOCUMENT_SIGNATURE_HELP) {
        blk_lsp_signatures said = {.size = sizeof(said)};
        TEST_CHECK(blk_lsp_signatures_get(from, &said) == BLK_OK);
        if (editor->signatures == NULL) return;
        answer_signatures(self, editor, asked->core_request, said.count, said.active);
    } else if (asked->method == BLK_LSP_TEXT_DOCUMENT_DOCUMENT_HIGHLIGHT) {
        blk_lsp_item items[ITEMS_MAX];
        TEST_CHECK(blk_lsp_items_get(from, items, ITEMS_MAX, &count) == BLK_OK);
        for (uint32_t index = 0; index < count; index += 1) {
            sim_range_check(editor->of, items[index].start, items[index].end);
        }
        if (self->echoes_at[1] != editor || count == 0) return;
        const blk_echo echo = {.range = {.start = items[0].start, .end = items[0].end}};
        sim_did(self, "blk_echoes_give", blk_echoes_give(self->echoes[1], &echo, 1), 0);
    } else if (editor->formatting != NULL) {
        TEST_CHECK(asked->method == BLK_LSP_TEXT_DOCUMENT_FORMATTING ||
                   asked->method == BLK_LSP_TEXT_DOCUMENT_ON_TYPE_FORMATTING ||
                   asked->method == BLK_LSP_TEXT_DOCUMENT_RANGE_FORMATTING);
        blk_edit edits[EDITS_MAX];
        const blk_result done = answer_edits(from, edits, &count);
        if (done == BLK_OK) answer_format(self, editor, asked->core_request, edits, count);
    }
}

/// The edits of a file that is open. False if they did not go in.
static bool answer_file(sim *self, const blk_lsp_file_edit *file) {
    for (uint32_t index = 0; index < SIM_DOCUMENTS_MAX; index += 1) {
        sim_document *of = &self->documents[index];
        if (of->document == NULL || of->server == 0 || of->server != file->document) continue;
        const blk_lsp_answer from = {
            .lsp = answer_lsp(self), .text = blk_document_text(of->document), .value = file->edits};
        blk_edit edits[EDITS_MAX];
        uint32_t count = 0;
        const blk_result done = answer_edits(&from, edits, &count);
        return done == BLK_OK && sim_edit(self, of, edits, count, 0) == BLK_OK;
    }
    return false;
}

/// What a rename changes, in any of the texts. It does not say of which version, so it is of the
/// one that the server had when it was asked, and if it is another one now it is old.
static void answer_rename(sim *self, const blk_lsp_event *event) {
    const blk_lsp_answer from = {.lsp = answer_lsp(self), .value = event->value};
    const sim_server_request *asked = &self->server->requests[event->request % SIM_SERVER_REQUESTS];
    TEST_CHECK(asked->id == event->request);
    blk_lsp_file_edit files[FILES_MAX];
    uint32_t count = 0;
    TEST_CHECK(blk_lsp_files_get(&from, files, FILES_MAX, &count) == BLK_OK);
    if (count == 0 || files[0].document == 0 || files[0].is_old == 1) return;
    for (uint32_t index = 0; index < SIM_DOCUMENTS_MAX; index += 1) {
        const sim_document *of = &self->documents[index];
        if (of->document == NULL || of->server != files[0].document) continue;
        if (of->is_untold) return; // The client does not know yet that it is another text.
        const uint64_t hash = sim_hash(of->model.text, of->model.text_bytes);
        bool is_same = false;
        for (uint32_t at = 0; at < SIM_SERVER_TEXTS; at += 1) {
            is_same = is_same || (asked->numbers[at] == of->number && asked->hashes[at] == hash);
        }
        TEST_CHECK(is_same);
    }
    (void)answer_file(self, &files[0]);
}

/// An answer is old if the server had another text when it was asked, and one that is not is about
/// the text of now.
static void answer_old_check(const sim *self, const blk_lsp_event *event, const sim_document *of,
    const sim_server_asked *asked) {
    const uint64_t hash = sim_hash(of->model.text, of->model.text_bytes);
    if (hash != asked->hash) TEST_CHECK(event->is_old == 1);
    const bool is_same = of->model.version == asked->version;
    if (is_same && !self->server->reads_file) TEST_CHECK(event->is_old == 0);
    const sim_server_request *had = &self->server->requests[event->request % SIM_SERVER_REQUESTS];
    if (event->is_old == 1 || had->id != event->request) return;
    for (uint32_t at = 0; at < SIM_SERVER_TEXTS; at += 1) {
        if (had->numbers[at] == of->number) TEST_CHECK(had->hashes[at] == hash);
    }
}

/// The answer to something that the app asked, as `asked` says.
static void answer_answered(sim *self, const blk_lsp_event *event, const sim_server_asked *asked) {
    sim_editor *editor = sim_editor_of(self, asked->editor);
    sim_document *of = sim_document_of(self, asked->document);
    if (of != NULL && of->server != 0 && !of->is_untold && of->server == event->document) {
        answer_old_check(self, event, of, asked);
    }
    if (event->kind == BLK_LSP_FAILED) {
        answer_failed(self, asked, editor);
        return;
    }
    if (asked->method == BLK_LSP_TEXT_DOCUMENT_RENAME) {
        answer_rename(self, event);
        return;
    }
    // What is old is of no use, but for the proposals, which the core checks.
    const bool is_checked = asked->method == BLK_LSP_TEXT_DOCUMENT_COMPLETION ||
                            asked->method == BLK_LSP_TEXT_DOCUMENT_SIGNATURE_HELP;
    if (editor == NULL || of == NULL || (event->is_old == 1 && !is_checked)) return;
    const blk_lsp_answer from = {.lsp = answer_lsp(self),
        .text = blk_document_text(of->document),
        .place = asked->place,
        .value = event->value};
    if (asked->method == BLK_LSP_TEXT_DOCUMENT_FOLDING_RANGE) {
        answer_folds(self, editor, &from, asked);
    } else if (asked->method == BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL) {
        answer_tokens(self, of, &from, asked);
    } else {
        answer_good(self, asked, editor, &from);
    }
}

/// The server wants to change files, as after a rename.
static void answer_apply(sim *self, const blk_lsp_event *event) {
    blk_lsp *lsp = answer_lsp(self);
    const blk_lsp_answer from = {.lsp = lsp, .value = blk_lsp_value_of(lsp, event->value, "edit")};
    blk_lsp_file_edit files[FILES_MAX];
    uint32_t count = 0;
    TEST_CHECK(blk_lsp_files_get(&from, files, FILES_MAX, &count) == BLK_OK);
    const bool is_done = count == 1 && answer_file(self, &files[0]);
    const blk_result done = blk_lsp_reply(
        lsp, event->request, 0, sim_piece(is_done ? "{\"applied\":true}" : "{\"applied\":false}"));
    TEST_CHECK(done == BLK_OK || done == BLK_LIMIT_REACHED);
}

void sim_answer_take(sim *self, const blk_lsp_event *event) {
    if (event->kind == BLK_LSP_ASKED && event->method == BLK_LSP_WORKSPACE_APPLY_EDIT) {
        answer_apply(self, event);
        return;
    }
    if (event->kind != BLK_LSP_ANSWERED && event->kind != BLK_LSP_FAILED) return;
    for (uint32_t index = 0; index < SIM_SERVER_REQUESTS; index += 1) {
        sim_server_asked *place = &self->server->asked[index];
        if (place->request == 0 || place->request != event->request) continue;
        const sim_server_asked asked = *place;
        place->request = 0;
        answer_answered(self, event, &asked);
        return;
    }
    // Nobody asked it, or it has its answer already. The client asks how it starts and ends.
    TEST_CHECK(event->method == BLK_LSP_INITIALIZE || event->method == BLK_LSP_SHUTDOWN);
}

// What the core asks ------------------------------------------------------------------------------

static void answer_follow_signatures(sim *self, sim_editor *editor) {
    if (editor->signatures == NULL) return;
    blk_signatures_state sign = {.size = sizeof(sign)};
    if (blk_signatures_state_get(editor->signatures, &sign) == BLK_BUSY) return;
    if (sign.is_waiting != 0) sim_later(self, app_tick_event, editor->number, 1);
    if (sign.request != 0 && sign.request != editor->signatures_asked) {
        editor->signatures_asked = sign.request;
        const sim_server_asked asked = {.method = BLK_LSP_TEXT_DOCUMENT_SIGNATURE_HELP,
            .editor = editor->number,
            .core_request = sign.request,
            .place = editor->selections[0].cursor};
        if (!self->is_looked_at || !answer_ask(self, editor->of, &asked)) {
            sim_later(self, app_signatures_event, editor->number, sign.request);
        }
    }
}

static void answer_follow(sim *self, sim_editor *editor) {
    if (editor->completion != NULL) {
        blk_completion_state state = {.size = sizeof(state)};
        TEST_CHECK(blk_completion_state_get(editor->completion, &state) == BLK_OK);
        if (state.is_quick != 0) sim_later(self, app_tick_event, editor->number, 0);
        if (state.request != 0 && state.request != editor->completion_asked) {
            editor->completion_asked = state.request;
            const sim_server_asked asked = {.method = BLK_LSP_TEXT_DOCUMENT_COMPLETION,
                .editor = editor->number,
                .core_request = state.request,
                .place = editor->selections[0].cursor,
                .sources = state.sources};
            if (!self->is_looked_at || !answer_ask(self, editor->of, &asked)) {
                sim_later(self, app_proposals_event, editor->number, state.request);
            }
        }
    }
    answer_follow_signatures(self, editor);
}

static void answer_follow_format(sim *self, sim_editor *editor) {
    static const uint32_t methods[] = {BLK_LSP_TEXT_DOCUMENT_FORMATTING,
        BLK_LSP_TEXT_DOCUMENT_ON_TYPE_FORMATTING, BLK_LSP_TEXT_DOCUMENT_RANGE_FORMATTING,
        BLK_LSP_TEXT_DOCUMENT_FORMATTING};
    if (editor->formatting == NULL) return;
    blk_formatting_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_formatting_state_get(editor->formatting, &state) == BLK_OK);
    if (state.request == 0 || state.request == editor->formatting_asked) return;
    editor->formatting_asked = state.request;
    const sim_server_asked asked = {.method = methods[state.cause],
        .editor = editor->number,
        .core_request = state.request,
        .place = state.start};
    if (!answer_ask(self, editor->of, &asked)) {
        sim_later(self, app_format_event, editor->number, state.request);
    }
}

void sim_requests_follow(sim *self) {
    for (uint32_t index = 0; index < SIM_DOCUMENTS_MAX; index += 1) {
        sim_document *of = &self->documents[index];
        // An app that is busy tells it some changes later.
        if (of->document != NULL && self->clock % self->tell_every == 0) sim_server_tell(self, of);
    }
    for (uint32_t index = 0; index < SIM_EDITORS_MAX; index += 1) {
        sim_editor *editor = &self->editors[index];
        if (editor->editor == NULL) continue;
        answer_follow(self, editor);
        answer_follow_format(self, editor);
    }
}

/// The folds, the marks and the tokens, which the app asks for by itself.
void sim_do_ask(sim *self) {
    static const uint32_t methods[] = {BLK_LSP_TEXT_DOCUMENT_FOLDING_RANGE,
        BLK_LSP_TEXT_DOCUMENT_DOCUMENT_HIGHLIGHT, BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL,
        BLK_LSP_TEXT_DOCUMENT_RENAME};
    sim_editor *editor = sim_any_editor(self);
    if (editor == NULL) return;
    const sim_server_asked asked = {.method = methods[sim_choose(self, 4)],
        .editor = editor->number,
        .place = sim_place(self, editor->of)};
    (void)answer_ask(self, editor->of, &asked);
}

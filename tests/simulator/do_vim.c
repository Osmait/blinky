// What a person does in a window with the keys of Vim, and what the app does with what Vim asks.
#include "simulator/simulator.h"

#include "blinky.h"
#include "blinky_vim.h"
#include "test.h"
#include "vim/vim_phrases.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define KEY_TIME 10U
#define EVENTS_MAX 1000U
#define MATCHES_MAX 32U
#define DIGITS_MAX 4U
#define WIDTH_TURNS_MAX 4096U
#define EDITS_READING 3U // Before the app says it.
#define ANCHORS_FEW 64U  // Of a document that may have no room for one more.

/// What any call that goes on with a command may answer. What does not fit ends the command, and
/// what it had already done stays.
#define VIM_ALLOWED                                                                                \
    (SIM_LIMITS | SIM_BIT(BLK_NOTHING_TO_DO) | SIM_BIT(BLK_BUSY) | SIM_BIT(BLK_UNSUPPORTED) |      \
        SIM_CHANGES)

static blk_vim_state vim_state(const sim *self, const sim_editor *editor) {
    blk_vim_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_vim_state_get(self->vim, editor->window, &state) == BLK_OK);
    return state;
}

/// Some window with the keys of Vim, or NULL.
static sim_editor *vim_any(sim *self) {
    const uint32_t first = sim_choose(self, SIM_EDITORS_MAX);
    for (uint32_t index = 0; index < SIM_EDITORS_MAX; index += 1) {
        sim_editor *editor = &self->editors[(first + index) % SIM_EDITORS_MAX];
        if (editor->editor != NULL && editor->window != 0) return editor;
    }
    return NULL;
}

// What Vim asks -----------------------------------------------------------------------------------

/// The answer to a request. `who` is the window.
static void vim_answer_event(sim *self, const sim_event *event);

static uint32_t vim_editor_number(const sim *self, uint32_t window) {
    for (uint32_t index = 0; index < SIM_EDITORS_MAX; index += 1) {
        const sim_editor *editor = &self->editors[index];
        if (editor->editor != NULL && editor->window == window) return editor->number;
    }
    return 0;
}

static void vim_request(sim *self, const blk_vim_event *event) {
    TEST_CHECK(event->request_number > 0);
    if (event->request == BLK_VIM_REQUEST_CLIPBOARD_WRITE) {
        if (event->text.text_bytes <= sizeof(self->clipboard)) {
            (void)memcpy(self->clipboard, event->text.text, (size_t)event->text.text_bytes);
            self->clipboard_bytes = (uint32_t)event->text.text_bytes;
            self->clipboard_kind = event->text_kind;
        }
    }
    if (event->request == BLK_VIM_REQUEST_ROOM) {
        TEST_CHECK(event->missing_bytes > 0);
        self->vim_missing_bytes = event->missing_bytes;
    }
    if ((event->flags & BLK_VIM_EVENT_WAITS) != 0) {
        self->vim_asks = vim_editor_number(self, event->window_number);
    }
    self->vim_request = event->request_number;
    self->vim_request_kind = event->request;
    sim_say(self, "  vim asks %u, number %u", event->request, event->request_number);
    sim_later(self, vim_answer_event, vim_editor_number(self, event->window_number),
        event->request_number);
}

/// The app takes the events that wait.
static void vim_events(sim *self) {
    blk_vim_event event = {.size = sizeof(event)};
    for (uint32_t turn = 0; turn < EVENTS_MAX; turn += 1) {
        const blk_result done = blk_vim_event_next(self->vim, &event);
        if (done == BLK_NOTHING_TO_DO) return;
        TEST_CHECK(done == BLK_OK);
        const sim_editor *editor = sim_editor_of(
            self, vim_editor_number(self, event.window_number));
        if (event.kind == BLK_VIM_EVENT_YANK && editor != NULL) {
            TEST_CHECK(event.start <= event.end);
        }
        if (event.kind == BLK_VIM_EVENT_MESSAGE) sim_say_piece(self, "vim says", event.text);
        if (event.kind == BLK_VIM_EVENT_REQUEST) vim_request(self, &event);
    }
    TEST_CHECK(false);
}

static void vim_time_event(sim *self, const sim_event *event) {
    sim_editor *editor = sim_editor_of(self, event->who);
    const uint64_t until = blk_vim_wait_until(self->vim);
    if (until == UINT64_MAX) return;
    if (self->time < until) self->time = until;
    sim_say(self, "vim waited");
    sim_vim_did(
        self, editor, "blk_vim_wait_end", blk_vim_wait_end(self->vim, self->time), VIM_ALLOWED);
}

/// The cursor is on a letter, and only in an empty line after it.
static void vim_cursor_check(const sim *self, const sim_editor *editor) {
    const blk_vim_state state = vim_state(self, editor);
    const sim_model *model = &editor->of->model;
    sim_place_check(editor->of, state.cursor);
    sim_place_check(editor->of, state.anchor);
    TEST_CHECK(state.line_cursor <= state.line.text_bytes);
    if (state.mode != BLK_VIM_NORMAL || state.keys.text_bytes > 0 || state.cursor == 0) return;
    if ((state.flags & (BLK_VIM_STATE_WAITING | BLK_VIM_STATE_ONE_COMMAND)) != 0) return;
    const bool is_end = state.cursor == model->text_bytes || model->text[state.cursor] == '\n';
    TEST_CHECK(!is_end || model->text[state.cursor - 1U] == '\n');
}

/// The keys that waited for the rest of a mapping in another window end with the first one here,
/// and they write in the text that both show. In a window that is read-only they do not write
/// either.
static bool vim_writes_elsewhere(sim *self, const sim_editor *editor) {
    if (self->vim_waits == 0 || self->vim_waits == editor->number) return false;
    const sim_editor *other = sim_editor_of(self, self->vim_waits);
    return other != NULL && other->of == editor->of && !sim_is_read_only(other);
}

/// Each key comes later than the one before it, so with another time it is this window that waits.
static void vim_waits_see(sim *self, const sim_editor *editor) {
    const uint64_t until = blk_vim_wait_until(self->vim);
    if (until == self->vim_waits_until) return;
    self->vim_waits_until = until;
    self->vim_waits = until == UINT64_MAX || editor == NULL ? 0 : editor->number;
}

void sim_vim_did(
    sim *self, sim_editor *editor, const char *name, blk_result result, uint32_t allowed) {
    // It forgets the oldest undo without saying it when a letter does not fit.
    for (uint32_t index = 0; index < SIM_DOCUMENTS_MAX; index += 1) {
        sim_document *of = &self->documents[index];
        if (self->text_bytes_max == 0 || self->undo_steps_max != 0) of->may_forget = true;
    }
    const uint64_t version = editor == NULL ? 0U : editor->of->model.version;
    const bool is_elsewhere = editor != NULL && vim_writes_elsewhere(self, editor);
    const bool is_refused = result == BLK_LIMIT_REACHED && editor != NULL &&
                            editor->editor != NULL && editor->window != 0;
    blk_answer room = {.size = sizeof(room)};
    if (is_refused && blk_document_undo_room(editor->of->document, 0, &room) == BLK_BUSY) {
        // Something else is in the middle of writing, and that is no limit.
        const blk_piece said = vim_state(self, editor).message;
        static const char limit[] = "Too many changes";
        TEST_CHECK(said.text_bytes < strlen(limit) || memcmp(said.text, limit, strlen(limit)) != 0);
    }
    vim_waits_see(self, editor);
    sim_did(self, name, result, allowed);
    if (self->has_ended) return;
    vim_events(self);
    if (editor == NULL || editor->editor == NULL || editor->window == 0) return;
    // No key writes in an editor that is read-only, whatever was typed before it.
    if (sim_is_read_only(editor) && !is_elsewhere) {
        TEST_CHECK(editor->of->model.version == version);
    }
    const blk_vim_state now = vim_state(self, editor);
    sim_say(self, "  mode %u, from %u to %u", now.mode, (uint32_t)now.anchor, (uint32_t)now.cursor);
    if (result != BLK_BUSY) vim_cursor_check(self, editor);
    if (blk_vim_wait_until(self->vim) != UINT64_MAX) {
        sim_later(self, vim_time_event, editor->number, 0);
    }
}

/// The window that an answer says, for a command or an action that shows another one, as `:edit` or
/// CTRL-W do. It may be the same one, or NULL for none.
static sim_editor *vim_shown(sim *self, uint32_t kind) {
    if (kind != BLK_VIM_REQUEST_COMMAND && kind != BLK_VIM_REQUEST_ACTION) return NULL;
    return sim_choose(self, 2) == 0 ? NULL : vim_any(self);
}

static bool vim_inserts(uint32_t mode) {
    return mode == BLK_VIM_INSERT || mode == BLK_VIM_REPLACE;
}

/// Also in the command of a CTRL-O, which goes back to its insert.
static bool vim_is_in_insert(const blk_vim_state *state) {
    return vim_inserts(state->mode) || (state->flags & BLK_VIM_STATE_ONE_COMMAND) != 0;
}

/// The last step of undo of a document, and the number of the text that it leaves.
typedef struct vim_step {
    uint32_t tag;
    uint32_t content;
} vim_step;

static vim_step vim_step_last(const sim_document *of) {
    blk_document_info info = {.size = sizeof(info)};
    uint32_t place = 0;
    vim_step step = {.tag = 0};
    TEST_CHECK(blk_document_info_get(of->document, &info) == BLK_OK);
    const blk_result found = blk_document_undo_step(of->document, 0, &place, &step.tag);
    TEST_CHECK(found == BLK_OK || found == BLK_NOTHING_TO_DO);
    step.content = info.content;
    return step;
}

static void vim_answer_event(sim *self, const sim_event *event) {
    sim_editor *editor = sim_editor_of(self, event->who);
    const bool is_last = event->request == self->vim_request;
    const uint32_t kind = is_last ? self->vim_request_kind : 0U;
    blk_vim_reply reply = {.size = sizeof(reply), .is_failed = sim_choose(self, 4) == 3 ? 1U : 0U};
    if (kind == BLK_VIM_REQUEST_CLIPBOARD_READ) {
        reply.text = (blk_piece){.text = self->clipboard, .text_bytes = self->clipboard_bytes};
        reply.text_kind = self->clipboard_kind;
    }
    if (kind == BLK_VIM_REQUEST_ROOM && editor != NULL) {
        const bool has_room = sim_gives_room(self) &&
                              sim_reserve(self, editor->of, self->vim_missing_bytes);
        if (!has_room) reply.is_failed = 1;
        // The insert that goes on forgets the oldest undo to fit, or the redo.
        if (reply.is_failed != 0) editor->of->may_forget = true;
    }
    if (sim_choose(self, 4) == 3) reply.message = sim_piece("said");
    sim_editor *shown = vim_shown(self, kind);
    if (shown != NULL) reply.window_number = shown->window;
    self->time += KEY_TIME;
    sim_say(self, "answer to vim, number %u, failed %u, window %u", event->request, reply.is_failed,
        shown == NULL ? 0U : shown->number);
    // It may be forgotten already: by Escape, by another window that closed. Then nothing goes on,
    // and the window sees with its next key what the others did in the text.
    const bool goes_on = is_last && editor != NULL && editor->window != 0 &&
                         (vim_state(self, editor).flags & BLK_VIM_STATE_WAITING) != 0;
    const bool moves = goes_on && shown != NULL && shown->of != editor->of;
    const uint64_t version = moves ? editor->of->model.version : 0U;
    const vim_step before = moves ? vim_step_last(shown->of) : (vim_step){.tag = 0};
    const blk_vim_state there_before = moves ? vim_state(self, shown) : (blk_vim_state){.size = 0};
    sim_editor *there = goes_on && shown != NULL ? shown : editor;
    sim_vim_did(self, goes_on ? there : NULL, "blk_vim_answer",
        blk_vim_answer(self->vim, event->request, &reply, self->time),
        VIM_ALLOWED | SIM_BIT(BLK_INVALID));
    if (!moves || self->has_ended) return;
    // What waited is done in the text that is shown, and nothing of it in the one that was left.
    TEST_CHECK(editor->of->model.version == version);
    TEST_CHECK(vim_state(self, editor).mode == BLK_VIM_NORMAL);
    // There it is a step of its own, so one `u` takes back nothing that was done before (#829). An
    // insert that was open there ends first, and the blanks that it takes away are of its step.
    if (vim_is_in_insert(&there_before)) return;
    const vim_step now = vim_step_last(shown->of);
    const bool is_same = now.tag == before.tag && now.tag >= BLK_VIM_TAG_FIRST;
    TEST_CHECK(!is_same || now.content == before.content);
}

void sim_vim_look(sim *self) {
    for (uint32_t index = 0; index < SIM_EDITORS_MAX; index += 1) {
        const sim_editor *editor = &self->editors[index];
        if (editor->editor == NULL || editor->window == 0) continue;
        (void)vim_state(self, editor);
        blk_vim_match matches[MATCHES_MAX];
        const uint32_t count = blk_vim_matches(
            self->vim, editor->window, 0, editor->of->model.text_bytes, matches, MATCHES_MAX);
        for (uint32_t at = 0; at < count && at < MATCHES_MAX; at += 1) {
            sim_range_check(editor->of, matches[at].start, matches[at].end);
        }
    }
}

// Keys --------------------------------------------------------------------------------------------

/// Another digit would make a count that writes until the document is full, a line at a time.
static bool vim_is_too_many(const sim *self, const sim_editor *editor, const char *keys) {
    if (keys[0] < '0' || keys[0] > '9') return false;
    const blk_piece typed = vim_state(self, editor).keys;
    if (typed.text_bytes < DIGITS_MAX) return false;
    for (uint64_t back = 1; back <= DIGITS_MAX; back += 1) {
        const uint8_t key = typed.text[typed.text_bytes - back];
        if (key < '0' || key > '9') return false;
    }
    return true;
}

/// Whether a command of another window waits for its answer. The keys of this one would be done in
/// the text of that one, so none is taken.
static bool vim_is_refused(const sim *self, const sim_editor *editor) {
    const bool waits = (vim_state(self, editor).flags & BLK_VIM_STATE_WAITING) != 0;
    return waits && self->vim_asks != 0 && self->vim_asks != editor->number;
}

static void vim_type(sim *self, sim_editor *editor, const char *keys) {
    if (self->has_ended || vim_is_too_many(self, editor, keys)) return;
    self->vim_letters_at = 0;
    self->time += KEY_TIME;
    sim_say(self, "  window %u: %s", editor->number, keys);
    const blk_vim_state before = vim_state(self, editor);
    const bool is_refused = vim_is_refused(self, editor);
    const blk_result done = blk_vim_keys(
        self->vim, editor->window, sim_piece(keys), BLK_VIM_KEYS_MAP, self->time);
    TEST_CHECK(!is_refused || done == BLK_BUSY);
    sim_vim_did(self, editor, "blk_vim_keys", done, VIM_ALLOWED);
    if (self->has_ended || !sim_is_read_only(editor)) return;
    // Nor does an insert start there. One that was open goes on.
    TEST_CHECK(vim_is_in_insert(&before) || !vim_inserts(vim_state(self, editor).mode));
}

void sim_vim_escape(sim *self, sim_editor *editor) {
    self->vim_letters_at = 0;
    self->time += KEY_TIME;
    const blk_result done = blk_vim_escape(self->vim, editor->window, self->time);
    sim_vim_did(self, editor, "blk_vim_escape", done, VIM_ALLOWED);
}

static const char *const vim_keys[] = {"x", "dd", "p", "u", "<C-r>", ".", "j", "k", "w", "b", "G",
    "gg", "<Esc>", "ia", "o", "cw", "A;", "ofoo<Esc>", "yy", "P", "J", "D", "v", "V", "<C-v>", "d",
    "y", "c", ">", "lt", "2", "3", "h", "l", "e", "$", "0", "^", "}", "{", "%", "i", "a", "I", "A",
    "O", "S", "R", "r", "s", "X", "~", "\"a", "\"+", "\"+p", "\"+yy", "\"Ayy", "qa", "q", "@a",
    "@@", "2@a", "20@a", "ma", "'a", "`a", "``", "/foo<CR>", "?a<CR>", "n", "N", "*", "#", "gn",
    "&", "<C-a>", "<C-x>", "<C-d>", "<C-u>", "<C-f>", "<C-b>", "<C-e>", "<C-y>", "zz", "zt", "H",
    "M", "L", "iw", "aw", "i(", "a{", "ip", "it", "is", "f ", "t)", ";", ",", "<CR>", "<BS>",
    "<C-w>", "<C-o>", "<C-i>", "<Tab>", "<C-r>a", "<C-r>+", "<Del>", "<Left>", "<Right>", "<Up>",
    "<Down>", "<Home>", "<End>", "gv", "gi", "g;", "2g;", "g,", "gf", "gF", "<C-w>F", "gx", "mA",
    "mB", "`A", "'B", "d`A", "gJ", "g&", "gqip", "gwip", ":set tw=9<CR>", "==", "=G", "g??", "gUU",
    "jk", "Q", "QQ", "ga", "gcc", "gcj", "zc", "zo", "za", "zR", "zM", "zj", "4ix<Esc>",
    "<C-v>jjIab<Esc>", "<C-v>jA;<Esc>", "xp", "ddp", "yyp", "3dd", "d2j", "dG", "dgg", "ggVGd",
    "viwd", "vjd", "v2lx", "ia<Left>b<Esc>", "gj", "gk", "g$", "<C-t>", "<C-k>", "gp", "]p", "[[",
    "]]", "(", ")"};

static const char *vim_some_keys(sim *self) {
    return vim_keys[sim_choose(self, sizeof(vim_keys) / sizeof(vim_keys[0]))];
}

void sim_do_vim_keys(sim *self) {
    sim_editor *editor = vim_any(self);
    if (editor == NULL) return;
    const uint32_t count = 1U + sim_choose(self, 4);
    for (uint32_t index = 0; index < count; index += 1) {
        vim_type(self, editor, vim_some_keys(self));
    }
}

/// Another window than that one, if there is some.
static sim_editor *vim_other(sim *self, const sim_editor *editor) {
    const uint32_t first = sim_choose(self, SIM_EDITORS_MAX);
    for (uint32_t index = 0; index < SIM_EDITORS_MAX; index += 1) {
        sim_editor *other = &self->editors[(first + index) % SIM_EDITORS_MAX];
        if (other != editor && other->editor != NULL && other->window != 0) return other;
    }
    return vim_any(self);
}

/// Of what the engine has only one, for all its windows: the macro, the block, the last change.
static const char *const vim_shared[][3] = {{"q", "qa", "b"}, {"q", "qa", "a"}, {"qa", "q", "b"},
    {"@", "qa", "a"}, {"\"", "qa", "a"}, {"<C-v>jIx", "<C-v>jIy", "<Esc>"},
    {"ia", "ib<Esc>", "<Esc>"}, {"cwx", ".", "<Esc>"}, {"\"a", "\"ayy", "p"},
    {"<C-v>jAx", "qa", "<Esc>"}, {"viw", "vjd", "d"}, {"vl", ".", "x"}, {"v/f", "vl<Esc>", "<CR>d"},
    {"ia<Left>b", ".", "<Esc>"}, {"mA", "`A", "x"}, {"mB", "d'B", "u"}, {"jmA", "'A", "`A"}};

/// A command that waits for its last key, while something is typed in another window.
void sim_do_vim_half(sim *self) {
    static const char *const halves[] = {"q", "@", "\"", "d", "g", "r", "f", "m", "'", "z", "c",
        "y", "j", "2", "i<C-r>", "i<C-v>", "i<C-k>", "i<C-o>", "/fo", ":s/o/", "V", "<C-v>j", ">",
        "gU"};
    static const char *const others[] = {"qa", "q", "@a", "u", "dG", "ggdd", "p", "xj", "ia<CR>b",
        "<C-r>", ":%s/o/a/<CR>", ":g/a/d<CR>", "qb", "yG"};
    static const char *const ends[] = {"a", "q", "b", "d", "<CR>", "j", "k", "<Esc>", "p", "\""};
    sim_editor *editor = vim_any(self);
    if (editor == NULL) return;
    sim_editor *other = vim_other(self, editor);
    const uint32_t kind = sim_choose(self, 6);
    if (kind > 3) {
        const char *const *keys =
            vim_shared[sim_choose(self, sizeof(vim_shared) / sizeof(vim_shared[0]))];
        vim_type(self, editor, keys[0]);
        if (!self->has_ended) vim_type(self, other, keys[1]);
        if (!self->has_ended) vim_type(self, editor, keys[2]);
        return;
    }
    vim_type(self, editor, halves[sim_choose(self, 24)]);
    if (self->has_ended) return;
    if (kind != 3) vim_type(self, other, others[sim_choose(self, 14)]);
    if (kind == 3) vim_type(self, other, vim_some_keys(self));
    if (self->has_ended) return;
    vim_type(self, editor, ends[sim_choose(self, 10)]);
}

/// A whole command, of `vim_phrases.h`, and in the middle of it the app or another window.
void sim_do_vim_phrase(sim *self) {
    sim_editor *editor = vim_any(self);
    if (editor == NULL) return;
    uint8_t choices[VIM_PHRASE_CHOICES];
    for (uint32_t index = 0; index < VIM_PHRASE_CHOICES; index += 1) {
        choices[index] = (uint8_t)sim_choose(self, 256);
    }
    const uint32_t number = editor->number;
    const uint32_t between = sim_choose(self, 6);
    vim_phrase phrase;
    vim_phrase_make(choices, &phrase);
    if (between == 5) { // A mark of a file that another window has, and this one goes there.
        vim_type(self, vim_other(self, editor), "<Esc>mA");
        phrase = (vim_phrase){.steps = {"`A", "d'A"}, .count = 2};
    }
    vim_type(self, editor, "<Esc>");
    for (uint32_t step = 0; step < phrase.count && !self->has_ended; step += 1) {
        const uint32_t times = step == 0 || between > 3 ? 0U : 1U + (between % 2U);
        for (uint32_t time = 0; time < times && !self->has_ended; time += 1) sim_do_edit(self);
        if (step > 0 && between == 4) vim_type(self, vim_other(self, editor), "x");
        // What happened may have closed the window.
        editor = sim_editor_of(self, number);
        if (editor == NULL || editor->window == 0) return;
        vim_type(self, editor, phrase.steps[step]);
    }
}

/// A command that may show another window, with something after it, which is done there. The app
/// answers at once, or something else happens before.
void sim_do_vim_shown(sim *self) {
    static const char *const keys[] = {":edit b<CR>dd", ":edit b|d<CR>ix<Esc>",
        ":g/o/edit b|d<CR>x", ":g/a/d|bnext<CR>p", ":2,3normal ga0x<CR>x", "gfx", "x<C-w>fia<Esc>",
        "ga2x", "i<C-o>:edit b<CR>b<Esc>", "R<C-o>gab<Esc>", "d:edit b<CR>x", "qagaxq2@a",
        ":Ask|s/a/b/<CR>u", ":g/a/Ask<CR>:1d<CR>", "3ix<C-o>ga;<Esc>.",
        ":silent! g/o/new|normal! Ax<CR>"};
    sim_editor *editor = vim_any(self);
    if (editor == NULL) return;
    const uint32_t what = sim_choose(self, sizeof(keys) / sizeof(keys[0]));
    const uint32_t number = editor->number;
    uint32_t answers = sim_choose(self, 4) * 2U;
    // The window that is shown then may have a step of undo that was just typed.
    if (answers > 2) vim_type(self, vim_other(self, editor), "<Esc>x");
    editor = sim_editor_of(self, number);
    if (editor == NULL || editor->window == 0) return;
    vim_type(self, editor, "<Esc>");
    vim_type(self, editor, keys[what]);
    while (answers > 0 && !self->has_ended && self->vim_asks != 0) {
        const sim_editor *asked = sim_editor_of(self, self->vim_asks);
        if (asked == NULL || asked->window == 0) return;
        if ((vim_state(self, asked).flags & BLK_VIM_STATE_WAITING) == 0) return;
        const sim_event event = {.who = self->vim_asks, .request = self->vim_request};
        vim_answer_event(self, &event);
        answers -= 1;
    }
}

/// Insert mode, with nothing that waits: a letter is written, and is no part of a key.
static bool vim_is_plain(const sim *self, const blk_vim_state *state) {
    return state->mode == BLK_VIM_INSERT && state->keys.text_bytes == 0 &&
           (state->flags & BLK_VIM_STATE_WAITING) == 0 &&
           blk_vim_wait_until(self->vim) == UINT64_MAX;
}

/// The letter before a place of a text, which goes back over it. The end of a line is one letter,
/// as a document may write another one in its place.
static uint8_t vim_letter_before(const uint8_t *text, uint64_t *place) {
    const uint8_t letter = text[*place - 1U];
    *place -= 1;
    if (letter == '\n' && *place > 0 && text[*place - 1U] == '\r') *place -= 1;
    return letter == '\r' ? '\n' : letter;
}

/// What is just before a place is some text.
static void vim_ends_check(const sim_model *model, uint64_t place, blk_piece text) {
    uint64_t at = place;
    uint64_t left = text.text_bytes;
    while (left > 0) {
        TEST_CHECK(at > 0);
        TEST_CHECK(vim_letter_before(model->text, &at) == vim_letter_before(text.text, &left));
    }
}

/// A text that comes whole, as the one of an input method. It is written as it is, and the next
/// letter goes after it, also over a place of a snippet (#830).
static void vim_text(sim *self, sim_editor *editor) {
    self->time += KEY_TIME;
    const blk_piece text = sim_words(self);
    sim_say_piece(self, "text", text);
    const blk_vim_state before = vim_state(self, editor);
    const bool is_plain = vim_is_plain(self, &before);
    const bool is_refused = vim_is_refused(self, editor);
    const blk_result done = blk_vim_text(self->vim, editor->window, text, self->time);
    TEST_CHECK(!is_refused || done == BLK_BUSY);
    sim_vim_did(self, editor, "blk_vim_text", done, VIM_ALLOWED);
    if (!is_plain || done != BLK_OK || self->has_ended) return;
    const blk_vim_state state = vim_state(self, editor);
    if ((state.flags & BLK_VIM_STATE_WAITING) != 0 || state.message_level == BLK_VIM_FAILS) return;
    TEST_CHECK(state.mode == BLK_VIM_INSERT);
    vim_ends_check(&editor->of->model, state.cursor, text);
}

/// A letter in Insert mode is in the text, or Vim says why not.
void sim_do_vim_insert(sim *self) {
    sim_editor *editor = vim_any(self);
    if (editor == NULL) return;
    const uint32_t kind = sim_choose(self, 4);
    if (kind == 3) {
        vim_text(self, editor);
        return;
    }
    // The keys of before may wait for a letter of theirs, as CTRL-K in Insert mode does.
    if (self->vim_letters_at != editor->number) vim_type(self, editor, "<Esc><Esc>i");
    if (self->has_ended) return;
    self->vim_letters_at = editor->number;
    const blk_vim_state before = vim_state(self, editor);
    const bool is_plain = vim_is_plain(self, &before);
    self->time += KEY_TIME;
    const uint32_t letter = kind == 2 ? 0xE9U : 'x';
    const bool is_refused = vim_is_refused(self, editor);
    const blk_result done = blk_vim_key(self->vim, editor->window, letter, self->time, NULL);
    TEST_CHECK(!is_refused || done == BLK_BUSY);
    sim_vim_did(self, editor, "blk_vim_key", done, VIM_ALLOWED);
    if (done != BLK_OK) self->vim_letters_at = 0;
    if (!is_plain || done != BLK_OK || self->has_ended) return;
    const blk_vim_state state = vim_state(self, editor);
    if ((state.flags & BLK_VIM_STATE_WAITING) != 0 || state.message_level == BLK_VIM_FAILS) return;
    TEST_CHECK(state.mode == BLK_VIM_INSERT && state.cursor > 0);
    const uint8_t *text = &editor->of->model.text[state.cursor - 1U];
    TEST_CHECK(text[0] == (kind == 2 ? 0xA9U : 'x'));
}

/// Somebody accepts a function while Vim inserts, and writes its arguments with an input method.
void sim_do_vim_proposal(sim *self) {
    static const char *const texts[] = {
        "foo(${1:b})", "foo($1, ${2:b})$0", "${1:a} = [$1, ${2:c}];$0", "if (${1:a}) {\n\t$0\n}"};
    sim_editor *editor = vim_any(self);
    if (editor == NULL) return;
    vim_type(self, editor, "<Esc>a");
    // While another window waits for an answer it is refused, and nobody writes a function here.
    if (self->has_ended || !vim_inserts(vim_state(self, editor).mode)) return;
    const bool is_busy = sim_is_busy(self, editor->of);
    const blk_snippet snippet = {
        .size = sizeof(snippet), .text = sim_piece(texts[sim_choose(self, 4)])};
    sim_say_piece(self, "snippet", snippet.text);
    blk_editor_answer answer = {.size = sizeof(answer)};
    const blk_result done = blk_editor_snippet(editor->editor, &snippet, &answer);
    if (answer.undo_forgotten > 0) editor->of->may_forget = true;
    sim_did(self, "blk_editor_snippet", done,
        SIM_LIMITS | SIM_BIT(BLK_NOTHING_TO_DO) | SIM_BIT(BLK_NEEDS_TOKENS) |
            SIM_BIT(BLK_UNSUPPORTED) | (is_busy ? SIM_BIT(BLK_BUSY) : 0U));
    if (done != BLK_OK) return;
    const uint32_t count = 1U + sim_choose(self, 3);
    for (uint32_t index = 0; index < count && !self->has_ended; index += 1) {
        vim_text(self, editor);
        if (!self->has_ended) vim_type(self, editor, "<Tab>");
    }
}

/// A question that stays open, for what the others do while it is.
void sim_do_vim_question(sim *self) {
    static const char *const questions[] = {"<Esc>:%s/o/xy/gc<CR>", "<Esc>:s/a/b/gc<CR>",
        "<Esc>:%s/foo/a/c<CR>", "<Esc>:%s/\\n/,/gc<CR>", "<Esc>:g/o/s/o/a/gc<CR>",
        "<Esc>:%s/^/# /c<CR>", "<Esc>:2,$s/\\w\\+/a\\rb/gc<CR>", "<Esc>:%s/a\\|o//gc<CR>"};
    static const char *const answers[] = {"y", "n", "a", "q", "l", "<C-e>", "<Esc>", "<C-y>"};
    sim_editor *editor = vim_any(self);
    if (editor == NULL) return;
    const blk_vim_state state = vim_state(self, editor);
    if (state.mode == BLK_VIM_COMMAND_LINE && state.line_kind == 0) {
        vim_type(self, editor, answers[sim_choose(self, 8)]);
        return;
    }
    vim_type(self, editor, questions[sim_choose(self, 8)]);
}

/// A line of `:`, typed or from a menu.
void sim_do_vim_line(sim *self) {
    static const char *const lines[] = {"%s/o/00/g", "s/a/bb/", "g/a/d", "g/o/normal! Ax", "sort",
        "v/a/s/$/;/", "2,3m0", "1,2t$", "%j", "%normal J", "normal! ione", "d|u", "undo", "redo",
        "put a", "y a|put!", "set sw=3 et", "set tw=20", "set ai", "set noai|set ai", "set si",
        "nmap Q ddp", "imap jk <Esc>", "nmap QQ 3@a", "unmap Q", "Ask 1", "1,2Ask! b", "%s/\\n/,/",
        "g/foo/t.", "g/a/j", "set so=3", "set hlsearch", "noh|d", "set cb=unnamedplus", "%>",
        "g/o/s/o/x/c", "%normal! gcc", "%norm .", "set nowrapscan", "g/foo/normal! \"+p", "$d",
        "1d", "%d", "set ic", "%s//x/g", "normal @a", "g/a/normal @a", "s/\\zs/x/g"};
    sim_editor *editor = vim_any(self);
    if (editor == NULL) return;
    const uint32_t kind = sim_choose(self, 2);
    const char *line = lines[sim_choose(self, sizeof(lines) / sizeof(lines[0]))];
    if (kind == 0) {
        char keys[128] = "";
        test_text_add(keys, sizeof(keys), "<Esc>:");
        if (strstr(line, "<Esc>") != NULL) line = "imap jk <lt>Esc>";
        test_text_add(keys, sizeof(keys), line);
        test_text_add(keys, sizeof(keys), "<CR>");
        vim_type(self, editor, keys);
        return;
    }
    self->time += KEY_TIME;
    sim_say(self, "  window %u: :%s", editor->number, line);
    sim_vim_did(self, editor, "blk_vim_command",
        blk_vim_command(self->vim, editor->window, sim_piece(line), self->time), VIM_ALLOWED);
}

/// Whether nobody may say the options of a window now: its own command waits, or asks something.
static bool vim_is_busy(const sim *self, const sim_editor *editor) {
    const blk_vim_state state = vim_state(self, editor);
    // Of all the windows: a request has no answer yet.
    const bool waits = (state.flags & BLK_VIM_STATE_WAITING) != 0;
    if (waits && self->vim_asks == editor->number) return true;
    return state.mode == BLK_VIM_COMMAND_LINE && state.line_kind == 0;
}

static void vim_same_check(const blk_vim_state *before, const blk_vim_state *now) {
    TEST_CHECK(before->mode == now->mode && before->flags == now->flags);
    TEST_CHECK(before->cursor == now->cursor && before->anchor == now->anchor);
    TEST_CHECK(before->keys.text_bytes == now->keys.text_bytes);
    TEST_CHECK(before->line.text_bytes == now->line.text_bytes);
    TEST_CHECK(before->message.text_bytes == now->message.text_bytes);
}

/// The app says the options of a window. It may do it while a command of another one waits, which
/// has to find all as it left it.
void sim_do_vim_set(sim *self) {
    static const struct {
        const char *line;
        const char *name;
        const char *value;
    } all[] = {{"setlocal ts=4 sw=0 sts=-1 et", "tabstop", "4"},
        {"setlocal ts=8 sw=3 sts=0 noet", "tabstop", "8"}, {"setl cms=#\\ %s", "cms", "# %s"},
        {"setlocal nowrap so=2", "wrap", "0"}, {"setlocal wrap so=0", "scrolloff", "0"},
        {"setlocal noai nosi", "autoindent", "0"}, {"setlocal ai si", "smartindent", "1"},
        {"setlocal isk=@,48-57", "iskeyword", "@,48-57"}, {"setlocal tw=9 fo+=t", "tw", "9"},
        {"setlocal ft=c tw=0", "filetype", "c"}};
    sim_editor *editor = vim_any(self);
    if (editor == NULL) return;
    const uint32_t chosen = sim_choose(self, sizeof(all) / sizeof(all[0]));
    blk_vim_state before[SIM_EDITORS_MAX] = {{0}};
    for (uint32_t index = 0; index < SIM_EDITORS_MAX; index += 1) {
        const sim_editor *other = &self->editors[index];
        if (other->editor != NULL && other->window != 0) before[index] = vim_state(self, other);
    }
    // The keys of another window that may be a longer mapping end first.
    const bool ends_keys = blk_vim_wait_until(self->vim) != UINT64_MAX;
    const bool is_busy = vim_is_busy(self, editor);
    self->time += KEY_TIME;
    sim_say(self, "  window %u: :%s", editor->number, all[chosen].line);
    const blk_result done = blk_vim_command(
        self->vim, editor->window, sim_piece(all[chosen].line), self->time);
    if (done == BLK_OK) {
        blk_piece value = {0};
        TEST_CHECK(blk_vim_option_get(
                       self->vim, editor->window, sim_piece(all[chosen].name), &value) == BLK_OK);
        TEST_CHECK(value.text_bytes == strlen(all[chosen].value));
        TEST_CHECK(memcmp(value.text, all[chosen].value, (size_t)value.text_bytes) == 0);
    }
    for (uint32_t index = 0; index < SIM_EDITORS_MAX && !ends_keys; index += 1) {
        const sim_editor *other = &self->editors[index];
        if (other == editor || other->editor == NULL || other->window == 0) continue;
        const blk_vim_state now = vim_state(self, other);
        vim_same_check(&before[index], &now);
    }
    sim_vim_did(self, editor, "blk_vim_command", done,
        is_busy ? VIM_ALLOWED : VIM_ALLOWED & ~SIM_BIT(BLK_BUSY));
}

/// A register has what it was given, also when it was a text of the registers.
static void vim_register_set(sim *self, uint32_t name, blk_piece text, uint32_t kind) {
    const uint64_t bytes = text.text_bytes;
    const uint64_t hash = sim_hash(text.text, bytes);
    const blk_result done = blk_vim_register_set(self->vim, name, text, kind);
    sim_did(self, "blk_vim_register_set", done, SIM_BIT(BLK_LIMIT_REACHED));
    // A capital letter adds, a line ends in a break, and `+` has its line breaks changed.
    if (done != BLK_OK || (name != 'a' && name != 'b') || kind != BLK_VIM_CHARS) return;
    blk_piece now;
    uint32_t kind_now = 0;
    const blk_result got = blk_vim_register_get(self->vim, name, &now, &kind_now);
    TEST_CHECK(got == (bytes == 0 ? BLK_NOTHING_TO_DO : BLK_OK));
    TEST_CHECK(bytes == 0 || (now.text_bytes == bytes && sim_hash(now.text, bytes) == hash));
}

/// What the app does with Vim by itself.
/// Maps a key for a moment, and reads an option. Neither one touches what somebody is typing.
static void vim_mapped(sim *self, const sim_editor *editor) {
    static const char *const from[] = {"gz", "x", "<Space>w", "Q"};
    const blk_piece keys = sim_piece(from[sim_choose(self, 4)]);
    const uint32_t flags = BLK_VIM_MAP_NORMAL | (sim_choose(self, 2) * BLK_VIM_MAP_AGAIN);
    TEST_CHECK(blk_vim_map(self->vim, flags, keys, sim_piece("dw")) == BLK_OK);
    TEST_CHECK(blk_vim_unmap(self->vim, BLK_VIM_MAP_NORMAL, keys) == BLK_OK);
    blk_piece value = {.text = NULL};
    const uint32_t window = sim_choose(self, 2) * editor->window; // Zero is the ones to come.
    TEST_CHECK(blk_vim_option_get(self->vim, window, sim_piece("scrolloff"), &value) == BLK_OK);
    TEST_CHECK(value.text_bytes > 0 && value.text[0] >= '0' && value.text[0] <= '9');
    TEST_CHECK(blk_vim_option_get(self->vim, window, sim_piece("none"), &value) == BLK_INVALID);
    sim_done(self, "a key was mapped, and it is not any more");
}

void sim_do_vim_app(sim *self) {
    sim_editor *editor = vim_any(self);
    if (editor == NULL) return;
    const uint32_t kind = sim_choose(self, 8);
    if (kind == 0) {
        sim_vim_escape(self, editor);
    } else if (kind == 6) {
        vim_mapped(self, editor);
    } else if (kind == 1) { // Any number but zero is a jump.
        const uint32_t is_jump = sim_choose(self, 3);
        sim_vim_did(self, editor, "blk_vim_window_follow",
            blk_vim_window_follow(self->vim, editor->window, is_jump), VIM_ALLOWED);
    } else if (kind == 2) {
        const uint32_t name = (uint8_t)"a0\"+b"[sim_choose(self, 5)];
        vim_register_set(self, name, sim_words(self), sim_choose(self, 3));
    } else if (kind == 3) {
        const sim_document *of = editor->of;
        const uint32_t was = editor->window;
        TEST_CHECK(blk_vim_window_close(self->vim, was) == BLK_OK);
        TEST_CHECK(blk_vim_window_open(self->vim, of->document, editor->editor, editor->view,
                       &editor->window) == BLK_OK);
        sim_vim_did(self, editor, "window closed and opened", BLK_OK, 0);
    } else if (kind == 7) { // Two documents may have the same name, or none.
        static const char *const names[] = {"a.c", "b.c", ""};
        const char *name = names[sim_choose(self, 3)];
        const blk_piece piece = {.text = (const uint8_t *)name, .text_bytes = strlen(name)};
        // It does not look at the text, so the cursor is where the last edit of the app left it.
        const blk_result done = blk_vim_window_name(self->vim, editor->window, piece);
        sim_did(self, "blk_vim_window_name", done, 0);
    } else if (kind == 4) { // There is no key after F12.
        const uint32_t held = sim_choose(self, 2) * BLK_VIM_CONTROL;
        const uint32_t key = (BLK_VIM_KEY_F1 + 12U + sim_choose(self, 4)) | held;
        const blk_result done = blk_vim_key(self->vim, editor->window, key, self->time, NULL);
        sim_did(self, "blk_vim_key of no keyboard", done, SIM_BIT(BLK_INVALID));
        TEST_CHECK(done == BLK_INVALID);
    } else {
        blk_piece text = {.text = NULL};
        uint32_t text_kind = 0;
        const uint32_t name = (uint8_t)"a0\"+-."[sim_choose(self, 6)];
        sim_did(self, "blk_vim_register_get",
            blk_vim_register_get(self->vim, name, &text, &text_kind),
            SIM_BIT(BLK_NOTHING_TO_DO) | SIM_BIT(BLK_INVALID));
        if (self->has_ended || text.text_bytes == 0 || sim_choose(self, 2) == 0) return;
        // To another one or to itself, with the bytes that the core has.
        vim_register_set(self, (uint8_t)"ab0\"A"[sim_choose(self, 5)], text, text_kind);
    }
}

/// A click in some window, also in the middle of a command. The app may say it, or not.
void sim_do_vim_click(sim *self) {
    sim_editor *editor = vim_any(self);
    if (editor == NULL) return;
    const uint32_t kind = sim_choose(self, 4);
    const blk_range range = sim_range(self, editor->of);
    const blk_selection place = {
        .anchor = kind == 3 ? range.start : range.end, .cursor = range.end};
    sim_say(self, "  window %u: from %u to %u", editor->number, (uint32_t)place.anchor,
        (uint32_t)place.cursor);
    const blk_result done = blk_editor_select(editor->editor, &place, 1, NULL);
    sim_did(self, "blk_editor_select", done, editor->is_open ? SIM_BIT(BLK_BUSY) : 0U);
    if (done != BLK_OK || kind == 1 || self->has_ended) return;
    sim_vim_did(self, editor, "blk_vim_window_follow",
        blk_vim_window_follow(self->vim, editor->window, 1), VIM_ALLOWED);
}

/// The app writes a snippet where Vim inserts, and says it. An arrow leaves only one cursor, which
/// closes a snippet whose place is there twice, and not one whose place is there once.
static void vim_write_snippet(sim *self, sim_editor *editor) {
    const char *text = sim_choose(self, 4) == 0 ? "f($1, ${2:n}, $1)$0" : "f($1, ${2:n})$0";
    if (self->has_ended || vim_state(self, editor).mode != BLK_VIM_INSERT) return;
    const bool is_busy = sim_is_busy(self, editor->of);
    const blk_snippet snippet = {.size = sizeof(snippet), .text = sim_piece(text)};
    blk_editor_answer answer = {.size = sizeof(answer)};
    sim_say(self, "  window %u: a snippet", editor->number);
    const blk_result done = blk_editor_snippet(editor->editor, &snippet, &answer);
    if (answer.undo_forgotten > 0) editor->of->may_forget = true;
    sim_did(self, "blk_editor_snippet", done,
        SIM_LIMITS | SIM_BIT(BLK_NOTHING_TO_DO) | (is_busy ? SIM_BIT(BLK_BUSY) : 0U));
    if (done != BLK_OK || self->has_ended) return;
    sim_vim_did(self, editor, "blk_vim_window_follow",
        blk_vim_window_follow(self->vim, editor->window, 0), VIM_ALLOWED);
}

/// The cursor of an insert goes to another place, with an arrow, with a command of CTRL-O that ends
/// a snippet, or with a click that nobody tells.
static bool vim_goes_away(sim *self, sim_editor *editor) {
    const uint64_t cursor = vim_state(self, editor).cursor;
    if (sim_choose(self, 4) == 0) {
        vim_type(self, editor, sim_choose(self, 2) == 0 ? "<Left>" : "<C-o>0");
        return !self->has_ended && vim_state(self, editor).cursor != cursor;
    }
    const uint64_t place = sim_place(self, editor->of);
    if (cursor == place) return false;
    const blk_selection there = {.anchor = place, .cursor = place};
    sim_say(self, "  window %u: a click at %u", editor->number, (uint32_t)place);
    const blk_result done = blk_editor_select(editor->editor, &there, 1, NULL);
    sim_did(self, "blk_editor_select", done, editor->is_open ? SIM_BIT(BLK_BUSY) : 0U);
    return done == BLK_OK && !self->has_ended;
}

/// What is typed after a click or an arrow in Insert mode is another insert: undo takes away only
/// that, also in the places of a snippet.
void sim_do_vim_click_insert(sim *self) {
    sim_editor *editor = vim_any(self);
    if (editor == NULL) return;
    vim_type(self, editor, "<Esc><Esc>i");
    if (sim_choose(self, 3) == 0) vim_write_snippet(self, editor);
    vim_type(self, editor, sim_choose(self, 2) == 0 ? "ab" : "x<CR>y");
    if (self->has_ended || vim_state(self, editor).mode != BLK_VIM_INSERT) return;
    if (!vim_goes_away(self, editor)) return;
    const uint64_t before = sim_hash(editor->of->model.text, editor->of->model.text_bytes);
    vim_type(self, editor, "z");
    const uint32_t flags = vim_state(self, editor).flags;
    if (self->has_ended || (flags & BLK_VIM_STATE_WAITING) != 0) return;
    vim_type(self, editor, "<Esc>");
    vim_type(self, editor, "u");
    if (self->has_ended || editor->of->may_forget) return;
    if ((vim_state(self, editor).flags & BLK_VIM_STATE_WAITING) != 0) return;
    TEST_CHECK(sim_hash(editor->of->model.text, editor->of->model.text_bytes) == before);
}

/// What the screen starts with. How many pixels are above it is a guess that gets better.
typedef struct vim_top {
    uint64_t place;
    uint64_t above; // Pixels of its row that are not seen.
} vim_top;

static vim_top vim_top_get(sim *self, sim_editor *editor) {
    blk_view_hit hit = {.size = sizeof(hit)};
    blk_view_box box = {.size = sizeof(box)};
    blk_view_info info = {.size = sizeof(info)};
    blk_result done = BLK_NEEDS_WIDTHS;
    for (uint32_t turn = 0; turn < WIDTH_TURNS_MAX && done == BLK_NEEDS_WIDTHS; turn += 1) {
        done = blk_view_hit_get(editor->view, 0, 0, &hit);
        if (done == BLK_OK) done = blk_view_box_get(editor->view, hit.place, hit.aside, &box);
        if (done == BLK_OK) done = blk_view_info_get(editor->view, &info); // The box may measure.
        if (done == BLK_NEEDS_WIDTHS) sim_widths_give(self, editor);
    }
    TEST_CHECK(done == BLK_OK);
    return (vim_top){.place = hit.place, .above = info.scroll_top - box.top};
}

/// Somebody scrolls away from the cursor to read, the app writes, and then it says it: what is read
/// stays there. With few anchors, Vim may not know who moved the cursor.
void sim_do_vim_reader(sim *self) {
    sim_editor *editor = vim_any(self);
    if (editor == NULL || editor->view == NULL) return;
    if (sim_choose(self, 2) == 0) vim_type(self, editor, "<Esc>");
    if (self->has_ended || editor->window == 0) return;
    sim_vim_did(self, editor, "blk_vim_window_follow",
        blk_vim_window_follow(self->vim, editor->window, 0), VIM_ALLOWED);
    const blk_text *text = blk_document_text(editor->of->document);
    const uint64_t top = 20ULL * sim_choose(self, (uint32_t)blk_text_end(text).line + 1U);
    sim_did(self, "blk_view_scroll_set", blk_view_scroll_set(editor->view, top, 0),
        SIM_BIT(BLK_NEEDS_WIDTHS));
    const uint32_t count = sim_choose(self, EDITS_READING + 1U);
    for (uint32_t index = 0; index < count && !self->has_ended; index += 1) {
        const blk_range range = sim_range(self, editor->of);
        const blk_piece words = sim_words(self);
        const blk_edit edit = {.start = range.start,
            .end = range.end,
            .text = words.text,
            .text_bytes = words.text_bytes};
        sim_say(self, "  window %u: the app writes from %u to %u", editor->number,
            (uint32_t)range.start, (uint32_t)range.end);
        (void)sim_edit(self, editor->of, &edit, 1, 0);
    }
    if (self->has_ended) return;
    const vim_top before = vim_top_get(self, editor);
    const blk_result done = blk_vim_window_follow(self->vim, editor->window, 0);
    const vim_top after = vim_top_get(self, editor);
    const bool is_same = after.place == before.place && after.above == before.above;
    TEST_CHECK(is_same || editor->of->anchors_max <= ANCHORS_FEW);
    sim_vim_did(self, editor, "blk_vim_window_follow", done, VIM_ALLOWED);
}

void sim_do_vim_time(sim *self) {
    const sim_event now = {.who = 0};
    vim_time_event(self, &now);
}

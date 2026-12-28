// Two people who type in one document at once, each one in an editor of their own, over a network
// that is slow and loses some messages. It draws both after each turn: `|` is the cursor of who
// types there, and `^` is where the other one is, as far as it is known.
//
// Everything is in one program, so the network is an array. In an app, it is a socket. Two people
// and some words are far from any limit, so this one makes no room for more: an app has to, as
// `docs/guide/together.md` shows.
#define BLK_UNSTABLE
#include <blinky.h>
#include <blinky_together.h>

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TURNS 60U
#define MESSAGE_BYTES 2048U
#define MESSAGES_MAX 256U
#define TEXT_BYTES_MAX 256U

typedef struct desk {
    blk_document *document;
    blk_editor *editor;
    blk_together *together;
    const char *keys; // `<` is Backspace, `~` is undo, `>` goes to the end, and `.` waits.
} desk;

typedef struct letter {
    uint8_t bytes[MESSAGE_BYTES];
    uint64_t size;
    uint32_t to;
    uint32_t arrives; // In which turn.
} letter;

static letter network[MESSAGES_MAX];
static uint32_t network_count;

static void check(blk_result result, const char *what) {
    if (result == BLK_OK || result == BLK_NOTHING_TO_DO) return;
    (void)fprintf(stderr, "%s: %d\n", what, (int)result);
    exit(EXIT_FAILURE);
}

static void *allocate(void *context, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    const uint64_t rounded = (size_bytes + alignment_bytes - 1U) / alignment_bytes;
    return aligned_alloc((size_t)alignment_bytes, (size_t)(rounded * alignment_bytes));
}

static void release(void *context, void *memory, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    (void)size_bytes;
    (void)alignment_bytes;
    free(memory);
}

static desk desk_open(uint64_t person, uint32_t flags, const char *keys) {
    const blk_allocator allocator = {.allocate = allocate, .release = release};
    desk self = {.keys = keys};
    const blk_document_options document = {.size = sizeof(document),
        .allocator = allocator,
        .text = (const uint8_t *)" / ",
        .text_bytes = (flags & BLK_TOGETHER_STARTS) != 0 ? 3 : 0,
        .text_bytes_max = 65536};
    check(blk_document_create(&document, &self.document), "document");
    const blk_together_options together = {.size = sizeof(together),
        .flags = flags,
        .allocator = allocator,
        .document = self.document,
        .person = person}; // An app takes it at random each time.
    check(blk_together_create(&together, &self.together), "together");
    const blk_editor_options editor = {
        .size = sizeof(editor), .allocator = allocator, .document = self.document};
    check(blk_editor_create(&editor, &self.editor), "editor");
    blk_editor_focus_set(self.editor, 1);
    return self;
}

static void desk_types(desk *self) {
    if (*self->keys == 0) return;
    blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = (const uint8_t *)self->keys,
        .text_bytes = 1};
    if (*self->keys == '<') command.kind = BLK_DO_DELETE_LEFT;
    if (*self->keys == '~') command.kind = BLK_DO_UNDO;
    if (*self->keys == '>') command.kind = BLK_DO_BOTTOM;
    if (*self->keys != '.') check(blk_editor_do(self->editor, &command, NULL), "key");
    self->keys += 1;
}

// Each message takes a while, so they come in another order. One of each five never comes.
static void network_put(const letter *message, uint32_t turn) {
    static uint32_t sent;
    sent += 1;
    if (sent % 5U == 0 || network_count == MESSAGES_MAX) return;
    network[network_count] = *message;
    network[network_count].arrives = turn + 1U + ((sent * 7U) % 6U);
    network_count += 1;
}

static void desk_sends(const desk *self, uint32_t to, uint32_t turn) {
    letter message = {.to = to};
    while (
        blk_together_send(self->together, message.bytes, MESSAGE_BYTES, &message.size) == BLK_OK) {
        network_put(&message, turn);
    }
    blk_selection selection = {.anchor = 0};
    (void)blk_editor_selections(self->editor, &selection, 1);
    const blk_together_cursors cursors = {
        .size = sizeof(cursors), .count = 1, .selections = &selection};
    check(blk_together_cursors_write(
              self->together, &cursors, message.bytes, MESSAGE_BYTES, &message.size),
        "cursors");
    network_put(&message, turn);
}

static void desk_takes(const desk *self, uint32_t index, uint32_t turn) {
    for (uint32_t at = 0; at < network_count;) {
        const letter *message = &network[at];
        if (message->to != index || message->arrives > turn) {
            at += 1;
            continue;
        }
        check(blk_together_receive(self->together, message->bytes, message->size, 0), "receive");
        network_count -= 1;
        network[at] = network[network_count];
    }
    blk_together_answer answer = {.is_more = 1};
    while (answer.is_more != 0) {
        answer = (blk_together_answer){.size = sizeof(answer)};
        check(blk_together_step(self->together, 0, &answer), "step");
    }
}

// What one has and the other one does not. An app does it when a connection opens, and now and
// then.
static void desk_asks(const desk *self, const desk *other, uint32_t index, uint32_t turn) {
    letter seen = {.size = 0};
    check(blk_together_seen(self->together, seen.bytes, MESSAGE_BYTES, &seen.size), "seen");
    const blk_piece piece = {.text = seen.bytes, .text_bytes = seen.size};
    letter message = {.to = index};
    uint64_t from = 0;
    while (blk_together_missing(other->together, piece, &from, message.bytes, MESSAGE_BYTES,
               &message.size) == BLK_OK) {
        network_put(&message, turn);
    }
}

static uint64_t desk_text(const desk *self, char *text) {
    uint64_t size = 0;
    check(
        blk_text_read(blk_document_text(self->document), 0, (uint8_t *)text, TEXT_BYTES_MAX, &size),
        "read");
    return size;
}

static void desk_draws(const desk *self) {
    char text[TEXT_BYTES_MAX];
    const uint64_t size = desk_text(self, text);
    blk_selection own = {.anchor = 0};
    blk_selection other = {.cursor = UINT64_MAX};
    (void)blk_editor_selections(self->editor, &own, 1);
    (void)blk_together_selections(self->together, 0, &other, 1);
    uint32_t width = 0;
    for (uint64_t at = 0; at <= size; at += 1) {
        if (at == other.cursor) width += (uint32_t)printf("^");
        if (at == own.cursor) width += (uint32_t)printf("|");
        if (at < size) width += (uint32_t)printf("%c", text[at]);
    }
    printf("%*s", width < 44U ? (int)(44U - width) : 1, "");
}

static void desk_close(const desk *self) {
    blk_editor_destroy(self->editor);
    check(blk_together_destroy(self->together), "stop sharing");
    check(blk_document_destroy(self->document), "close");
}

int main(void) {
    desk desks[2] = {desk_open(17, BLK_TOGETHER_STARTS, "one writes herr<e words"),
        desk_open(5, 0, "..........>and two~ somebody else")};
    char texts[2][TEXT_BYTES_MAX];
    uint64_t sizes[2] = {0, 0};
    for (uint32_t turn = 0; turn < TURNS; turn += 1) {
        for (uint32_t index = 0; index < 2; index += 1) {
            const uint32_t other = 1U - index;
            desk_takes(&desks[index], index, turn);
            desk_types(&desks[index]);
            desk_sends(&desks[index], other, turn);
            if (turn % 8U == 7U) desk_asks(&desks[index], &desks[other], index, turn);
            sizes[index] = desk_text(&desks[index], texts[index]);
        }
        desk_draws(&desks[0]);
        desk_draws(&desks[1]);
        printf("\n");
    }
    const bool is_same = sizes[0] == sizes[1] && memcmp(texts[0], texts[1], (size_t)sizes[0]) == 0;
    printf("%s\n", is_same ? "Both have the same text." : "The texts are not the same.");
    desk_close(&desks[0]);
    desk_close(&desks[1]);
    return is_same ? EXIT_SUCCESS : EXIT_FAILURE;
}

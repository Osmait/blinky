#define BLK_UNSTABLE
#include "terminal_server.h"

#include "blinky.h"
#include "blinky_lsp.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define ARGUMENTS_MAX 32U
#define ERROR_INTERNAL (-32603) // Of JSON-RPC.
#define END_TRIES 50U           // Of 20 ms: what a server has to end by itself.
#define END_MS 1000             // And what it has to answer before, however much it says.

static blk_piece piece_of(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

bool server_address(const char *path, char *address, uint32_t address_max) {
    static const char digits[] = "0123456789ABCDEF";
    static const char plain[] = "/-._~";
    uint32_t count = (uint32_t)strlen("file://");
    if (address_max < count + 1U) return false;
    memcpy(address, "file://", count);
    for (const char *at = path; *at != '\0'; at += 1) {
        const uint8_t letter = (uint8_t)*at;
        const bool is_letter = (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z');
        const bool is_digit = letter >= '0' && letter <= '9';
        if (address_max - count < 4U) return false;
        if (is_letter || is_digit || strchr(plain, *at) != NULL) {
            address[count] = *at;
            count += 1;
        } else {
            address[count] = '%';
            address[count + 1U] = digits[letter >> 4U];
            address[count + 2U] = digits[letter & 15U];
            count += 3;
        }
    }
    address[count] = '\0';
    return true;
}

// What the child does: its input and its output are the two pipes, and what it complains is lost.
// Without its program it says so with a byte in `told`, which closes by itself if the program runs.
// Another thread of the app may have had a lock of libc when this started, and nobody opens it
// here: it calls only what `signal-safety(7)` has.
static _Noreturn void child_run(
    const int in[2], const int out[2], int told, char *const *arguments, const char *folder) {
    const int null = open("/dev/null", O_WRONLY);
    if (null < 0 || chdir(folder) != 0) _exit(127);
    if (dup2(in[0], 0) < 0 || dup2(out[1], 1) < 0 || dup2(null, 2) < 0) _exit(127);
    // It has its three files, and these are of nobody now. One more end of a pipe that stays open
    // hides from the other side that this one was closed.
    const int others[] = {in[0], in[1], out[0], out[1], null};
    for (uint32_t index = 0; index < sizeof(others) / sizeof(others[0]); index += 1) {
        if (others[index] > 2) (void)close(others[index]);
    }
    (void)execvp(arguments[0], arguments);
    (void)!write(told, "", 1);
    _exit(127);
}

// The words of a command, which stay in `words`. False if there are none, or if they do not fit.
static bool command_split(
    const char *command, char words[SERVER_PATH], char *arguments[ARGUMENTS_MAX + 1U]) {
    uint32_t count = 0;
    if (snprintf(words, SERVER_PATH, "%s", command) >= (int)SERVER_PATH) return false;
    for (char *at = words; *at != '\0';) {
        while (*at == ' ') at += 1;
        if (*at == '\0') break;
        if (count == ARGUMENTS_MAX) return false;
        arguments[count] = at;
        count += 1;
        while (*at != ' ' && *at != '\0') at += 1;
        if (*at == '\0') break;
        *at = '\0';
        at += 1;
    }
    arguments[count] = NULL;
    return count > 0;
}

// Whether the child found its program. It waits until then, which is some milliseconds.
static bool child_runs(int told) {
    char byte = 0;
    ssize_t count = 0;
    do {
        count = read(told, &byte, 1);
    } while (count < 0 && errno == EINTR);
    return count == 0;
}

// The other programs that the app starts do not get it: while one has it, it is not closed.
static bool pipe_open(int ends[2]) {
    return pipe(ends) == 0 && fcntl(ends[0], F_SETFD, FD_CLOEXEC) == 0 &&
           fcntl(ends[1], F_SETFD, FD_CLOEXEC) == 0;
}

// What a text takes when it goes, or zero for the usual one: its quotes and the ends of its lines
// are two letters each, so it is twice the text at most in any file that a person reads.
static uint32_t room_for(uint64_t text_bytes) {
    const uint64_t usual = 1U << 22U;
    const uint64_t most = 1U << 30U; // That the client takes.
    const uint64_t room = text_bytes < most ? (2U * text_bytes) + (1U << 16U) : most;
    if (room <= usual) return 0;
    return room > most ? (uint32_t)most : (uint32_t)room;
}

bool server_start(
    server *self, const blk_allocator *allocator, const char *command, const char *folder) {
    return server_start_for(self, allocator, command, folder, 0);
}

bool server_start_for(server *self, const blk_allocator *allocator, const char *command,
    const char *folder, uint64_t text_bytes) {
    *self = (server){.in = -1, .out = -1};
    char address[3U * SERVER_PATH];
    if (!server_address(folder, address, sizeof(address))) return false;
    char words[SERVER_PATH];
    char *arguments[ARGUMENTS_MAX + 1U];
    if (!command_split(command, words, arguments)) return false;
    const blk_lsp_options options = {
        .size = sizeof(options), .out_bytes_max = room_for(text_bytes), .allocator = *allocator};
    if (blk_lsp_create(&options, &self->lsp) != BLK_OK) return false;
    int in[2] = {-1, -1};
    int out[2] = {-1, -1};
    int told[2] = {-1, -1};
    const bool has_pipes = pipe_open(in) && pipe_open(out) && pipe_open(told);
    if (has_pipes) self->process = fork();
    if (self->process == 0 && has_pipes) child_run(in, out, told[1], arguments, folder);
    if (in[0] >= 0) (void)close(in[0]);
    if (out[1] >= 0) (void)close(out[1]);
    if (told[1] >= 0) (void)close(told[1]);
    const bool is_running = self->process > 0 && child_runs(told[0]);
    if (told[0] >= 0) (void)close(told[0]);
    self->in = in[1];
    self->out = out[0];
    // A server that ends is a write that fails, and not the end of the app.
    (void)signal(SIGPIPE, SIG_IGN);
    const bool is_quiet = fcntl(self->in, F_SETFL, O_NONBLOCK) == 0 &&
                          fcntl(self->out, F_SETFL, O_NONBLOCK) == 0;
    const blk_lsp_start start = {.size = sizeof(start),
        .process = getpid(),
        .name = piece_of("blinky_terminal"),
        .folder = piece_of(address),
        .folder_name = piece_of(folder)};
    if (is_running && is_quiet && blk_lsp_start_server(self->lsp, &start) == BLK_OK) {
        return true;
    }
    server_end(self);
    return false;
}

void server_reply(server *self, uint32_t request, const char *json) {
    if (blk_lsp_reply(self->lsp, request, 0, piece_of(json)) != BLK_LIMIT_REACHED) return;
    for (uint32_t index = 0; index < SERVER_KEPT; index += 1) {
        server_kept *one = &self->kept[index];
        if (one->request != 0) continue;
        one->json = strdup(json);
        if (one->json == NULL) break;
        one->request = request;
        return;
    }
    // It asks and asks, and it does not read, or there is no memory. It is of no use.
    blk_lsp_lose(self->lsp);
}

static void kept_forget(server_kept *one) {
    free(one->json);
    *one = (server_kept){.request = 0};
}

// The answers that had no room, now that something was sent.
static void kept_reply(server *self) {
    for (uint32_t index = 0; index < SERVER_KEPT; index += 1) {
        server_kept *one = &self->kept[index];
        if (one->request == 0) continue;
        blk_result result = blk_lsp_reply(self->lsp, one->request, 0, piece_of(one->json));
        uint32_t pending = 0;
        (void)blk_lsp_pending(self->lsp, &pending);
        if (result == BLK_LIMIT_REACHED && pending == 0) {
            // It has all the room there is, and it will never fit. The server hears that, and does
            // not wait for ever.
            result = blk_lsp_reply(
                self->lsp, one->request, ERROR_INTERNAL, piece_of("The answer is too long"));
        }
        if (result == BLK_LIMIT_REACHED) return;
        kept_forget(one); // It went, or nobody waits for it any more.
    }
}

// This app has no settings. The server gets one answer for each thing that it asked, in the same
// order, so a list that is shorter would be wrong.
static void settings_answer(server *self, const blk_lsp_event *event) {
    blk_lsp_value items = {.size = sizeof(items)};
    const uint32_t list = blk_lsp_value_of(self->lsp, event->value, "items");
    (void)blk_lsp_value_get(self->lsp, list, &items);
    static const char one[] = "null,";
    const size_t bytes = sizeof(one) - 1U;
    char *answer = malloc((items.count * bytes) + sizeof("[]"));
    if (answer == NULL) {
        blk_lsp_lose(self->lsp);
        return;
    }
    answer[0] = '[';
    for (size_t index = 0; index < items.count; index += 1) {
        memcpy(&answer[1U + (index * bytes)], one, bytes);
    }
    // Over the last comma.
    const size_t end = items.count == 0 ? 1U : items.count * bytes;
    memcpy(&answer[end], "]", sizeof("]"));
    server_reply(self, event->request, answer);
    free(answer);
}

// What a server may ask any app: its settings, and little more.
static void server_answer(server *self, const blk_lsp_event *event) {
    if (event->method == BLK_LSP_WORKSPACE_CONFIGURATION) {
        settings_answer(self, event);
    } else if (event->method == BLK_LSP_WORKSPACE_APPLY_EDIT) {
        server_reply(self, event->request, "{\"applied\":false}");
    } else {
        server_reply(self, event->request, "null");
    }
}

// Moves the bytes that can go now. Whether there is something new to read.
static bool server_move(server *self) {
    uint32_t pending = 0;
    const uint8_t *bytes = blk_lsp_pending(self->lsp, &pending);
    if (pending > 0) {
        const ssize_t sent = write(self->in, bytes, pending);
        if (sent > 0) {
            (void)blk_lsp_sent(self->lsp, (uint32_t)sent);
            kept_reply(self);
        }
        if (sent < 0 && errno != EAGAIN && errno != EINTR) {
            // It does not read any more. It may still be there, but it is of no use.
            blk_lsp_lose(self->lsp);
            return true;
        }
    }
    const ssize_t got = read(
        self->out, &self->bytes[self->bytes_count], SERVER_BYTES - self->bytes_count);
    if (got > 0) {
        self->bytes_count += (uint32_t)got;
        return true;
    }
    if (got < 0 && (errno == EAGAIN || errno == EINTR)) return false;
    // It ended, or nothing more can be read of it.
    blk_lsp_lose(self->lsp);
    return true;
}

bool server_next(server *self, blk_lsp_event *event) {
    while (self->lsp != NULL && self->out >= 0) {
        uint64_t taken = 0;
        *event = (blk_lsp_event){.size = sizeof(*event)};
        if (blk_lsp_read(self->lsp, self->bytes, self->bytes_count, &taken, event) != BLK_OK) {
            return false;
        }
        self->bytes_count -= (uint32_t)taken;
        memmove(self->bytes, &self->bytes[taken], self->bytes_count);
        if (event->kind == BLK_LSP_MORE) {
            if (!server_move(self)) return false;
        } else if (event->kind == BLK_LSP_ASKED) {
            const bool is_edit = event->method == BLK_LSP_WORKSPACE_APPLY_EDIT;
            if (is_edit && self->edits_files) return true;
            server_answer(self, event);
            event->kind = BLK_LSP_MORE;
            return true; // The app has its turn, also with one that asks all the time.
        } else {
            if (event->kind == BLK_LSP_READY) self->is_ready = true;
            if (event->kind == BLK_LSP_LOST || event->kind == BLK_LSP_STOPPED) {
                self->is_ready = false;
                (void)close(self->out);
                self->out = -1; // Nothing else comes.
            }
            return true;
        }
    }
    return false;
}

bool server_is_sending(const server *self) {
    uint32_t pending = 0;
    if (self->lsp == NULL || self->out < 0) return false;
    (void)blk_lsp_pending(self->lsp, &pending);
    return pending > 0;
}

void server_wait(const server *self, int milliseconds) {
    struct pollfd files[2] = {{.fd = self->out, .events = POLLIN},
        {.fd = server_is_sending(self) ? self->in : -1, .events = POLLOUT}};
    (void)poll(files, 2, milliseconds);
}

static int64_t now_ms(void) {
    struct timespec now = {.tv_sec = 0};
    // Its header is a private one of the system. NOLINTNEXTLINE(misc-include-cleaner)
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return ((int64_t)now.tv_sec * 1000) + (now.tv_nsec / 1000000);
}

// Until it answered that it stops. One that says something all the time has no more than the rest.
static void end_wait(server *self) {
    const int64_t end_ms = now_ms() + END_MS;
    blk_lsp_event event = {.kind = BLK_LSP_MORE};
    while (self->out >= 0) {
        uint32_t turn = 0;
        while (turn < SERVER_TURN && server_next(self, &event)) turn += 1;
        const int64_t left_ms = end_ms - now_ms();
        if (left_ms <= 0) return;
        if (self->out >= 0) server_wait(self, left_ms < 20 ? (int)left_ms : 20);
    }
}

// `exit`, which is said after it answered. It may not go in one time.
static void last_word_say(server *self) {
    for (uint32_t turn = 0; turn < END_TRIES; turn += 1) {
        uint32_t pending = 0;
        const uint8_t *bytes = blk_lsp_pending(self->lsp, &pending);
        if (pending == 0) return;
        const ssize_t sent = write(self->in, bytes, pending);
        if (sent > 0) (void)blk_lsp_sent(self->lsp, (uint32_t)sent);
        if (sent < 0 && errno != EAGAIN && errno != EINTR) return;
        struct pollfd file = {.fd = self->in, .events = POLLOUT};
        if (sent < 0) (void)poll(&file, 1, 20);
    }
}

void server_end(server *self) {
    if (self->lsp == NULL) return;
    if (self->is_ready && blk_lsp_stop_server(self->lsp) == BLK_OK) {
        end_wait(self);
        last_word_say(self);
    }
    if (self->in >= 0) (void)close(self->in);
    if (self->out >= 0) (void)close(self->out);
    self->in = -1;
    self->out = -1;
    if (self->process > 0) {
        pid_t ended = 0;
        for (uint32_t turn = 0; turn < END_TRIES && ended == 0; turn += 1) {
            ended = waitpid(self->process, NULL, WNOHANG);
            if (ended < 0 && errno == EINTR) ended = 0;
            if (ended == 0) (void)poll(NULL, 0, 20);
        }
        if (ended == 0) {
            (void)kill(self->process, SIGKILL);
            do {
                ended = waitpid(self->process, NULL, 0);
            } while (ended < 0 && errno == EINTR); // A new size of the screen, for one.
        }
    }
    for (uint32_t index = 0; index < SERVER_KEPT; index += 1) kept_forget(&self->kept[index]);
    blk_lsp_destroy(self->lsp);
    self->lsp = NULL;
}

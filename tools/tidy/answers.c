// Each answer that a function for the apps gives is in the comment of its header. An app reads that
// comment to know what it may get, and ends if it gets something else.
#include "scan.h"
#include "tidy.h"

#include "base/assert.h"

#include <ctype.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define NAME_BYTES_MAX 64U
#define HELPERS_MAX 16U // Of one function, with the ones that they call.

typedef struct answers_span {
    const char *start;
    const char *end;
} answers_span;

static size_t name_length(const char *at) {
    size_t length = 0;
    while (isalnum((unsigned char)at[length]) != 0 || at[length] == '_') length += 1;
    return length;
}

static void name_copy(char *name, const char *at, size_t length) {
    BK_ASSERT(length > 0);
    BK_ASSERT(length < NAME_BYTES_MAX);
    memcpy(name, at, length);
    name[length] = '\0';
}

// The declaration of a function with what is written above it, up to an empty line: several that go
// together have one comment. False if the header has not that one.
static bool declaration_find(
    const char *header, const char *name, answers_span *span, uint32_t *number) {
    uint32_t count = 1;
    const char *group = header;
    for (const char *line = header; line != NULL; line = scan_line_next(line)) {
        const size_t length = scan_line_length(line);
        if (length == 0) group = line;
        const char *at = islower((unsigned char)line[0]) != 0 ? scan_word(line, name) : NULL;
        if (at != NULL && at < line + length && at[strlen(name)] == '(') {
            *span = (answers_span){.start = group, .end = at + strcspn(at, ";")};
            *number = count;
            return true;
        }
        count += 1;
    }
    return false;
}

static bool span_has(const answers_span *span, const char *word) {
    const char *at = scan_word(span->start, word);
    BK_ASSERT(span->start < span->end);
    return at != NULL && at < span->end;
}

// One that is compared, or that is a `case`, is the answer of another function.
static bool is_given(const answers_span *body, const char *at, size_t length) {
    const char *before = at;
    while (before > body->start && strchr(" \n(", before[-1]) != NULL) before -= 1;
    const size_t left = (size_t)(before - body->start);
    if (left >= 2U && before[-1] == '=' && strchr("=!", before[-2]) != NULL) return false;
    if (left >= 4U && scan_starts_with(before - 4, "case")) return false;
    const char *after = at + length;
    after += strspn(after, " \n)");
    return !((after[0] == '=' || after[0] == '!') && after[1] == '=');
}

// The bodies of a function and of the ones of its file that it calls, if they give an answer too.
typedef struct answers_bodies {
    answers_span of[HELPERS_MAX];
    uint32_t count;
} answers_bodies;

// From a line that starts a function up to its end. With our format, only a function ends in a line
// that is just `}`. False if it is only its declaration.
static bool body_find(const char *line, answers_span *body) {
    const char *start = line + strcspn(line, ";{");
    BK_ASSERT(start >= line);
    if (*start != '{') return false;
    const char *end = strstr(start, "\n}");
    *body = (answers_span){.start = start, .end = end == NULL ? start + strlen(start) : end};
    return true;
}

static bool bodies_have(const answers_bodies *bodies, const answers_span *body) {
    BK_ASSERT(bodies->count <= HELPERS_MAX);
    for (uint32_t index = 0; index < bodies->count; index += 1) {
        if (bodies->of[index].start == body->start) return true;
    }
    return false;
}

// Adds the helpers of a file that the ones that are there call, and the ones of these after them.
static void bodies_helpers(answers_bodies *bodies, const char *code) {
    static const char helper[] = "static blk_result ";
    BK_ASSERT(bodies->count > 0);
    for (uint32_t index = 0; index < bodies->count; index += 1) {
        for (const char *line = code; line != NULL; line = scan_line_next(line)) {
            if (!scan_starts_with(line, helper)) continue;
            const char *at = line + strlen(helper);
            char name[NAME_BYTES_MAX];
            name_copy(name, at, name_length(at));
            const char *call = scan_word(bodies->of[index].start, name);
            answers_span body;
            if (call == NULL || call >= bodies->of[index].end || !body_find(line, &body)) continue;
            if (bodies->count == HELPERS_MAX || bodies_have(bodies, &body)) continue;
            bodies->of[bodies->count] = body;
            bodies->count += 1;
        }
    }
    BK_ASSERT(bodies->count < HELPERS_MAX); // If not, some were not looked at.
}

static bool body_gives(const answers_span *body, const char *answer) {
    const size_t length = strlen(answer);
    BK_ASSERT(length > 0);
    const char *at = scan_word(body->start, answer);
    while (at != NULL && at < body->end) {
        if (is_given(body, at, length)) return true;
        at = scan_word(at + length, answer);
    }
    return false;
}

static bool bodies_give(const answers_bodies *bodies, const char *answer) {
    BK_ASSERT(bodies->count > 0);
    for (uint32_t index = 0; index < bodies->count; index += 1) {
        if (body_gives(&bodies->of[index], answer)) return true;
    }
    return false;
}

// The answers are the negative numbers of `blinky.h`. Its start says BLK_UNSUPPORTED for all.
static const char *answer_next(const char *header, char *answer) {
    static const char define[] = "#define ";
    for (const char *line = header; line != NULL; line = scan_line_next(line)) {
        if (!scan_starts_with(line, define)) continue;
        const char *name = line + strlen(define);
        const size_t length = name_length(name);
        if (!scan_starts_with(&name[length], " (-")) continue;
        name_copy(answer, name, length);
        if (strcmp(answer, "BLK_UNSUPPORTED") != 0) return scan_line_next(line);
    }
    answer[0] = '\0';
    return NULL;
}

static void function_check(
    tidy_report *report, const tidy_answers *own, const char *name, const answers_bodies *bodies) {
    const tidy_file *header = NULL;
    answers_span said = {.start = NULL};
    uint32_t line = 0;
    for (uint32_t index = 0; index < own->headers_count && header == NULL; index += 1) {
        const bool is_here = declaration_find(own->headers[index].text, name, &said, &line);
        if (is_here) header = &own->headers[index];
    }
    if (header == NULL) return;
    char answer[NAME_BYTES_MAX];
    const char *next = answer_next(own->headers[0].text, answer);
    while (answer[0] != '\0') {
        char both[2U * NAME_BYTES_MAX];
        (void)snprintf(both, sizeof(both), "%s %s", name, answer);
        if (bodies_give(bodies, answer) && !span_has(&said, answer) && !own->is_known(both)) {
            tidy_report_add(report, "answer_unsaid", header->path, line);
            tidy_finding *finding = &report->findings[report->count - 1U];
            (void)snprintf(finding->what, sizeof(finding->what), "%s", both);
        }
        if (next == NULL) break;
        next = answer_next(next, answer);
    }
}

void tidy_answers_check(tidy_report *report, const tidy_file *file, const tidy_answers *own) {
    static const char result[] = "blk_result blk_";
    static char code[TIDY_TEXT_SIZE_BYTES_MAX];
    BK_ASSERT(own->headers_count > 0);
    BK_ASSERT(own->is_known != NULL);
    const bool is_inside = scan_starts_with(file->path, "src/api/") ||
                           scan_starts_with(file->path, "modules/");
    if (!is_inside || !scan_ends_with(file->path, ".c")) return;
    scan_code_only(file->text, code);
    for (const char *line = code; line != NULL; line = scan_line_next(line)) {
        if (!scan_starts_with(line, result)) continue;
        static answers_bodies bodies;
        if (!body_find(line, &bodies.of[0])) continue;
        bodies.count = 1;
        bodies_helpers(&bodies, code);
        const char *at = line + strlen("blk_result ");
        char name[NAME_BYTES_MAX];
        name_copy(name, at, name_length(at));
        function_check(report, own, name, &bodies);
    }
}

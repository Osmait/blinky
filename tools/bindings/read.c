// Goes over a header, line by line.
#include "bindings.h"

#include "base/assert.h"

#include <ctype.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define COUNT(list) (sizeof(list) / sizeof((list)[0]))
#define STATEMENT_MAX 4096U
#define VALUE_MAX 256U

typedef struct reader {
    const char *start;
    const char *at;
    bind_item *items;
    uint32_t count;
    uint32_t items_max;
    char comment[BIND_COMMENT_MAX]; // The one just before.
    size_t comment_bytes;
} reader;

static bool starts(const char *text, const char *prefix) {
    return strncmp(text, prefix, strlen(prefix)) == 0;
}

static const char *line_next(const char *text) {
    const char *end = &text[strcspn(text, "\n")];
    return *end == '\n' ? &end[1] : end;
}

static size_t word_bytes(const char *text) {
    size_t at = 0;
    while (isalnum((unsigned char)text[at]) != 0 || text[at] == '_') at += 1;
    return at;
}

static const char *blanks_skip(const char *text) {
    return &text[strspn(text, " ")];
}

static void name_copy(char *to, const char *from, size_t bytes) {
    if (bytes == 0 || bytes >= BIND_NAME_MAX) bind_stop("a name that is not known", from);
    (void)memcpy(to, from, bytes);
    to[bytes] = '\0';
}

// Comments ----------------------------------------------------------------------------------------

static void comment_take(reader *self, const char *text) {
    BK_ASSERT(starts(text, "//"));
    text = &text[2];
    text = &text[*text == ' ' ? 1 : 0];
    const size_t bytes = strcspn(text, "\n");
    if (bytes > 5 && memcmp(&text[bytes - 5U], "-----", 5) == 0) return; // The title of a part.
    if (self->comment_bytes + bytes + 2U >= sizeof(self->comment)) {
        bind_stop("a comment is too long", text);
    }
    (void)memcpy(&self->comment[self->comment_bytes], text, bytes);
    self->comment_bytes += bytes;
    self->comment[self->comment_bytes] = '\n';
    self->comment_bytes += 1;
    self->comment[self->comment_bytes] = '\0';
}

// The one after something in its line, and what is just below it, in the same column. Answers where
// the next thing starts.
static const char *comment_after(reader *self, const char *at) {
    const char *line = at;
    while (line > self->start && line[-1] != '\n') line -= 1;
    const ptrdiff_t column = at - line;
    BK_ASSERT(column > 0);
    do {
        comment_take(self, at);
        line = line_next(at);
        at = blanks_skip(line);
    } while (starts(at, "//") && at - line == column);
    return line;
}

static const char *comment_keep(reader *self) {
    char *kept = malloc(self->comment_bytes + 1U);
    if (kept == NULL) bind_stop("there is no memory", "");
    (void)memcpy(kept, self->comment, self->comment_bytes);
    kept[self->comment_bytes] = '\0';
    self->comment_bytes = 0;
    return kept;
}

static bind_item *item_new(reader *self, bind_kind kind) {
    if (self->count == self->items_max) bind_stop("too many declarations", self->at);
    bind_item *item = &self->items[self->count];
    self->count += 1;
    *item = (bind_item){.kind = kind};
    return item;
}

// Numbers -----------------------------------------------------------------------------------------

static int64_t number_of(const reader *self, const char *name, size_t bytes) {
    if (isdigit((unsigned char)*name) != 0) {
        char *end = NULL;
        const long long number = strtoll(name, &end, 0);
        const size_t digits = (size_t)(end - name);
        if (digits != bytes && (digits + 1U != bytes || *end != 'U')) {
            bind_stop("a number that is not known", name);
        }
        return number;
    }
    if (bytes == strlen("UINT32_MAX") && starts(name, "UINT32_MAX")) return UINT32_MAX;
    for (uint32_t index = 0; index < self->count; index += 1) {
        const bind_item *item = &self->items[index];
        if (item->kind != BIND_NUMBER || strlen(item->name) != bytes) continue;
        if (memcmp(item->name, name, bytes) == 0) return item->number;
    }
    bind_stop("a number that is not known", name);
}

// Sums of products, which is all that the headers have, and one bracket around it.
static int64_t value_of(const reader *self, const char *value) {
    int64_t sum = 0;
    int64_t product = 1;
    int64_t sign = 1;
    bool has_number = false;
    for (const char *at = value; *at != '\0';) {
        const size_t bytes = word_bytes(at);
        if (bytes > 0) {
            if (has_number) bind_stop("a number that is not known", value);
            product *= number_of(self, at, bytes);
            has_number = true;
            at += bytes;
            continue;
        }
        if (*at == '-' && !has_number) {
            sign = -sign;
        } else if (*at == '*' && has_number) {
            has_number = false;
        } else if (*at == '+' && has_number) {
            sum += sign * product;
            product = 1;
            sign = 1;
            has_number = false;
        } else if (strchr("() ", *at) == NULL) {
            bind_stop("a number that is not known", value);
        }
        at += 1;
    }
    if (!has_number) bind_stop("a number that is not known", value);
    return sum + sign * product;
}

// `#define NAME VALUE // comment`, whose value may go on in the next line.
static void define_read(reader *self) {
    char name[BIND_NAME_MAX];
    char value[VALUE_MAX] = "";
    size_t used = 0;
    const char *at = &self->at[strlen("#define ")];
    const size_t name_bytes = word_bytes(at);
    name_copy(name, at, name_bytes);
    at += name_bytes;
    if (*at == '(') bind_stop("a macro with arguments", name);
    while (*at != '\n' && *at != '\0' && !starts(at, "//")) {
        if (starts(at, "\\\n")) at += 1;
        const bool is_blank = isspace((unsigned char)*at) != 0;
        if (used + 1U >= sizeof(value)) bind_stop("a number is too long", name);
        if (!is_blank || used > 0) {
            value[used] = is_blank ? ' ' : *at;
            used += 1;
        }
        at += 1;
    }
    while (used > 0 && value[used - 1U] == ' ') used -= 1;
    value[used] = '\0';
    self->at = starts(at, "//") ? comment_after(self, at) : line_next(at);
    if (used == 0) return; // Only the guard of a header.
    const int64_t number = value_of(self, value);
    bind_item *item = item_new(self, BIND_NUMBER);
    (void)memcpy(item->name, name, sizeof(name));
    item->number = number;
    item->comment = comment_keep(self);
}

// Variables ---------------------------------------------------------------------------------------

static const char *const_skip(const char *text) {
    text = blanks_skip(text);
    return word_bytes(text) == 5U && starts(text, "const") ? blanks_skip(&text[5]) : text;
}

// `const blk_grammar *const *grammars`, up to `end`, which is after its last letter.
static bind_variable variable_read(const reader *self, const char *text, const char *end) {
    bind_variable read = {.pointers = 0};
    const char *at = const_skip(text);
    const size_t base_bytes = word_bytes(at);
    name_copy(read.base, at, base_bytes);
    at = blanks_skip(&at[base_bytes]);
    while (at < end && *at == '*') {
        read.pointers += 1;
        at = const_skip(&at[1]);
    }
    if (at >= end) return read;
    const size_t name_bytes = word_bytes(at);
    name_copy(read.name, at, name_bytes);
    at += name_bytes;
    if (at >= end) return read;
    const size_t left = (size_t)(end - at);
    if (left < 2U || *at != '[' || at[left - 1U] != ']') {
        bind_stop("a variable that is not known", text);
    }
    const int64_t list = number_of(self, &at[1], left - 2U);
    if (list <= 0 || list > UINT16_MAX) bind_stop("a list that is not known", text);
    read.list = (uint32_t)list;
    return read;
}

// Up to its `;`, in one line and with single spaces, and without its comments, as the ones of the
// arguments of a function.
static void statement_read(reader *self, char *to) {
    size_t used = 0;
    for (; *self->at != ';'; self->at += 1) {
        if (starts(self->at, "//")) self->at += strcspn(self->at, "\n");
        if (*self->at == '\0' || *self->at == '{' || used + 1U >= STATEMENT_MAX) {
            bind_stop("a declaration that is not known", to);
        }
        const bool is_blank = isspace((unsigned char)*self->at) != 0;
        if (is_blank && used > 0 && strchr(" (", to[used - 1U]) != NULL) continue;
        to[used] = is_blank ? ' ' : *self->at;
        used += 1;
        to[used] = '\0';
    }
    self->at += 1;
}

// `(void *context, uint32_t line)`. In C a list as an argument is a pointer to its first one.
static void arguments_read(const reader *self, bind_item *item, const char *text) {
    BK_ASSERT(*text == '(');
    if (strcmp(text, "(void)") == 0) return;
    for (const char *at = text; *at != ')';) {
        const char *start = blanks_skip(&at[1]);
        at = &start[strcspn(start, ",()")];
        if (*at == '(' || *at == '\0') bind_stop("a function as an argument", text);
        if (item->fields_count == BIND_FIELDS_MAX) bind_stop("too many arguments", text);
        bind_variable *argument = &item->fields[item->fields_count];
        *argument = variable_read(self, start, at);
        item->fields_count += 1;
        if (argument->name[0] == '\0') bind_stop("an argument without a name", text);
        if (argument->list > 0) argument->pointers += 1;
        argument->list = 0;
    }
}

// Declarations ------------------------------------------------------------------------------------

static const char *line_end_after(reader *self, const char *after) {
    after = blanks_skip(after);
    return starts(after, "//") ? comment_after(self, after) : line_next(after);
}

static void field_read(reader *self, bind_item *item) {
    char text[STATEMENT_MAX] = "";
    statement_read(self, text);
    self->at = line_end_after(self, self->at);
    if (item->fields_count == BIND_FIELDS_MAX) bind_stop("too many fields", item->name);
    bind_variable *field = &item->fields[item->fields_count];
    item->fields_count += 1;
    const char *function = strstr(text, "(*");
    if (function == NULL) {
        *field = variable_read(self, text, &text[strlen(text)]);
        if (field->name[0] == '\0') bind_stop("a field without a name", text);
        return;
    }
    *field = (bind_variable){.pointers = 0};
    name_copy(field->name, &function[2], word_bytes(&function[2]));
}

static void struct_read(reader *self) {
    const char *name = &self->at[strlen("typedef struct ")];
    const size_t name_bytes = word_bytes(name);
    const bool is_opaque = name[name_bytes + 1U] != '{';
    bind_item *item = item_new(self, is_opaque ? BIND_OPAQUE : BIND_STRUCT);
    name_copy(item->name, name, name_bytes);
    item->comment = comment_keep(self);
    self->at = line_next(self->at);
    if (is_opaque) return;
    while (*self->at != '}') {
        self->at = blanks_skip(self->at);
        if (*self->at == '\0') bind_stop("a struct does not end", item->name);
        if (*self->at == '\n') {
            self->at += 1;
        } else if (starts(self->at, "//")) {
            self->at = line_next(self->at);
        } else {
            field_read(self, item);
        }
    }
    self->comment_bytes = 0;
    self->at = line_next(self->at);
}

// `typedef int32_t blk_result;` or the type of a function.
static void typedef_read(reader *self) {
    char text[STATEMENT_MAX] = "";
    self->at += strlen("typedef ");
    statement_read(self, text);
    self->at = line_next(self->at);
    char *function = strstr(text, "(*");
    bind_item *item = item_new(self, function == NULL ? BIND_ALIAS : BIND_CALLBACK);
    item->comment = comment_keep(self);
    if (function == NULL) {
        item->answer = variable_read(self, text, &text[strlen(text)]);
        name_copy(item->name, item->answer.name, strlen(item->answer.name));
        return;
    }
    const size_t name_bytes = word_bytes(&function[2]);
    name_copy(item->name, &function[2], name_bytes);
    item->answer = variable_read(self, text, function);
    arguments_read(self, item, &function[name_bytes + 3U]);
}

static void function_read(reader *self) {
    char text[STATEMENT_MAX] = "";
    statement_read(self, text);
    self->at = line_next(self->at);
    const char *arguments = strchr(text, '(');
    if (arguments == NULL) bind_stop("a declaration that is not known", text);
    bind_item *item = item_new(self, BIND_FUNCTION);
    item->comment = comment_keep(self);
    item->answer = variable_read(self, text, arguments);
    name_copy(item->name, item->answer.name, strlen(item->answer.name));
    item->answer.name[0] = '\0';
    arguments_read(self, item, arguments);
}

// The rest of what the preprocessor has there: guards, and what is only for C++.
static void directive_read(reader *self) {
    static const char *const known[] = {"#pragma once", "#ifndef BLINKY_", "#ifdef BLK_UNSTABLE",
        "#endif", "#include <stdint.h>", "#include \"blinky.h\"", "#include <blinky.h>",
        "#if defined(BLK_UNSTABLE) && "};
    self->comment_bytes = 0;
    if (starts(self->at, "#ifdef __cplusplus")) {
        const char *end = strstr(self->at, "#endif");
        if (end == NULL) bind_stop("a condition does not end", self->at);
        self->at = line_next(end);
        return;
    }
    for (size_t index = 0; index < COUNT(known); index += 1) {
        if (!starts(self->at, known[index])) continue;
        self->at = line_next(self->at);
        return;
    }
    bind_stop("a line that is not known", self->at);
}

static void thing_read(reader *self) {
    if (*self->at == '\n') {
        self->comment_bytes = 0;
        self->at += 1;
    } else if (starts(self->at, "//")) {
        comment_take(self, self->at);
        self->at = line_next(self->at);
    } else if (starts(self->at, "#define ")) {
        define_read(self);
    } else if (*self->at == '#') {
        directive_read(self);
    } else if (starts(self->at, "typedef struct ")) {
        struct_read(self);
    } else if (starts(self->at, "typedef ")) {
        typedef_read(self);
    } else {
        function_read(self);
    }
}

uint32_t bind_read(const char *header, bind_item *items, uint32_t count, uint32_t items_max) {
    static reader read;
    BK_ASSERT(header != NULL);
    BK_ASSERT(count <= items_max);
    read = (reader){
        .start = header, .at = header, .items = items, .count = count, .items_max = items_max};
    while (*read.at != '\0') thing_read(&read);
    return read.count;
}

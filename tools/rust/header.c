// Goes over a header, line by line, and writes what each thing is in Rust with its comment.
#include "rust.h"

#include "base/assert.h"

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define COMMANDS "BLK_DO_"

// Where it is.
typedef struct reader {
    const char *start;
    const char *at;
    rust_output *to;
    rust_output *layout;
    rust_output *numbers;
    char comment[RUST_LINE_BYTES_MAX * 4U]; // The one just before, line by line.
    size_t comment_bytes;
} reader;

static bool starts(const char *text, const char *prefix) {
    return strncmp(text, prefix, strlen(prefix)) == 0;
}

static size_t line_bytes(const char *text) {
    return strcspn(text, "\n");
}

static const char *line_next(const char *text) {
    const char *end = &text[line_bytes(text)];
    return *end == '\n' ? &end[1] : end;
}

// Comments ----------------------------------------------------------------------------------------

static void comment_take(reader *self, const char *text, size_t bytes) {
    BK_ASSERT(starts(text, "//"));
    BK_ASSERT(bytes >= 2);
    text += 2;
    bytes -= 2U;
    while (bytes > 0 && text[bytes - 1U] == ' ') bytes -= 1;
    if (bytes > 5 && memcmp(&text[bytes - 5U], "-----", 5) == 0) return; // The title of a part.
    if (self->comment_bytes + bytes + 1U >= sizeof(self->comment)) {
        rust_stop("a comment is too long", text);
    }
    (void)memcpy(&self->comment[self->comment_bytes], text, bytes);
    self->comment_bytes += bytes;
    self->comment[self->comment_bytes] = '\n';
    self->comment_bytes += 1;
}

// One line of it. What Markdown would take as a link or as HTML is written as it is.
static void comment_add_line(
    rust_output *to, const char *text, const char *indent, const char *special, bool *is_code) {
    BK_ASSERT(text != NULL);
    BK_ASSERT(is_code != NULL);
    rust_add(to, indent);
    rust_add(to, "///");
    const size_t bytes = line_bytes(text);
    const bool has_code = strchr(special, '`') == NULL;
    for (size_t at = 0; at < bytes; at += 1) {
        if (has_code && text[at] == '`') *is_code = !*is_code;
        if (!*is_code && strchr(special, text[at]) != NULL) rust_add(to, "\\");
        rust_add_bytes(to, &text[at], 1);
    }
    rust_add(to, "\n");
}

static void comment_write(reader *self, rust_output *to, const char *indent) {
    bool is_code = false;
    uint32_t marks = 0;
    BK_ASSERT(self->comment_bytes < sizeof(self->comment));
    self->comment[self->comment_bytes] = '\0';
    for (size_t at = 0; at < self->comment_bytes; at += 1) marks += self->comment[at] == '`';
    for (const char *line = self->comment; *line != '\0'; line = line_next(line)) {
        // One that speaks of that mark itself has no pieces of code.
        const char *special = marks % 2U != 0 ? "<>[]`" : "<>[]";
        comment_add_line(to, line, indent, special, &is_code);
    }
}

static void comment_add(reader *self, const char *indent) {
    comment_write(self, self->to, indent);
    self->comment_bytes = 0;
}

// The one after something in its line, and what is just below it, in the same column. Answers where
// the next thing starts.
static const char *comment_after(reader *self, const char *at) {
    const char *line = at;
    BK_ASSERT(starts(at, "//"));
    while (line > self->start && line[-1] != '\n') line -= 1;
    const size_t column = (size_t)(at - line);
    BK_ASSERT(column > 0);
    do {
        comment_take(self, at, line_bytes(at));
        line = line_next(at);
        at = &line[strspn(line, " ")];
    } while (starts(at, "//") && (size_t)(at - line) == column);
    return line;
}

// Numbers -----------------------------------------------------------------------------------------

// `WORD_LEFT` as `WordLeft`.
static void command_name_add(rust_output *to, const char *name) {
    bool is_first = true;
    BK_ASSERT(*name != '\0');
    BK_ASSERT(*name != '_');
    for (; *name != '\0'; name += 1) {
        // Without `tolower`, which is a macro of itself in some libc.
        const bool is_small = !is_first && *name >= 'A' && *name <= 'Z';
        const char letter = is_small ? (char)(*name - 'A' + 'a') : *name;
        is_first = *name == '_';
        if (!is_first) rust_add_bytes(to, &letter, 1);
    }
}

static void command_add(reader *self, rust_output *commands, const char *name, const char *value) {
    BK_ASSERT(starts(name, COMMANDS));
    BK_ASSERT(isdigit((unsigned char)*value) != 0);
    comment_write(self, commands, "    ");
    rust_add(commands, "    ");
    command_name_add(commands, &name[strlen(COMMANDS)]);
    rust_add(commands, " = ");
    rust_add_bytes(commands, value, strcspn(value, "U"));
    rust_add(commands, ",\n");
}

void rust_commands_end(rust_output *self) {
    BK_ASSERT(self != NULL);
    BK_ASSERT(self->used > 0);
    rust_add(self,
        "\nimpl Do {\n    /// The one of a `BLK_DO_...`, or `None` if there is none.\n"
        "    pub fn from_number(number: u32) -> Option<Do> {\n        const ALL: &[Do] = &[\n");
    // Each name is what is before its ` = `, in a line that is not a comment.
    for (const char *line = strstr(self->text, "pub enum Do {"); line != NULL;) {
        line = line_next(line);
        if (*line == '}' || *line == '\0') break;
        if (starts(line, "    ///")) continue;
        const char *name = &line[strspn(line, " ")];
        const size_t bytes = strcspn(name, " ");
        char copy[64];
        if (bytes >= sizeof(copy)) rust_stop("a name is too long", name);
        (void)memcpy(copy, name, bytes);
        copy[bytes] = '\0';
        rust_add(self, "            Do::");
        rust_add(self, copy);
        rust_add(self, ",\n");
    }
    rust_add(self, "        ];\n        ALL.get(number as usize).copied().filter(|one| *one as u32 "
                   "== number)\n    }\n}\n");
}

// `#define NAME VALUE // comment`, whose value may go on in the next line.
static void define_read(reader *self, rust_output *commands) {
    char name[128];
    char value[256];
    size_t used = 0;
    const char *at = &self->at[strlen("#define ")];
    const size_t name_bytes = strcspn(at, " \n(");
    if (name_bytes >= sizeof(name)) rust_stop("a name is too long", at);
    (void)memcpy(name, at, name_bytes);
    name[name_bytes] = '\0';
    at += name_bytes;
    if (*at == '(') rust_stop("a macro with arguments", name);
    while (*at != '\n' && *at != '\0' && !starts(at, "//")) {
        if (starts(at, "\\\n")) at += 2;
        const bool is_blank = isspace((unsigned char)*at) != 0;
        const bool is_kept = !is_blank || (used > 0 && value[used - 1U] != ' ');
        if (used + 1U >= sizeof(value)) rust_stop("a number is too long", name);
        if (is_kept) {
            value[used] = is_blank ? ' ' : *at;
            used += 1;
        }
        at += 1;
    }
    while (used > 0 && value[used - 1U] == ' ') used -= 1;
    value[used] = '\0';
    self->at = starts(at, "//") ? comment_after(self, at) : line_next(at);
    if (used == 0) return; // Only the guard of a header.
    if (commands != NULL && starts(name, COMMANDS)) command_add(self, commands, name, value);
    comment_add(self, "");
    rust_add_number(self->to, name, value);
    rust_add(self->numbers, "    (\"");
    rust_add(self->numbers, name);
    rust_add(self->numbers, "\", ");
    rust_add(self->numbers, name);
    rust_add(self->numbers, " as i64),\n");
}

// Structs -----------------------------------------------------------------------------------------

// The name of a field: the last word, or the one of a function.
static const char *field_name(const char *field, size_t bytes, size_t *name_bytes) {
    const char *function = memchr(field, '(', bytes);
    const char *list = memchr(field, '[', bytes);
    const char *end = list == NULL ? &field[bytes] : list;
    if (function != NULL) {
        *name_bytes = strcspn(&function[2], ")");
        return &function[2];
    }
    const char *start = end;
    while (start > field && (isalnum((unsigned char)start[-1]) != 0 || start[-1] == '_'))
        start -= 1;
    *name_bytes = (size_t)(end - start);
    BK_ASSERT(*name_bytes > 0);
    return start;
}

static void field_add(reader *self, const char *field, size_t bytes) {
    BK_ASSERT(bytes > 0);
    BK_ASSERT(field[bytes] == ';');
    comment_add(self, "    ");
    rust_add(self->to, "    pub ");
    rust_add_variable(self->to, field, bytes);
    rust_add(self->to, ",\n");
    size_t name_bytes = 0;
    const char *name = field_name(field, bytes, &name_bytes);
    rust_add(self->layout, "        (\"");
    rust_add_bytes(self->layout, name, name_bytes);
    rust_add(self->layout, "\", offset_of!(@, ");
    rust_add_name(self->layout, name, name_bytes);
    rust_add(self->layout, ")),\n");
}

// The fields, and what goes after them. Answers whether the first one is `size`.
static bool fields_read(reader *self) {
    bool has_size = false;
    bool is_first = true;
    while (*self->at != '}') {
        if (*self->at == '\0') rust_stop("a struct does not end", "");
        self->at += strspn(self->at, " ");
        if (starts(self->at, "//")) {
            comment_take(self, self->at, line_bytes(self->at));
            self->at = line_next(self->at);
            continue;
        }
        const char *field = self->at;
        const size_t bytes = strcspn(field, ";");
        if (memchr(field, '{', bytes) != NULL) rust_stop("a struct inside of another", field);
        const char *after = &field[bytes + 1U];
        after += strspn(after, " ");
        self->at = starts(after, "//") ? comment_after(self, after) : line_next(after);
        if (is_first) has_size = starts(field, "uint32_t size;");
        is_first = false;
        field_add(self, field, bytes);
    }
    return has_size;
}

static void struct_read(reader *self) {
    static rust_output layout;
    char name[128];
    const char *start = &self->at[strlen("typedef struct ")];
    const size_t name_bytes = strcspn(start, " ");
    if (name_bytes >= sizeof(name)) rust_stop("a name is too long", start);
    (void)memcpy(name, start, name_bytes);
    name[name_bytes] = '\0';
    comment_add(self, "");
    if (start[name_bytes + 1U] != '{') { // Nobody outside knows what it has.
        rust_add(self->to, "#[repr(C)]\npub struct ");
        rust_add(self->to, name);
        rust_add(self->to, " {\n    _inside: [u8; 0],\n    _alone: Alone,\n}\n");
        self->at = line_next(self->at);
        return;
    }
    rust_add(self->to, "#[repr(C)]\n#[derive(Clone, Copy, Debug)]\npub struct ");
    rust_add(self->to, name);
    rust_add(self->to, " {\n");
    rust_output *all = self->layout;
    layout.used = 0;
    layout.text[0] = '\0';
    self->layout = &layout;
    self->at = line_next(self->at);
    const bool has_size = fields_read(self);
    self->layout = all;
    self->at = line_next(self->at);
    rust_add(self->to, has_size ? "}\nsized!(" : "}\nplain!(");
    rust_add(self->to, name);
    rust_add(self->to, ");\n");
    rust_add(all, "    (\"");
    rust_add(all, name);
    rust_add(all, "\", size_of::<");
    rust_add(all, name);
    rust_add(all, ">(), &[\n");
    for (const char *at = layout.text; *at != '\0'; at += 1) {
        if (*at == '@') {
            rust_add(all, name);
        } else {
            rust_add_bytes(all, at, 1);
        }
    }
    rust_add(all, "    ]),\n");
}

// Functions ---------------------------------------------------------------------------------------

// Up to its `;`, in one line and with single spaces.
static size_t statement_read(reader *self, char *to, size_t to_bytes) {
    size_t used = 0;
    BK_ASSERT(to_bytes > 1);
    for (; *self->at != ';'; self->at += 1) {
        if (*self->at == '\0' || *self->at == '{' || used + 1U >= to_bytes) {
            rust_stop("a declaration that is not known", to);
        }
        const bool is_blank = isspace((unsigned char)*self->at) != 0;
        if (is_blank && used > 0 && strchr(" (", to[used - 1U]) != NULL) continue;
        to[used] = is_blank ? ' ' : *self->at;
        used += 1;
        to[used] = '\0';
    }
    BK_ASSERT(*self->at == ';');
    self->at = line_next(self->at);
    return used;
}

static void function_add(rust_output *to, const char *text, size_t bytes, const char *indent) {
    const char *arguments = memchr(text, '(', bytes);
    if (arguments == NULL) rust_stop("a declaration that is not known", text);
    size_t name_bytes = 0;
    const char *name = field_name(text, (size_t)(arguments - text), &name_bytes);
    rust_add(to, indent);
    rust_add(to, "pub fn ");
    rust_add_bytes(to, name, name_bytes);
    rust_add_arguments(to, arguments, bytes - (size_t)(arguments - text));
    rust_add_answer(to, text, (size_t)(name - text));
    rust_add(to, ";\n");
}

// `typedef int32_t blk_result;` or a function.
static void typedef_read(reader *self) {
    static rust_output variable;
    char text[RUST_LINE_BYTES_MAX];
    self->at += strlen("typedef ");
    const size_t bytes = statement_read(self, text, sizeof(text));
    comment_add(self, "");
    // `name: type`, as a field.
    variable.used = 0;
    variable.text[0] = '\0';
    rust_add_variable(&variable, text, bytes);
    const char *type = strstr(variable.text, ": ");
    if (type == NULL) rust_stop("a type without a name", text);
    rust_add(self->to, "pub type ");
    rust_add_bytes(self->to, variable.text, (size_t)(type - variable.text));
    rust_add(self->to, " = ");
    rust_add(self->to, &type[2]);
    rust_add(self->to, ";\n");
}

static void function_read(reader *self) {
    char text[RUST_LINE_BYTES_MAX];
    const size_t bytes = statement_read(self, text, sizeof(text));
    rust_add(self->to, "extern \"C\" {\n");
    comment_add(self, "    ");
    function_add(self->to, text, bytes, "    ");
    rust_add(self->to, "}\n");
}

// The rest of what the preprocessor has there: guards, and what is only for C++.
static void directive_read(reader *self) {
    static const char *const known[] = {"#ifndef BLINKY_", "#ifdef BLK_UNSTABLE", "#endif",
        "#pragma once", "#include <stdint.h>", "#include \"blinky.h\"", "#include <blinky.h>",
        "#if defined(BLK_UNSTABLE) && "};
    self->comment_bytes = 0;
    if (starts(self->at, "#ifdef __cplusplus")) {
        const char *end = strstr(self->at, "#endif");
        if (end == NULL) rust_stop("a condition does not end", self->at);
        self->at = line_next(end);
        return;
    }
    for (size_t index = 0; index < sizeof(known) / sizeof(known[0]); index += 1) {
        if (!starts(self->at, known[index])) continue;
        self->at = line_next(self->at);
        return;
    }
    rust_stop("a line that is not known", self->at);
}

static void thing_read(reader *self, rust_output *commands) {
    BK_ASSERT(self->to != NULL);
    BK_ASSERT(*self->at != '\0');
    if (*self->at == '\n') {
        self->comment_bytes = 0;
        self->at += 1;
    } else if (starts(self->at, "//")) {
        comment_take(self, self->at, line_bytes(self->at));
        self->at = line_next(self->at);
    } else if (starts(self->at, "#define ")) {
        define_read(self, commands);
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

void rust_header(rust_output *self, rust_output *commands, const char *header) {
    static rust_output layout;
    static rust_output numbers;
    static reader read;
    BK_ASSERT(self != NULL);
    BK_ASSERT(header != NULL);
    layout.used = 0;
    layout.text[0] = '\0';
    numbers.used = 0;
    numbers.text[0] = '\0';
    read = (reader){
        .start = header, .at = header, .to = self, .layout = &layout, .numbers = &numbers};
    while (*read.at != '\0') thing_read(&read, commands);
    rust_add(self, "\n/// The size of each struct and the place of each field, for the tests.\n"
                   "#[doc(hidden)]\npub const LAYOUT: &[Layout] = &[\n");
    rust_add(self, layout.text);
    rust_add(self, "];\n\n/// Each number of the header, for the tests.\n"
                   "#[doc(hidden)]\npub const NUMBERS: &[(&str, i64)] = &[\n");
    rust_add(self, numbers.text);
    rust_add(self, "];\n");
}

// Grammars ----------------------------------------------------------------------------------------

#define GRAMMAR "const blk_grammar *blk_grammar_"

// The next one after `at`, or NULL. The ones that a language has inside have no feature of theirs.
static const char *grammar_next(const char *at, size_t *bytes) {
    BK_ASSERT(at != NULL);
    BK_ASSERT(bytes != NULL);
    at = strstr(at, GRAMMAR);
    if (at == NULL) return NULL;
    at += strlen(GRAMMAR);
    *bytes = strcspn(at, "(");
    return at;
}

static size_t feature_bytes(const char *name, size_t bytes) {
    static const char part[] = "_tag_";
    BK_ASSERT(bytes > 0);
    for (size_t at = 0; at + sizeof(part) <= bytes; at += 1) {
        if (starts(&name[at], part)) return at;
    }
    return bytes;
}

static void feature_add(rust_output *to, const char *name, size_t bytes) {
    rust_add(to, "#[cfg(feature = \"lang-");
    rust_add_bytes(to, name, feature_bytes(name, bytes));
    rust_add(to, "\")]\n");
}

void rust_grammars(rust_output *self, const char *header) {
    size_t bytes = 0;
    const char *name = grammar_next(header, &bytes);
    BK_ASSERT(name != NULL);
    rust_add(self, "extern \"C\" {\n");
    for (; name != NULL; name = grammar_next(name, &bytes)) {
        rust_add(self, "    ");
        feature_add(self, name, bytes);
        rust_add(self, "    pub fn blk_grammar_");
        rust_add_bytes(self, name, bytes);
        rust_add(self, "() -> *const blk_grammar;\n");
    }
    rust_add(self, "}\n\n/// The grammars that were compiled, one for each `lang-...` feature.\n"
                   "pub fn grammars() -> Vec<*const blk_grammar> {\n"
                   "    let all: &[unsafe extern \"C\" fn() -> *const blk_grammar] = &[\n");
    for (name = grammar_next(header, &bytes); name != NULL; name = grammar_next(name, &bytes)) {
        rust_add(self, "        ");
        feature_add(self, name, bytes);
        rust_add(self, "        blk_grammar_");
        rust_add_bytes(self, name, bytes);
        rust_add(self, ",\n");
    }
    rust_add(self, "    ];\n    // SAFETY: each one answers data that never changes.\n"
                   "    all.iter().map(|one| unsafe { one() }).collect()\n}\n");
}

void rust_features(rust_output *self, const char *header, bool is_sys) {
    size_t bytes = 0;
    BK_ASSERT(self != NULL);
    rust_add(self, "all-languages = [\n");
    const char *name = grammar_next(header, &bytes);
    BK_ASSERT(name != NULL);
    for (; name != NULL; name = grammar_next(name, &bytes)) {
        if (feature_bytes(name, bytes) < bytes) continue;
        rust_add(self, "    \"lang-");
        rust_add_bytes(self, name, bytes);
        rust_add(self, "\",\n");
    }
    rust_add(self, "]\n");
    for (name = grammar_next(header, &bytes); name != NULL; name = grammar_next(name, &bytes)) {
        if (feature_bytes(name, bytes) < bytes) continue;
        rust_add(self, "lang-");
        rust_add_bytes(self, name, bytes);
        rust_add(self, is_sys ? " = [" : " = [\"blinky-sys/lang-");
        if (!is_sys) rust_add_bytes(self, name, bytes);
        rust_add(self, is_sys ? "]\n" : "\"]\n");
    }
}

// A type or a number of C, as Rust writes it.
#include "rust.h"

#include "base/assert.h"

#include <ctype.h>
#include <stdint.h>
#include <string.h>

#define COUNT(list) (sizeof(list) / sizeof((list)[0]))

static bool is_word(char letter) {
    return isalnum((unsigned char)letter) != 0 || letter == '_';
}

static size_t word_bytes(const char *text, size_t bytes) {
    size_t at = 0;
    while (at < bytes && is_word(text[at])) at += 1;
    return at;
}

static bool is_same(const char *text, size_t bytes, const char *word) {
    BK_ASSERT(text != NULL);
    BK_ASSERT(word != NULL);
    return strlen(word) == bytes && memcmp(text, word, bytes) == 0;
}

void rust_add_name(rust_output *self, const char *name, size_t bytes) {
    static const char *const words[] = {"as", "async", "box", "do", "fn", "gen", "impl", "in",
        "let", "loop", "match", "mod", "move", "mut", "priv", "pub", "ref", "trait", "try", "type",
        "use", "where", "yield"};
    BK_ASSERT(bytes > 0);
    BK_ASSERT(isdigit((unsigned char)*name) == 0);
    for (size_t index = 0; index < COUNT(words); index += 1) {
        if (is_same(name, bytes, words[index])) rust_add(self, "r#");
    }
    rust_add_bytes(self, name, bytes);
}

static void add_base(rust_output *self, const char *name, size_t bytes) {
    static const char *const types[][2] = {{"uint8_t", "u8"}, {"uint16_t", "u16"},
        {"uint32_t", "u32"}, {"uint64_t", "u64"}, {"int32_t", "i32"}, {"int64_t", "i64"},
        {"double", "f64"}, {"char", "c_char"}, {"void", "c_void"}};
    BK_ASSERT(bytes > 0);
    BK_ASSERT(self->used > 0);
    for (size_t index = 0; index < COUNT(types); index += 1) {
        if (is_same(name, bytes, types[index][0])) {
            rust_add(self, types[index][1]);
            return;
        }
    }
    if (bytes < 4 || memcmp(name, "blk_", 4) != 0) rust_stop("a type that is not known", name);
    rust_add_bytes(self, name, bytes);
}

// The parts of `const blk_grammar *const *grammars`.
typedef struct variable {
    const char *base;
    size_t base_bytes;
    bool is_const[4];   // What each pointer goes to, from the base.
    bool is_const_last; // It or, in a list, each one of it.
    size_t pointers;
    const char *name;
    size_t name_bytes;
    const char *list; // How many it has, if it is a list.
    size_t list_bytes;
} variable;

static size_t blanks(const char *text, size_t at, size_t bytes) {
    while (at < bytes && isspace((unsigned char)text[at]) != 0) at += 1;
    return at;
}

// True if the next word is `const`, and then it goes after it.
static bool takes_const(const char *text, size_t *at, size_t bytes) {
    BK_ASSERT(*at <= bytes);
    BK_ASSERT(text != NULL);
    *at = blanks(text, *at, bytes);
    if (!is_same(&text[*at], word_bytes(&text[*at], bytes - *at), "const")) return false;
    *at = blanks(text, *at + strlen("const"), bytes);
    return true;
}

static void read_list(variable *self, const char *text, size_t at, size_t bytes) {
    BK_ASSERT(at <= bytes);
    if (at == bytes) return;
    if (text[at] != '[' || text[bytes - 1U] != ']') rust_stop("a variable that is not known", text);
    self->list = &text[at + 1U];
    self->list_bytes = bytes - at - 2U;
    BK_ASSERT(self->list_bytes > 0);
}

static variable read_variable(const char *text, size_t bytes) {
    variable self = {.pointers = 0};
    size_t at = 0;
    while (bytes > 0 && isspace((unsigned char)text[bytes - 1U]) != 0) bytes -= 1;
    bool is_const = takes_const(text, &at, bytes);
    self.base = &text[at];
    self.base_bytes = word_bytes(&text[at], bytes - at);
    if (self.base_bytes == 0) rust_stop("a type is missing", text);
    at = blanks(text, at + self.base_bytes, bytes);
    while (at < bytes && text[at] == '*') {
        if (self.pointers == COUNT(self.is_const)) rust_stop("too many pointers", text);
        self.is_const[self.pointers] = is_const;
        self.pointers += 1;
        at += 1;
        is_const = takes_const(text, &at, bytes);
    }
    self.is_const_last = is_const;
    self.name = &text[at];
    self.name_bytes = word_bytes(&text[at], bytes - at);
    read_list(&self, text, blanks(text, at + self.name_bytes, bytes), bytes);
    return self;
}

static void add_type(rust_output *self, const variable *read) {
    BK_ASSERT(read->base_bytes > 0);
    BK_ASSERT(read->pointers <= COUNT(read->is_const));
    if (read->list != NULL) rust_add(self, "[");
    for (size_t index = read->pointers; index > 0; index -= 1) {
        rust_add(self, read->is_const[index - 1U] ? "*const " : "*mut ");
    }
    add_base(self, read->base, read->base_bytes);
    if (read->list == NULL) return;
    rust_add(self, "; ");
    rust_add_bytes(self, read->list, read->list_bytes);
    const bool is_number = isdigit((unsigned char)*read->list) != 0;
    rust_add(self, is_number ? "]" : " as usize]");
}

// `void *(*allocate)(void *context)`: the first bracket opens its name.
static bool add_function(rust_output *self, const char *text, size_t bytes) {
    const char *name = memchr(text, '(', bytes);
    if (name == NULL) return false;
    const size_t before = (size_t)(name - text);
    if (before + 3U > bytes || name[1] != '*') rust_stop("a variable that is not known", text);
    const size_t name_bytes = word_bytes(&name[2], bytes - before - 2U);
    const char *arguments = &name[2U + name_bytes];
    if (arguments[0] != ')' || arguments[1] != '(') rust_stop("a function that is not known", text);
    arguments += 1;
    if (name_bytes > 0) {
        rust_add_name(self, &name[2], name_bytes);
        rust_add(self, ": ");
    }
    rust_add(self, "Option<unsafe extern \"C\" fn");
    BK_ASSERT(arguments < &text[bytes]);
    const char *end = memchr(arguments, ')', (size_t)(&text[bytes] - arguments));
    if (end == NULL) rust_stop("a function that does not end", text);
    rust_add_arguments(self, arguments, (size_t)(end - arguments) + 1U);
    rust_add_answer(self, text, before);
    rust_add(self, ">");
    return true;
}

void rust_add_variable(rust_output *self, const char *text, size_t bytes) {
    BK_ASSERT(bytes > 0);
    BK_ASSERT(text != NULL);
    if (add_function(self, text, bytes)) return;
    const variable read = read_variable(text, bytes);
    if (read.name_bytes > 0) {
        rust_add_name(self, read.name, read.name_bytes);
        rust_add(self, ": ");
    }
    add_type(self, &read);
}

// In C a list as an argument is a pointer to its first one.
static void add_argument(rust_output *self, const char *text, size_t bytes) {
    variable read = read_variable(text, bytes);
    if (read.name_bytes == 0) rust_stop("an argument without a name", text);
    if (read.list != NULL) {
        if (read.pointers == COUNT(read.is_const)) rust_stop("too many pointers", text);
        read.is_const[read.pointers] = read.is_const_last;
        read.pointers += 1;
        read.list = NULL;
    }
    rust_add_name(self, read.name, read.name_bytes);
    rust_add(self, ": ");
    add_type(self, &read);
}

void rust_add_answer(rust_output *self, const char *text, size_t bytes) {
    const variable read = read_variable(text, bytes);
    BK_ASSERT(read.list == NULL);
    if (read.pointers == 0 && is_same(read.base, read.base_bytes, "void")) return;
    rust_add(self, " -> ");
    add_type(self, &read);
}

void rust_add_arguments(rust_output *self, const char *text, size_t bytes) {
    BK_ASSERT(text[0] == '(');
    BK_ASSERT(text[bytes - 1U] == ')');
    rust_add(self, "(");
    const bool is_empty = is_same(text, bytes, "(void)");
    size_t start = 1;
    for (size_t at = 1; at < bytes && !is_empty; at += 1) {
        if (text[at] == '(') rust_stop("a function as an argument", text);
        if (text[at] != ',' && text[at] != ')') continue;
        if (start > 1) rust_add(self, ", ");
        start = blanks(text, start, at);
        add_argument(self, &text[start], at - start);
        start = at + 1U;
    }
    rust_add(self, ")");
}

// Numbers -----------------------------------------------------------------------------------------

// Whether the first bracket closes in the last letter, so that both can go.
static bool is_inside_one(const char *value, size_t bytes) {
    uint32_t depth = 0;
    BK_ASSERT(bytes > 0);
    for (size_t at = 0; at < bytes; at += 1) {
        if (value[at] == '(') depth += 1;
        if (value[at] == ')') depth -= 1;
        if (depth == 0) return at > 0 && at + 1U == bytes;
    }
    return false;
}

static size_t add_part(rust_output *self, const char *value, size_t bytes) {
    size_t length = word_bytes(value, bytes);
    if (length == 0) {
        if (strchr("()+*|- ", *value) == NULL) rust_stop("a number that is not known", value);
        rust_add_bytes(self, value, 1);
        return 1;
    }
    const bool is_number = isdigit((unsigned char)*value) != 0;
    if (is_same(value, length, "UINT32_MAX")) {
        rust_add(self, "u32::MAX");
    } else if (is_number && value[length - 1U] == 'U') {
        rust_add_bytes(self, value, length - 1U);
    } else if (is_number || strncmp(value, "BLK_", 4) == 0) {
        rust_add_bytes(self, value, length);
    } else {
        rust_stop("a number that is not known", value);
    }
    BK_ASSERT(length > 0);
    return length;
}

void rust_add_number(rust_output *self, const char *name, const char *value) {
    size_t bytes = strlen(value);
    if (bytes == 0) rust_stop("a name without a number", name);
    if (is_inside_one(value, bytes)) {
        value += 1;
        bytes -= 2U;
    }
    // Results are the only ones with a sign.
    const bool is_result = *value == '-' || strcmp(name, "BLK_OK") == 0;
    rust_add(self, "pub const ");
    rust_add(self, name);
    rust_add(self, is_result ? ": blk_result = " : ": u32 = ");
    for (size_t at = 0; at < bytes;) at += add_part(self, &value[at], bytes - at);
    rust_add(self, ";\n");
}

// The declarations of the headers in Python: all of them for `ctypes`, and the lists of numbers
// that an app says by their name.
#include "bindings.h"

#include "base/assert.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define COUNT(list) (sizeof(list) / sizeof((list)[0]))
#define INDENT "    "

// Types -------------------------------------------------------------------------------------------

static bool is_same(const char *a, const char *b) {
    return strcmp(a, b) == 0;
}

static const bind_item *item_of(const bind_item *items, uint32_t count, const char *name) {
    for (uint32_t index = 0; index < count; index += 1) {
        if (is_same(items[index].name, name)) return &items[index];
    }
    bind_stop("a type that is not known", name);
}

static const char *base_of(const char *name) {
    static const char *const types[][2] = {{"uint8_t", "c_uint8"}, {"uint16_t", "c_uint16"},
        {"uint32_t", "c_uint32"}, {"uint64_t", "c_uint64"}, {"int32_t", "c_int32"},
        {"int64_t", "c_int64"}, {"char", "c_char"}, {"double", "c_double"}};
    for (size_t index = 0; index < COUNT(types); index += 1) {
        if (is_same(name, types[index][0])) return types[index][1];
    }
    return NULL;
}

// A pointer to one struct is `POINTER(blk_x)`, which takes `byref` and nothing else, so that nobody
// gives a struct for another one. The ones that only the core knows, letters and pointers to
// pointers are addresses.
static void type_add(
    bind_output *to, const bind_item *items, uint32_t count, const bind_variable *variable) {
    const char *base = base_of(variable->base);
    if (variable->base[0] == '\0') { // A function in a struct.
        bind_add(to, "c_void_p");
        return;
    }
    if (is_same(variable->base, "void")) {
        bind_add(to, variable->pointers == 0 ? "None" : "c_void_p");
        return;
    }
    const bind_item *item = base == NULL ? item_of(items, count, variable->base) : NULL;
    const bool is_letters = is_same(variable->base, "uint8_t") || is_same(variable->base, "char");
    const bool is_hidden = item != NULL && item->kind == BIND_OPAQUE;
    if (variable->pointers == 0) {
        if (is_hidden) bind_stop("a struct that nobody knows", variable->name);
        bind_add(to, base == NULL ? variable->base : base);
        return;
    }
    const bool is_address = is_letters || is_hidden;
    if (variable->pointers == 1 && is_address) { // A `char *` ends in a zero, and a text does not.
        bind_add(to, is_same(variable->base, "char") ? "c_char_p" : "c_void_p");
        return;
    }
    bind_add(to, "POINTER(");
    const char *name = base == NULL ? variable->base : base;
    bind_add(to, is_address || variable->pointers > 1 ? "c_void_p" : name);
    bind_add(to, ")");
}

// Raw ---------------------------------------------------------------------------------------------

static void struct_add(
    bind_output *to, const bind_item *items, uint32_t count, const bind_item *item) {
    static const char *const words[] = {"from", "in", "is", "as", "pass", "def", "del", "with"};
    bind_add(to, "class ");
    bind_add(to, item->name);
    bind_add(to, "(_Struct):\n" INDENT "_fields_ = [\n");
    for (uint32_t index = 0; index < item->fields_count; index += 1) {
        const bind_variable *field = &item->fields[index];
        bool is_word = false;
        for (size_t at = 0; at < COUNT(words); at += 1) {
            is_word = is_word || is_same(field->name, words[at]);
        }
        bind_add(to, INDENT INDENT "(\"");
        bind_add(to, field->name);
        bind_add(to, is_word ? "_\", " : "\", ");
        type_add(to, items, count, field);
        if (field->list > 0) {
            bind_add(to, " * ");
            bind_add_number(to, field->list);
        }
        bind_add(to, "),\n");
    }
    bind_add(to, INDENT "]\n\n\n");
}

static void call_add(
    bind_output *to, const bind_item *items, uint32_t count, const bind_item *item) {
    const bool is_function = item->kind == BIND_FUNCTION;
    bind_add(to, item->name);
    bind_add(to, is_function ? " = _declare(\"" : " = CFUNCTYPE(");
    if (is_function) {
        bind_add(to, item->name);
        bind_add(to, "\", ");
    }
    type_add(to, items, count, &item->answer);
    for (uint32_t index = 0; index < item->fields_count; index += 1) {
        bind_add(to, ", ");
        type_add(to, items, count, &item->fields[index]);
    }
    bind_add(to, ")\n");
}

void bind_python_raw(bind_output *self, const bind_item *items, uint32_t count) {
    BK_ASSERT(items != NULL);
    BK_ASSERT(count > 0);
    for (uint32_t index = 0; index < count; index += 1) {
        const bind_item *item = &items[index];
        switch (item->kind) {
        case BIND_NUMBER:
            bind_add(self, item->name);
            bind_add(self, " = ");
            bind_add_number(self, item->number);
            bind_add(self, "\n");
            break;
        case BIND_STRUCT:
            struct_add(self, items, count, item);
            break;
        case BIND_ALIAS:
            bind_add(self, item->name);
            bind_add(self, " = ");
            type_add(self, items, count, &item->answer);
            bind_add(self, "\n");
            break;
        case BIND_CALLBACK:
        case BIND_FUNCTION:
            call_add(self, items, count, item);
            break;
        case BIND_OPAQUE:
            break;
        }
    }
}

// Names -------------------------------------------------------------------------------------------

typedef struct bind_list {
    const char *prefix;
    const char *name;
    const char *comment;
    bool is_flags;
} bind_list;

// The comment of an item in the line below it, which is where an editor looks for it.
static void comment_add(bind_output *to, const char *comment) {
    if (*comment == '\0') return;
    bind_add(to, INDENT "\"\"\"");
    for (const char *at = comment; *at != '\0'; at += 1) {
        const bool is_end = *at == '\n' && at[1] == '\0';
        if (*at == '"' || *at == '\\') bind_add(to, "\\");
        if (!is_end) bind_add_bytes(to, at, 1);
        if (*at == '\n' && !is_end && at[1] != '\n') bind_add(to, INDENT);
    }
    bind_add(to, "\"\"\"\n");
}

static void list_add(
    bind_output *to, const bind_item *items, uint32_t count, const bind_list *list) {
    const size_t prefix_bytes = strlen(list->prefix);
    uint32_t added = 0;
    bind_add(to, "\n\nclass ");
    bind_add(to, list->name);
    bind_add(to, list->is_flags ? "(IntFlag)" : "(IntEnum)");
    bind_add(to, ":\n" INDENT "\"\"\"");
    bind_add(to, list->comment);
    bind_add(to, "\"\"\"\n\n");
    for (uint32_t index = 0; index < count; index += 1) {
        const bind_item *item = &items[index];
        if (item->kind != BIND_NUMBER) continue;
        if (strncmp(item->name, list->prefix, prefix_bytes) != 0) continue;
        const char *name = &item->name[prefix_bytes];
        if (strncmp(name, "IS_", 3) == 0) continue; // A flag, and not one of the list.
        bind_add(to, INDENT);
        bind_add(to, name);
        bind_add(to, " = ");
        bind_add_number(to, item->number);
        bind_add(to, "\n");
        comment_add(to, item->comment);
        added += 1;
    }
    if (added == 0) bind_stop("a list without numbers", list->prefix);
}

void bind_python_names(bind_output *self, const bind_item *items, uint32_t count) {
    static const bind_list lists[] = {
        {"BLK_DO_", "Do", "The commands of an editor. The comment names the one of Monaco.", false},
        {"BLK_HOW_", "How", "What changes in a command.", true},
        {"BLK_WORD_", "Word", "What a command of words takes as one.", false},
        {"BLK_CASE_", "Case", "What `Do.CASE` writes.", false},
        {"BLK_COMMENT_", "Comment", "What `Do.LINE_COMMENT` does.", false},
        {"BLK_REVEAL_", "Reveal", "Where a place is left on the screen.", false},
        {"BLK_ENCODING_", "Encoding", "What a column counts.", false},
        {"BLK_WRAP_INDENT_", "WrapIndent", "Where a line that wraps goes on.", false},
        {"BLK_SETTING_", "Setting", "The settings of an editor that are on or off.", true},
        {"BLK_INDENT_", "Indent", "How much an editor indents by itself.", false},
        {"BLK_CLOSE_", "Close", "When an editor closes what a person opens.", false},
        {"BLK_SURROUND_", "Surround", "What goes around a selection.", false},
        {"BLK_PASTE_", "Paste", "How a text of several lines goes to several cursors.", false},
        {"BLK_VIEW_", "ViewFlag", "What a view does in another way.", true},
        {"BLK_PAINT_", "Paint", "What a mark paints.", true},
        {"BLK_DECORATION_", "Decoration", "How a mark is painted.", true},
        {"BLK_FOLDS_DO_", "Fold", "The commands of folds.", false},
    };
    BK_ASSERT(items != NULL);
    BK_ASSERT(count > 0);
    for (size_t index = 0; index < COUNT(lists); index += 1) {
        list_add(self, items, count, &lists[index]);
    }
    bind_add(self, "\n\n__all__ = [\n");
    for (size_t index = 0; index < COUNT(lists); index += 1) {
        bind_add(self, INDENT "\"");
        bind_add(self, lists[index].name);
        bind_add(self, "\",\n");
    }
    bind_add(self, "]\n");
}

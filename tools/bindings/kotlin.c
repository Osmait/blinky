// The declarations of the headers in Kotlin, and the C that JNI needs for them.
//
// An address is a `Long`, and a struct that goes by its value is its address too: JNI has no other
// way. What a function answers by its value is written where one more argument says.
#include "bindings.h"

#include "base/assert.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define COUNT(list) (sizeof(list) / sizeof((list)[0]))
#define INDENT "    "

// Types -------------------------------------------------------------------------------------------

typedef struct jni_type {
    const char *c;
    const char *kotlin;
    const char *native;
    const char *letter; // In a signature of JNI.
} jni_type;

#define COLUMNS_MAX 95U  // With what may come after an argument.
#define ARGUMENTS_MAX 4U // Of the six that a function of this repository may have.

static const jni_type address = {"void *", "Long", "jlong", "J"};
static const jni_type nothing = {"void", "Unit", "void", "V"};

// Of a value that is not a struct, or NULL.
static const jni_type *type_of(const bind_item *items, uint32_t count, const bind_variable *one) {
    static const jni_type types[] = {{"uint8_t", "Byte", "jbyte", "B"},
        {"uint16_t", "Short", "jshort", "S"}, {"uint32_t", "Int", "jint", "I"},
        {"int32_t", "Int", "jint", "I"}, {"uint64_t", "Long", "jlong", "J"},
        {"int64_t", "Long", "jlong", "J"}, {"double", "Double", "jdouble", "D"}};
    if (one->pointers > 0 || one->base[0] == '\0') return &address;
    if (bind_is_same(one->base, "void")) return &nothing;
    for (size_t index = 0; index < COUNT(types); index += 1) {
        if (bind_is_same(one->base, types[index].c)) return &types[index];
    }
    const bind_item *item = bind_item_of(items, count, one->base);
    if (item->kind == BIND_ALIAS) {
        for (size_t index = 0; index < COUNT(types); index += 1) {
            if (bind_is_same(item->answer.base, types[index].c)) return &types[index];
        }
    }
    if (item->kind == BIND_CALLBACK) return &address;
    if (item->kind != BIND_STRUCT) bind_stop("a type that Kotlin does not have", one->base);
    return NULL;
}

// Names -------------------------------------------------------------------------------------------

static void comment_add(bind_output *to, const char *indent, const char *comment) {
    if (*comment == '\0') return;
    bind_add(to, indent);
    bind_add(to, "/**\n");
    for (const char *at = comment; *at != '\0'; at += 1) {
        const size_t bytes = strcspn(at, "\n");
        bind_add(to, indent);
        bind_add(to, bytes > 0 ? " * " : " *");
        for (size_t index = 0; index < bytes; index += 1) {
            bind_add_bytes(to, &at[index], 1);
            // It would end the comment.
            if (at[index] == '*' && at[index + 1U] == '/') bind_add(to, " ");
        }
        bind_add(to, "\n");
        at += bytes;
    }
    bind_add(to, indent);
    bind_add(to, " */\n");
}

static void list_add(
    bind_output *to, const bind_item *items, uint32_t count, const bind_list *list) {
    uint32_t added = 0;
    bind_add(to, "\n/** ");
    bind_add(to, list->comment);
    bind_add(to, " */\npublic enum class ");
    bind_add(to, list->name);
    bind_add(to, "(\n" INDENT "/** The one of `blinky.h`. */\n" INDENT
                 "@JvmField public val number: Int,\n) {\n");
    for (uint32_t index = 0; index < count; index += 1) {
        const char *name = bind_list_name(list, &items[index]);
        if (name == NULL) continue;
        comment_add(to, INDENT, items[index].comment);
        bind_add(to, INDENT);
        bind_add(to, name);
        bind_add(to, "(");
        bind_add_number(to, items[index].number);
        bind_add(to, "),\n");
        added += 1;
    }
    if (added == 0) bind_stop("a list without numbers", list->prefix);
    bind_add(to, "}\n");
}

void bind_kotlin_names(bind_output *self, const bind_item *items, uint32_t count) {
    BK_ASSERT(items != NULL);
    BK_ASSERT(count > 0);
    for (uint32_t index = 0; index < bind_lists_count; index += 1) {
        list_add(self, items, count, &bind_lists[index]);
    }
}

// Raw ---------------------------------------------------------------------------------------------

static void name_add(bind_output *to, const char *name) {
    static const char *const words[] = {"as", "break", "class", "continue", "do", "else", "false",
        "for", "fun", "if", "in", "interface", "is", "null", "object", "package", "return", "super",
        "this", "throw", "true", "try", "typealias", "typeof", "val", "var", "when", "while"};
    bool is_word = false;
    for (size_t index = 0; index < COUNT(words); index += 1) {
        is_word = is_word || bind_is_same(name, words[index]);
    }
    bind_add(to, is_word ? "`" : "");
    bind_add(to, name);
    bind_add(to, is_word ? "`" : "");
}

// What C has as `uint32_t` is an `Int` with the same bits.
static void number_add(bind_output *to, const bind_item *item) {
    const bool is_short = item->number >= INT32_MIN && item->number <= UINT32_MAX;
    bind_add(to, INDENT "public const val ");
    bind_add(to, item->name);
    bind_add(to, is_short ? ": Int = " : ": Long = ");
    int64_t number = item->number;
    if (is_short && number > INT32_MAX) number -= INT64_C(1) << 32U;
    if (number == INT32_MIN) {
        bind_add(to, "Int.MIN_VALUE");
    } else {
        bind_add_number(to, number);
    }
    bind_add(to, "\n");
}

static void function_add(
    bind_output *to, const bind_item *items, uint32_t count, const bind_item *item) {
    bind_add(to, INDENT "@JvmStatic public external fun ");
    bind_add(to, item->name);
    bind_add(to, "(");
    for (uint32_t index = 0; index < item->fields_count; index += 1) {
        const jni_type *type = type_of(items, count, &item->fields[index]);
        bind_add(to, index > 0 ? ", " : "");
        name_add(to, item->fields[index].name);
        bind_add(to, ": ");
        bind_add(to, type == NULL ? address.kotlin : type->kotlin);
    }
    const jni_type *answer = type_of(items, count, &item->answer);
    if (answer == NULL) bind_add(to, item->fields_count > 0 ? ", answer: Long" : "answer: Long");
    bind_add(to, ")");
    if (answer != NULL && answer != &nothing) {
        bind_add(to, ": ");
        bind_add(to, answer->kotlin);
    }
    bind_add(to, "\n");
}

void bind_kotlin_raw(bind_output *self, const bind_item *items, uint32_t count) {
    BK_ASSERT(items != NULL);
    BK_ASSERT(count > 0);
    bind_add(self,
        "/**\n * Every number and every function of the headers, with their names: `blinky.h` says "
        "what each one does.\n"
        " *\n * An address is a `Long`, and a struct is the address of one, also where C gives it "
        "by its value. What C answers by\n"
        " * its value is written in `answer`. [RawMemory] gives memory to them, and each struct, "
        "as [blk_piece], says where its\n"
        " * fields are. An `uint32_t` is an `Int` with the same bits.\n"
        " *\n * **Here a mistake is as in C**: it may stop the program, or be a wrong read of "
        "memory.\n */\n"
        "public object Raw {\n" INDENT "init {\n" INDENT INDENT "Library.load()\n" INDENT INDENT
        "Library.rawStart(Raw::class.java)\n" INDENT "}\n\n");
    for (uint32_t index = 0; index < count; index += 1) {
        if (items[index].kind == BIND_NUMBER) number_add(self, &items[index]);
    }
    bind_add(self, "\n");
    for (uint32_t index = 0; index < count; index += 1) {
        if (items[index].kind == BIND_FUNCTION) function_add(self, items, count, &items[index]);
    }
    bind_add(self, "}\n");
}

// A buffer reads the wrong number if it is asked for one of another size, so each one says its
// type.
static void field_add(bind_output *to, const bind_variable *field, uint32_t place) {
    const bool is_function = field->base[0] == '\0';
    bind_add(to, INDENT "/** `");
    bind_add(to, is_function ? "void (*)()" : field->base);
    if (field->pointers > 0) bind_add(to, field->pointers == 1U ? " *" : " **");
    if (field->list > 0) {
        bind_add(to, "[");
        bind_add_number(to, field->list);
        bind_add(to, "]");
    }
    bind_add(to, "` */\n");
    bind_add(to, INDENT "@JvmField public val ");
    name_add(to, field->name);
    bind_add(to, ": Int = offset(");
    bind_add_number(to, place);
    bind_add(to, ")\n");
}

void bind_kotlin_structs(bind_output *self, const bind_item *items, uint32_t count) {
    uint32_t place = 0;
    BK_ASSERT(items != NULL);
    BK_ASSERT(count > 0);
    for (uint32_t index = 0; index < count; index += 1) {
        const bind_item *item = &items[index];
        if (item->kind != BIND_STRUCT) continue;
        bind_add(self, "\n/** Where the fields of a `");
        bind_add(self, item->name);
        bind_add(self, "` are. */\npublic object ");
        bind_add(self, item->name);
        bind_add(self, " : RawStruct(");
        bind_add_number(self, place);
        // The core wants its `sizeof` there.
        bind_add(self, bind_is_same(item->fields[0].name, "size") ? ", hasSize = true" : "");
        bind_add(self, ") {\n");
        for (uint32_t field = 0; field < item->fields_count; field += 1) {
            field_add(self, &item->fields[field], field);
        }
        bind_add(self, "}\n");
        place += 1;
    }
}

// The C -------------------------------------------------------------------------------------------

// The functions of a module are only there if it was built with it.
static void header_change(bind_output *to, uint32_t *now, uint32_t next) {
    static const char *const names[] = {"", "LARGE", "LSP", "TOGETHER", "VIM"};
    if (*now == next) return;
    if (*now > 0) bind_add(to, "#endif\n");
    if (next > 0) {
        BK_ASSERT(next < COUNT(names));
        bind_add(to, "#ifndef BLINKY_WITHOUT_");
        bind_add(to, names[next]);
        bind_add(to, "\n");
    }
    *now = next;
}

// `*NATIVE_AT(const blk_piece, text)`, an address, or a cast of the number.
static void argument_add(bind_output *to, const jni_type *type, const bind_variable *one) {
    const bool is_pointer = one->pointers > 0;
    if (type == NULL) {
        bind_add(to, "*NATIVE_AT(const ");
        bind_add(to, one->base);
        bind_add(to, ", ");
    } else if (is_pointer) {
        bind_add(to, "native_pointer(");
    } else {
        bind_add(to, "(");
        bind_add(to, one->base);
        bind_add(to, type == &address ? ")(uintptr_t)" : ")");
    }
    bind_add(to, one->name);
    bind_add(to, type == NULL || is_pointer ? ")" : "");
}

static void call_add(bind_output *to, const jni_type *answer, const bind_item *item) {
    bind_add(to, INDENT);
    if (answer == NULL) {
        bind_add(to, "*NATIVE_AT(");
        bind_add(to, item->answer.base);
        bind_add(to, ", answer) = ");
    } else if (answer == &address) {
        bind_add(to, "return native_address(");
    } else if (answer != &nothing) {
        bind_add(to, "return (");
        bind_add(to, answer->native);
        bind_add(to, ")");
    }
    bind_add(to, item->name);
    bind_add(to, "(");
}

// Goes on in another line from the blank at `blank`, if what was added after it does not fit.
static void line_break(bind_output *to, size_t blank) {
    size_t start = blank;
    while (start > 0 && to->text[start - 1U] != '\n') start -= 1;
    if (to->used - start <= COLUMNS_MAX) return;
    char rest[BIND_NAME_MAX * 2U];
    const size_t bytes = to->used - blank - 1U;
    BK_ASSERT(to->text[blank] == ' ');
    BK_ASSERT(bytes < sizeof(rest));
    (void)memcpy(rest, &to->text[blank + 1U], bytes);
    to->used = blank;
    bind_add(to, "\n" INDENT INDENT);
    bind_add_bytes(to, rest, bytes);
}

static void arguments_add(
    bind_output *to, const bind_item *items, uint32_t count, const bind_item *item) {
    for (uint32_t index = 0; index < item->fields_count; index += 1) {
        const bind_variable *one = &item->fields[index];
        const jni_type *type = type_of(items, count, one);
        bind_add(to, index > 0 ? "," : "");
        if (one->pointers == 0 && type == &address) {
            bind_add(to, "\n" INDENT INDENT "// NOLINTNEXTLINE(performance-no-int-to-ptr): a "
                         "function is a number here.\n" INDENT INDENT);
            argument_add(to, type, one);
            continue;
        }
        const size_t blank = to->used;
        bind_add(to, index > 0 ? " " : "");
        argument_add(to, type, one);
        if (index > 0) line_break(to, blank);
    }
}

static void native_add(
    bind_output *to, const bind_item *items, uint32_t count, const bind_item *item) {
    const jni_type *answer = type_of(items, count, &item->answer);
    if (item->fields_count + (answer == NULL ? 1U : 0U) > ARGUMENTS_MAX) {
        bind_add(to, "// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.\n");
    }
    bind_add(to, "static ");
    bind_add(to, answer == NULL ? "void" : answer->native);
    bind_add(to, " JNICALL raw_");
    bind_add(to, item->name);
    bind_add(to, "(JNIEnv *env, jclass raw_class");
    for (uint32_t index = 0; index < item->fields_count; index += 1) {
        const jni_type *type = type_of(items, count, &item->fields[index]);
        bind_add(to, ",");
        const size_t blank = to->used;
        bind_add(to, " ");
        bind_add(to, type == NULL ? address.native : type->native);
        bind_add(to, " ");
        bind_add(to, item->fields[index].name);
        line_break(to, blank);
    }
    bind_add(to, answer == NULL ? ", jlong answer) {\n" : ") {\n");
    bind_add(to, INDENT "(void)env;\n" INDENT "(void)raw_class;\n");
    call_add(to, answer, item);
    arguments_add(to, items, count, item);
    bind_add(to, answer == &address ? "));\n}\n\n" : ");\n}\n\n");
}

static void method_add(
    bind_output *to, const bind_item *items, uint32_t count, const bind_item *item) {
    bind_add(to, INDENT "NATIVE_METHOD(\"");
    bind_add(to, item->name);
    bind_add(to, "\", \"(");
    for (uint32_t index = 0; index < item->fields_count; index += 1) {
        const jni_type *type = type_of(items, count, &item->fields[index]);
        bind_add(to, type == NULL ? address.letter : type->letter);
    }
    const jni_type *answer = type_of(items, count, &item->answer);
    bind_add(to, answer == NULL ? "J)V" : ")");
    bind_add(to, answer == NULL ? "" : answer->letter);
    bind_add(to, "\",");
    const size_t blank = to->used;
    bind_add(to, " raw_");
    bind_add(to, item->name);
    line_break(to, blank);
    bind_add(to, "),\n");
}

static void layouts_add(bind_output *to, const bind_item *items, uint32_t count) {
    uint32_t header = 0;
    uint32_t place = 0;
    bind_add(to, "// Its size, and where each field is.\n");
    for (uint32_t index = 0; index < count; index += 1) {
        const bind_item *item = &items[index];
        if (item->kind != BIND_STRUCT) continue;
        header_change(to, &header, item->header);
        bind_add(to, "static const jint layout_");
        bind_add(to, item->name);
        bind_add(to, "[] = {\n" INDENT "(jint)sizeof(");
        bind_add(to, item->name);
        bind_add(to, "),\n");
        for (uint32_t field = 0; field < item->fields_count; field += 1) {
            bind_add(to, INDENT "(jint)offsetof(");
            bind_add(to, item->name);
            bind_add(to, ", ");
            bind_add(to, item->fields[field].name);
            bind_add(to, "),\n");
        }
        bind_add(to, "};\n");
    }
    header_change(to, &header, 0);
    bind_add(to, "\nstatic const raw_layout layouts[] = {\n");
    for (uint32_t index = 0; index < count; index += 1) {
        if (items[index].kind != BIND_STRUCT) continue;
        header_change(to, &header, items[index].header);
        bind_add(to, INDENT "[");
        bind_add_number(to, place);
        bind_add(to, "] = RAW_LAYOUT(layout_");
        bind_add(to, items[index].name);
        bind_add(to, "),\n");
        place += 1; // The same one in `RawStructs.kt`, also when a module is not there.
    }
    header_change(to, &header, 0);
    bind_add(to, "};\n");
}

void bind_kotlin_native(bind_output *self, const bind_item *items, uint32_t count) {
    uint32_t header = 0;
    BK_ASSERT(items != NULL);
    BK_ASSERT(count > 0);
    for (uint32_t index = 0; index < count; index += 1) {
        if (items[index].kind != BIND_FUNCTION) continue;
        header_change(self, &header, items[index].header);
        native_add(self, items, count, &items[index]);
    }
    header_change(self, &header, 0);
    bind_add(self, "static const native_method methods[] = {\n");
    for (uint32_t index = 0; index < count; index += 1) {
        if (items[index].kind != BIND_FUNCTION) continue;
        header_change(self, &header, items[index].header);
        method_add(self, items, count, &items[index]);
    }
    header_change(self, &header, 0);
    bind_add(self, "};\n\n");
    layouts_add(self, items, count);
    bind_add(self,
        "\nconst native_method *raw_methods(uint32_t *count) {\n" INDENT
        "*count = sizeof(methods) / sizeof(methods[0]);\n" INDENT "return methods;\n}\n\n"
        "const raw_layout *raw_layout_of(uint32_t index) {\n" INDENT
        "const uint32_t count = sizeof(layouts) / sizeof(layouts[0]);\n" INDENT
        "return index < count ? &layouts[index] : NULL;\n}\n");
}

// What the packages of all the languages share when they are written.
#include "bindings.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

const bind_list bind_lists[] = {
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
const uint32_t bind_lists_count = sizeof(bind_lists) / sizeof(bind_lists[0]);

const char *bind_list_name(const bind_list *list, const bind_item *item) {
    const size_t prefix_bytes = strlen(list->prefix);
    if (item->kind != BIND_NUMBER) return NULL;
    if (strncmp(item->name, list->prefix, prefix_bytes) != 0) return NULL;
    const char *name = &item->name[prefix_bytes];
    // A flag, and not one of the list.
    return strncmp(name, "IS_", 3) == 0 ? NULL : name;
}

bool bind_is_same(const char *a, const char *b) {
    return strcmp(a, b) == 0;
}

const bind_item *bind_item_of(const bind_item *items, uint32_t count, const char *name) {
    for (uint32_t index = 0; index < count; index += 1) {
        if (bind_is_same(items[index].name, name)) return &items[index];
    }
    bind_stop("a type that is not known", name);
}

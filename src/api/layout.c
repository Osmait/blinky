// The layout of every struct of `blinky.h`, for languages that cannot read it. `layout_test.c`
// looks for anything in the header that is missing here.
// The part that may still change is in the layout too.
#define BLK_UNSTABLE
#include "blinky.h"

#include "base/assert.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The names are inside and not behind pointers: a table of pointers changes when a program starts.
#define NAME_BYTES 40U
#define TYPE_BYTES 24U

// A struct, or one of its fields if it has no alignment. The fields go after their struct.
typedef struct layout_row {
    char name[NAME_BYTES];
    char type[TYPE_BYTES];
    uint32_t number; // The size of a struct, or the place of a field.
    uint32_t alignment;
} layout_row;

typedef struct layout_constant {
    char name[NAME_BYTES];
    int64_t value;
} layout_constant;

#define STRUCT(owner)                                                                              \
    {.name = #owner, .number = (uint32_t)sizeof(owner), .alignment = (uint32_t)alignof(owner)}
#define FIELD(owner, field, kind)                                                                  \
    {.name = #field, .type = #kind, .number = (uint32_t)offsetof(owner, field)}
#define CONSTANT(constant) {.name = #constant, .value = (int64_t)(constant)}

static const layout_row layout_rows[] = {
    STRUCT(blk_allocator),
    FIELD(blk_allocator, context, pointer),
    FIELD(blk_allocator, allocate, function),
    FIELD(blk_allocator, release, function),
    STRUCT(blk_document_options),
    FIELD(blk_document_options, size, u32),
    FIELD(blk_document_options, flags, u32),
    FIELD(blk_document_options, allocator, blk_allocator),
    FIELD(blk_document_options, text, pointer),
    FIELD(blk_document_options, text_bytes, u64),
    FIELD(blk_document_options, text_bytes_max, u64),
    FIELD(blk_document_options, undo_steps_max, u32),
    FIELD(blk_document_options, edits_max, u32),
    FIELD(blk_document_options, anchors_max, u32),
    FIELD(blk_document_options, reserved, u32),
    STRUCT(blk_document_info),
    FIELD(blk_document_info, size, u32),
    FIELD(blk_document_info, newline, u32),
    FIELD(blk_document_info, version, u64),
    FIELD(blk_document_info, content, u32),
    FIELD(blk_document_info, has_mark, u8),
    FIELD(blk_document_info, newline_mixed, u8),
    FIELD(blk_document_info, can_undo, u8),
    FIELD(blk_document_info, can_redo, u8),
    FIELD(blk_document_info, reserved_bytes, u64),
    STRUCT(blk_edit),
    FIELD(blk_edit, start, u64),
    FIELD(blk_edit, end, u64),
    FIELD(blk_edit, text, pointer),
    FIELD(blk_edit, text_bytes, u64),
    FIELD(blk_edit, flags, u32),
    FIELD(blk_edit, reserved, u32),
    STRUCT(blk_command),
    FIELD(blk_command, size, u32),
    FIELD(blk_command, flags, u32),
    FIELD(blk_command, edits, pointer),
    FIELD(blk_command, count, u32),
    FIELD(blk_command, tag, u32),
    STRUCT(blk_answer),
    FIELD(blk_answer, size, u32),
    FIELD(blk_answer, undo_forgotten, u32),
    FIELD(blk_answer, missing_bytes, u64),
    FIELD(blk_answer, tag, u32),
    FIELD(blk_answer, is_almost_full, u32),
    STRUCT(blk_place),
    FIELD(blk_place, byte, u64),
    FIELD(blk_place, line, u64),
    FIELD(blk_place, point, u64),
    FIELD(blk_place, unit, u64),
    STRUCT(blk_change),
    FIELD(blk_change, start, blk_place),
    FIELD(blk_change, end_old, blk_place),
    FIELD(blk_change, end_new, blk_place),
    STRUCT(blk_anchor),
    FIELD(blk_anchor, index, u32),
    FIELD(blk_anchor, age, u32),
    STRUCT(blk_position),
    FIELD(blk_position, line, u64),
    FIELD(blk_position, column, u64),
    STRUCT(blk_save),
    FIELD(blk_save, size, u32),
    FIELD(blk_save, newline, u32),
    FIELD(blk_save, flags, u32),
    FIELD(blk_save, stage, u32),
    FIELD(blk_save, byte, u64),
    STRUCT(blk_search_options),
    FIELD(blk_search_options, size, u32),
    FIELD(blk_search_options, flags, u32),
    FIELD(blk_search_options, pattern, pointer),
    FIELD(blk_search_options, pattern_bytes, u64),
    FIELD(blk_search_options, separators, pointer),
    FIELD(blk_search_options, separators_bytes, u64),
    FIELD(blk_search_options, start, u64),
    FIELD(blk_search_options, end, u64),
    STRUCT(blk_search),
    FIELD(blk_search, inside, u64[32]),
    STRUCT(blk_match),
    FIELD(blk_match, start, u64),
    FIELD(blk_match, end, u64),
    STRUCT(blk_grammar),
    FIELD(blk_grammar, size, u32),
    FIELD(blk_grammar, numbers_count, u32),
    FIELD(blk_grammar, numbers, pointer),
    FIELD(blk_grammar, text, pointer),
    FIELD(blk_grammar, text_bytes, u64),
    STRUCT(blk_token),
    FIELD(blk_token, start, u32),
    FIELD(blk_token, type, u32),
    FIELD(blk_token, language, u32),
    STRUCT(blk_line_colours),
    FIELD(blk_line_colours, size, u32),
    FIELD(blk_line_colours, state, u32),
    FIELD(blk_line_colours, text_bytes, u64),
    FIELD(blk_line_colours, text, pointer),
    FIELD(blk_line_colours, tokens, pointer),
    FIELD(blk_line_colours, tokens_max, u32),
    FIELD(blk_line_colours, tokens_count, u32),
    FIELD(blk_line_colours, outcome, u32),
    FIELD(blk_line_colours, is_cut, u32),
    STRUCT(blk_selection),
    FIELD(blk_selection, anchor, u64),
    FIELD(blk_selection, cursor, u64),
    STRUCT(blk_editor_settings),
    FIELD(blk_editor_settings, size, u32),
    FIELD(blk_editor_settings, flags, u32),
    FIELD(blk_editor_settings, tab_size, u32),
    FIELD(blk_editor_settings, indent_size, u32),
    FIELD(blk_editor_settings, cursors_limit, u32),
    FIELD(blk_editor_settings, page_size, u32),
    FIELD(blk_editor_settings, auto_indent, u32),
    FIELD(blk_editor_settings, close_brackets, u32),
    FIELD(blk_editor_settings, close_quotes, u32),
    FIELD(blk_editor_settings, close_comments, u32),
    FIELD(blk_editor_settings, overtype_closed, u32),
    FIELD(blk_editor_settings, delete_closed, u32),
    FIELD(blk_editor_settings, surround, u32),
    FIELD(blk_editor_settings, multi_paste, u32),
    FIELD(blk_editor_settings, match_mode, u32),
    FIELD(blk_editor_settings, reserved, u32),
    FIELD(blk_editor_settings, word_separators_bytes, u64),
    FIELD(blk_editor_settings, word_separators, pointer),
    FIELD(blk_editor_settings, compare, function),
    FIELD(blk_editor_settings, compare_context, pointer),
    STRUCT(blk_editor_options),
    FIELD(blk_editor_options, size, u32),
    FIELD(blk_editor_options, cursors_max, u32),
    FIELD(blk_editor_options, allocator, blk_allocator),
    FIELD(blk_editor_options, document, pointer),
    FIELD(blk_editor_options, edits_max, u32),
    FIELD(blk_editor_options, text_bytes_max, u32),
    FIELD(blk_editor_options, undo_groups_max, u32),
    FIELD(blk_editor_options, undo_selections_max, u32),
    FIELD(blk_editor_options, line_bytes_max, u32),
    FIELD(blk_editor_options, closed_max, u32),
    FIELD(blk_editor_options, compose_bytes_max, u32),
    FIELD(blk_editor_options, sort_lines_max, u32),
    FIELD(blk_editor_options, cursor_undo_selections_max, u32),
    FIELD(blk_editor_options, find_bytes_max, u32),
    FIELD(blk_editor_options, snippet_markers_max, u32),
    FIELD(blk_editor_options, snippet_bytes_max, u32),
    FIELD(blk_editor_options, snippet_edits_max, u32),
    FIELD(blk_editor_options, linked_ranges_max, u32),
    FIELD(blk_editor_options, settings, blk_editor_settings),
    STRUCT(blk_editor_answer),
    FIELD(blk_editor_answer, size, u32),
    FIELD(blk_editor_answer, cursors_left_out, u32),
    FIELD(blk_editor_answer, missing_bytes, u64),
    FIELD(blk_editor_answer, undo_forgotten, u32),
    FIELD(blk_editor_answer, is_almost_full, u32),
    FIELD(blk_editor_answer, line_needed, u32),
    FIELD(blk_editor_answer, is_open, u32),
    FIELD(blk_editor_answer, is_showing_find_options, u32),
    FIELD(blk_editor_answer, text_done, u32),
    STRUCT(blk_find),
    FIELD(blk_find, size, u32),
    FIELD(blk_find, fields, u32),
    FIELD(blk_find, text_bytes, u64),
    FIELD(blk_find, text, pointer),
    FIELD(blk_find, is_revealed, u32),
    FIELD(blk_find, is_regex, u32),
    FIELD(blk_find, is_whole_word, u32),
    FIELD(blk_find, is_matching_case, u32),
    STRUCT(blk_document_colours_options),
    FIELD(blk_document_colours_options, size, u32),
    FIELD(blk_document_colours_options, lines_max, u32),
    FIELD(blk_document_colours_options, command_lines, u32),
    FIELD(blk_document_colours_options, language, u32),
    FIELD(blk_document_colours_options, allocator, blk_allocator),
    FIELD(blk_document_colours_options, languages, pointer),
    FIELD(blk_document_colours_options, document, pointer),
    STRUCT(blk_piece),
    FIELD(blk_piece, text, pointer),
    FIELD(blk_piece, text_bytes, u64),
    STRUCT(blk_range),
    FIELD(blk_range, start, u64),
    FIELD(blk_range, end, u64),
    STRUCT(blk_copied),
    FIELD(blk_copied, start, u64),
    FIELD(blk_copied, end, u64),
    FIELD(blk_copied, is_line, u32),
    FIELD(blk_copied, reserved, u32),
    STRUCT(blk_editor_command),
    FIELD(blk_editor_command, size, u32),
    FIELD(blk_editor_command, kind, u32),
    FIELD(blk_editor_command, flags, u32),
    FIELD(blk_editor_command, count, u32),
    FIELD(blk_editor_command, place, u64),
    FIELD(blk_editor_command, from, u64),
    FIELD(blk_editor_command, text_bytes, u64),
    FIELD(blk_editor_command, visible, u32),
    FIELD(blk_editor_command, way, u32),
    FIELD(blk_editor_command, texts_count, u32),
    FIELD(blk_editor_command, units_before, u32),
    FIELD(blk_editor_command, units_after, u32),
    FIELD(blk_editor_command, units_moved, i32),
    FIELD(blk_editor_command, text, pointer),
    FIELD(blk_editor_command, texts, pointer),
    STRUCT(blk_snippet_edit),
    FIELD(blk_snippet_edit, start, u64),
    FIELD(blk_snippet_edit, end, u64),
    FIELD(blk_snippet_edit, text, blk_piece),
    FIELD(blk_snippet_edit, blanks, u32),
    FIELD(blk_snippet_edit, reserved, u32),
    STRUCT(blk_snippet),
    FIELD(blk_snippet, size, u32),
    FIELD(blk_snippet, flags, u32),
    FIELD(blk_snippet, text, blk_piece),
    FIELD(blk_snippet, edits, pointer),
    FIELD(blk_snippet, edits_count, u32),
    FIELD(blk_snippet, units_before, u32),
    FIELD(blk_snippet, units_after, u32),
    FIELD(blk_snippet, offset_minutes, i32),
    FIELD(blk_snippet, time_ms, i64),
    FIELD(blk_snippet, random_first, u64),
    FIELD(blk_snippet, random_second, u64),
    FIELD(blk_snippet, path, blk_piece),
    FIELD(blk_snippet, relative_path, blk_piece),
    FIELD(blk_snippet, workspace_name, blk_piece),
    FIELD(blk_snippet, workspace_folder, blk_piece),
    FIELD(blk_snippet, clipboard, blk_piece),
    FIELD(blk_snippet, timezone, blk_piece),
    STRUCT(blk_snippet_state),
    FIELD(blk_snippet_state, size, u32),
    FIELD(blk_snippet_state, is_open, u32),
    FIELD(blk_snippet_state, has_previous, u32),
    FIELD(blk_snippet_state, has_next, u32),
    FIELD(blk_snippet_state, options_count, u32),
    FIELD(blk_snippet_state, reserved, u32),
    FIELD(blk_snippet_state, choice_start, u64),
    FIELD(blk_snippet_state, choice_end, u64),
};

static const layout_constant layout_constants[] = {
    CONSTANT(BLK_VERSION_MAJOR),
    CONSTANT(BLK_VERSION_MINOR),
    CONSTANT(BLK_VERSION_PATCH),
    CONSTANT(BLK_OK),
    CONSTANT(BLK_LIMIT_REACHED),
    CONSTANT(BLK_INVALID),
    CONSTANT(BLK_SNAPSHOT_HOLDS_MEMORY),
    CONSTANT(BLK_NOTHING_TO_DO),
    CONSTANT(BLK_OUT_OF_MEMORY),
    CONSTANT(BLK_BUSY),
    CONSTANT(BLK_NEEDS_TOKENS),
    CONSTANT(BLK_UNSUPPORTED),
    CONSTANT(BLK_DOCUMENT_REPLACES_INVALID),
    CONSTANT(BLK_NEWLINE_LF),
    CONSTANT(BLK_NEWLINE_CRLF),
    CONSTANT(BLK_EDIT_MOVES_ANCHORS),
    CONSTANT(BLK_COMMAND_CONTINUES),
    CONSTANT(BLK_COMMAND_FORGETS),
    CONSTANT(BLK_SIDE_BEFORE),
    CONSTANT(BLK_SIDE_AFTER),
    CONSTANT(BLK_ENCODING_UTF8),
    CONSTANT(BLK_ENCODING_UTF16),
    CONSTANT(BLK_ENCODING_UTF32),
    CONSTANT(BLK_SAVE_MARK),
    CONSTANT(BLK_SEARCH_IGNORES_CASE),
    CONSTANT(BLK_SEARCH_APART),
    CONSTANT(BLK_SEARCH_END),
    CONSTANT(BLK_SEARCH_FOUND),
    CONSTANT(BLK_SEARCH_MORE),
    CONSTANT(BLK_LANGUAGE_UNKNOWN),
    CONSTANT(BLK_COLOURS_GOOD),
    CONSTANT(BLK_COLOURS_TOO_LONG),
    CONSTANT(BLK_COLOURS_WRONG),
    CONSTANT(BLK_COLOURS_SLOW),
    CONSTANT(BLK_SETTING_TABS),
    CONSTANT(BLK_SETTING_STICKY_TAB_STOPS),
    CONSTANT(BLK_SETTING_KEEPS_OVERLAPS),
    CONSTANT(BLK_SETTING_IGNORES_TAB_STOPS),
    CONSTANT(BLK_SETTING_OVERTYPE),
    CONSTANT(BLK_SETTING_KEEPS_AUTO_SPACES),
    CONSTANT(BLK_SETTING_PASTE_INSERTS),
    CONSTANT(BLK_SETTING_EMPTY_CUTS_NOTHING),
    CONSTANT(BLK_SETTING_COMMENT_NO_SPACE),
    CONSTANT(BLK_SETTING_COMMENT_BLANKS),
    CONSTANT(BLK_SETTING_READ_ONLY),
    CONSTANT(BLK_SETTING_PASTE_INDENTS),
    CONSTANT(BLK_SETTING_PASTE_STRINGS_KEPT),
    CONSTANT(BLK_SETTING_TRIMS_ON_DELETE),
    CONSTANT(BLK_INDENT_FULL),
    CONSTANT(BLK_INDENT_ADVANCED),
    CONSTANT(BLK_INDENT_BRACKETS),
    CONSTANT(BLK_INDENT_KEEP),
    CONSTANT(BLK_INDENT_NONE),
    CONSTANT(BLK_CLOSE_BY_LANGUAGE),
    CONSTANT(BLK_CLOSE_ALWAYS),
    CONSTANT(BLK_CLOSE_BEFORE_WHITESPACE),
    CONSTANT(BLK_CLOSE_NEVER),
    CONSTANT(BLK_CLOSED_AUTO),
    CONSTANT(BLK_CLOSED_ALWAYS),
    CONSTANT(BLK_CLOSED_NEVER),
    CONSTANT(BLK_SURROUND_BY_LANGUAGE),
    CONSTANT(BLK_SURROUND_QUOTES),
    CONSTANT(BLK_SURROUND_BRACKETS),
    CONSTANT(BLK_SURROUND_NEVER),
    CONSTANT(BLK_PASTE_SPREAD),
    CONSTANT(BLK_PASTE_FULL),
    CONSTANT(BLK_MATCH_FIND),
    CONSTANT(BLK_MATCH_CASE),
    CONSTANT(BLK_MATCH_ANY_CASE),
    CONSTANT(BLK_FIND_TEXT),
    CONSTANT(BLK_FIND_REVEALED),
    CONSTANT(BLK_FIND_REGEX),
    CONSTANT(BLK_FIND_WHOLE_WORD),
    CONSTANT(BLK_FIND_MATCHING_CASE),
    CONSTANT(BLK_DO_MOVE_TO),
    CONSTANT(BLK_DO_LAST_MOVE_TO),
    CONSTANT(BLK_DO_LEFT),
    CONSTANT(BLK_DO_RIGHT),
    CONSTANT(BLK_DO_LEFT_HALF),
    CONSTANT(BLK_DO_RIGHT_HALF),
    CONSTANT(BLK_DO_UP),
    CONSTANT(BLK_DO_DOWN),
    CONSTANT(BLK_DO_BLANK_BEFORE),
    CONSTANT(BLK_DO_BLANK_AFTER),
    CONSTANT(BLK_DO_ROW_START),
    CONSTANT(BLK_DO_ROW_FIRST_TEXT),
    CONSTANT(BLK_DO_ROW_CENTER),
    CONSTANT(BLK_DO_ROW_END),
    CONSTANT(BLK_DO_ROW_LAST_TEXT),
    CONSTANT(BLK_DO_HOME),
    CONSTANT(BLK_DO_END),
    CONSTANT(BLK_DO_LINE_START),
    CONSTANT(BLK_DO_LINE_END),
    CONSTANT(BLK_DO_TOP),
    CONSTANT(BLK_DO_BOTTOM),
    CONSTANT(BLK_DO_SELECT_ALL),
    CONSTANT(BLK_DO_LINE_SELECT),
    CONSTANT(BLK_DO_LAST_LINE_SELECT),
    CONSTANT(BLK_DO_EXPAND_LINE),
    CONSTANT(BLK_DO_COLUMN_SELECT),
    CONSTANT(BLK_DO_COLUMN_LEFT),
    CONSTANT(BLK_DO_COLUMN_RIGHT),
    CONSTANT(BLK_DO_COLUMN_UP),
    CONSTANT(BLK_DO_COLUMN_DOWN),
    CONSTANT(BLK_DO_ADD_UP),
    CONSTANT(BLK_DO_ADD_DOWN),
    CONSTANT(BLK_DO_CREATE_CURSOR),
    CONSTANT(BLK_DO_WORD_LEFT),
    CONSTANT(BLK_DO_WORD_RIGHT),
    CONSTANT(BLK_DO_WORD_SELECT),
    CONSTANT(BLK_DO_LAST_WORD_SELECT),
    CONSTANT(BLK_DO_CANCEL),
    CONSTANT(BLK_DO_ONE_CURSOR),
    CONSTANT(BLK_DO_TYPE),
    CONSTANT(BLK_DO_DELETE_LEFT),
    CONSTANT(BLK_DO_DELETE_RIGHT),
    CONSTANT(BLK_DO_PASTE),
    CONSTANT(BLK_DO_CUT),
    CONSTANT(BLK_DO_TAB),
    CONSTANT(BLK_DO_OUTDENT),
    CONSTANT(BLK_DO_INDENT),
    CONSTANT(BLK_DO_COMPOSE_START),
    CONSTANT(BLK_DO_COMPOSE),
    CONSTANT(BLK_DO_COMPOSE_END),
    CONSTANT(BLK_DO_WORD_DELETE_LEFT),
    CONSTANT(BLK_DO_WORD_DELETE_RIGHT),
    CONSTANT(BLK_DO_DELETE_WORD),
    CONSTANT(BLK_DO_COPY_LINES),
    CONSTANT(BLK_DO_DUPLICATE),
    CONSTANT(BLK_DO_MOVE_LINES),
    CONSTANT(BLK_DO_SORT_LINES),
    CONSTANT(BLK_DO_DELETE_DUPLICATES),
    CONSTANT(BLK_DO_REVERSE_LINES),
    CONSTANT(BLK_DO_DELETE_LINES),
    CONSTANT(BLK_DO_LINE_BEFORE),
    CONSTANT(BLK_DO_LINE_AFTER),
    CONSTANT(BLK_DO_DELETE_ALL_LEFT),
    CONSTANT(BLK_DO_DELETE_ALL_RIGHT),
    CONSTANT(BLK_DO_JOIN_LINES),
    CONSTANT(BLK_DO_TRANSPOSE),
    CONSTANT(BLK_DO_CARET_LEFT),
    CONSTANT(BLK_DO_CARET_RIGHT),
    CONSTANT(BLK_DO_TRANSPOSE_LETTERS),
    CONSTANT(BLK_DO_CASE),
    CONSTANT(BLK_DO_LINE_COMMENT),
    CONSTANT(BLK_DO_BLOCK_COMMENT),
    CONSTANT(BLK_DO_TRIM_WHITESPACE),
    CONSTANT(BLK_DO_CURSOR_UNDO),
    CONSTANT(BLK_DO_CURSOR_REDO),
    CONSTANT(BLK_DO_UNDO),
    CONSTANT(BLK_DO_REDO),
    CONSTANT(BLK_DO_INDENTATION_TO_SPACES),
    CONSTANT(BLK_DO_INDENTATION_TO_TABS),
    CONSTANT(BLK_DO_REINDENT),
    CONSTANT(BLK_DO_REINDENT_SELECTED),
    CONSTANT(BLK_DO_SEQUENCE_CONTINUE),
    CONSTANT(BLK_DO_SEQUENCE_CANCEL),
    CONSTANT(BLK_DO_ADD_NEXT_MATCH),
    CONSTANT(BLK_DO_ADD_PREVIOUS_MATCH),
    CONSTANT(BLK_DO_MOVE_NEXT_MATCH),
    CONSTANT(BLK_DO_MOVE_PREVIOUS_MATCH),
    CONSTANT(BLK_DO_SELECT_MATCHES),
    CONSTANT(BLK_DO_SNIPPET_NEXT),
    CONSTANT(BLK_DO_SNIPPET_PREVIOUS),
    CONSTANT(BLK_DO_SNIPPET_FINISH),
    CONSTANT(BLK_DO_SNIPPET_LEAVE),
    CONSTANT(BLK_DO_MARK_SET),
    CONSTANT(BLK_DO_MARK_GO),
    CONSTANT(BLK_DO_MARK_SELECT),
    CONSTANT(BLK_DO_MARK_CANCEL),
    CONSTANT(BLK_DO_DROP_NOTHING),
    CONSTANT(BLK_DO_DROP),
    CONSTANT(BLK_DO_VALUE_PREVIOUS),
    CONSTANT(BLK_DO_VALUE_NEXT),
    CONSTANT(BLK_DO_FINAL_BREAK),
    CONSTANT(BLK_DO_UNUSUAL_BREAKS),
    CONSTANT(BLK_HOW_SELECTING),
    CONSTANT(BLK_HOW_STICKY),
    CONSTANT(BLK_HOW_PAGED),
    CONSTANT(BLK_HOW_WHOLE_LINE),
    CONSTANT(BLK_HOW_CONTINUING),
    CONSTANT(BLK_HOW_KEYBOARD),
    CONSTANT(BLK_HOW_WHOLE_LINE_TEXT),
    CONSTANT(BLK_HOW_BLOCK),
    CONSTANT(BLK_HOW_SPACING),
    CONSTANT(BLK_HOW_WORD_ONLY),
    CONSTANT(BLK_HOW_DOWN),
    CONSTANT(BLK_HOW_AUTO_SAVE),
    CONSTANT(BLK_HOW_WITHOUT_TOKENS),
    CONSTANT(BLK_HOW_COPYING),
    CONSTANT(BLK_HOW_KEEPING_STRINGS),
    CONSTANT(BLK_WORD_START),
    CONSTANT(BLK_WORD_START_FAST),
    CONSTANT(BLK_WORD_END),
    CONSTANT(BLK_WORD_ACCESSIBLE),
    CONSTANT(BLK_WORD_PART),
    CONSTANT(BLK_CASE_UPPER),
    CONSTANT(BLK_CASE_LOWER),
    CONSTANT(BLK_CASE_TITLE),
    CONSTANT(BLK_CASE_SNAKE),
    CONSTANT(BLK_CASE_CAMEL),
    CONSTANT(BLK_CASE_PASCAL),
    CONSTANT(BLK_CASE_KEBAB),
    CONSTANT(BLK_COMMENT_TOGGLE),
    CONSTANT(BLK_COMMENT_ADD),
    CONSTANT(BLK_COMMENT_REMOVE),
    CONSTANT(BLK_SNIPPET_KEEPING_BLANKS),
    CONSTANT(BLK_SNIPPET_JOINED_TO_LAST),
    CONSTANT(BLK_SNIPPET_JOINED_TO_NEXT),
    CONSTANT(BLK_SNIPPET_HAS_TIME),
    CONSTANT(BLK_SNIPPET_HAS_RANDOM),
    CONSTANT(BLK_SNIPPET_WINDOWS_PATHS),
    CONSTANT(BLK_SNIPPET_WITHOUT_TOKENS),
    CONSTANT(BLK_BLANKS_USUAL),
    CONSTANT(BLK_BLANKS_ADJUSTED),
    CONSTANT(BLK_BLANKS_KEPT),
};

// Writing ----------------------------------------------------------------------------------------

typedef struct layout_writer {
    char *buffer;
    uint64_t buffer_bytes;
    uint64_t size_bytes; // Also what did not fit.
} layout_writer;

static void layout_put(layout_writer *to, const char *text) {
    BK_ASSERT(text != NULL);
    BK_ASSERT(to->buffer != NULL || to->buffer_bytes == 0);
    for (const char *letter = text; *letter != '\0'; letter += 1) {
        if (to->size_bytes < to->buffer_bytes) to->buffer[to->size_bytes] = *letter;
        to->size_bytes += 1;
    }
}

static void layout_put_number(layout_writer *to, int64_t number) {
    char digits[21] = "";
    uint32_t at = sizeof(digits) - 1U;
    uint32_t rest = (uint32_t)(number < 0 ? -number : number);
    BK_ASSERT(number >= INT32_MIN);
    BK_ASSERT(number <= UINT32_MAX);
    do {
        at -= 1;
        digits[at] = (char)('0' + (rest % 10U));
        rest /= 10U;
    } while (rest > 0);
    if (number < 0) layout_put(to, "-");
    layout_put(to, &digits[at]);
}

static void layout_put_key(layout_writer *to, const char *name, bool is_first) {
    BK_ASSERT(name != NULL);
    BK_ASSERT(name[0] != '\0');
    layout_put(to, is_first ? "\"" : ",\"");
    layout_put(to, name);
    layout_put(to, "\":");
}

static void layout_put_row(layout_writer *to, const layout_row *row, bool is_first) {
    BK_ASSERT(row->name[NAME_BYTES - 1U] == '\0');
    BK_ASSERT(row->type[TYPE_BYTES - 1U] == '\0');
    const bool is_struct = row->alignment > 0;
    if (is_struct && !is_first) layout_put(to, "}}");
    layout_put_key(to, row->name, is_first);
    layout_put(to, is_struct ? "{\"size\":" : "{\"offset\":");
    layout_put_number(to, row->number);
    if (is_struct) {
        layout_put(to, ",\"alignment\":");
        layout_put_number(to, row->alignment);
        layout_put(to, ",\"fields\":{");
    } else {
        layout_put(to, ",\"type\":\"");
        layout_put(to, row->type);
        layout_put(to, "\"}");
    }
}

uint64_t blk_layout_json(char *buffer, uint64_t buffer_bytes) {
    BK_ASSERT(buffer != NULL || buffer_bytes == 0);
    layout_writer to = {.buffer = buffer, .buffer_bytes = buffer_bytes};
    layout_put(&to, "{\"structs\":{");
    const uint32_t rows = sizeof(layout_rows) / sizeof(layout_rows[0]);
    for (uint32_t index = 0; index < rows; index += 1) {
        const bool is_first = index == 0 || layout_rows[index - 1U].alignment > 0;
        layout_put_row(&to, &layout_rows[index], is_first);
    }
    layout_put(&to, "}}},\"constants\":{");
    for (uint32_t index = 0; index < sizeof(layout_constants) / sizeof(layout_constants[0]);
        index += 1) {
        layout_put_key(&to, layout_constants[index].name, index == 0);
        layout_put_number(&to, layout_constants[index].value);
    }
    layout_put(&to, "}}");
    BK_ASSERT(to.size_bytes > 0);
    BK_ASSERT(to.size_bytes <= UINT32_MAX);
    return to.size_bytes;
}

void blk_failure_handler_set(blk_failure_handler handler, void *context) {
    BK_ASSERT(handler != NULL || context == NULL);
    bk_assert_handler_set(handler, context);
}

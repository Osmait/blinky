"""Written by `tools/bindings` from `include/`. Do not edit it."""

# ruff: noqa
# fmt: off
from ctypes import *

from ._library import _declare, _Struct

BLK_VERSION_MAJOR = 0
BLK_VERSION_MINOR = 8
BLK_VERSION_PATCH = 0
BLK_VERSION = 8000
blk_result = c_int32
BLK_OK = 0
BLK_LIMIT_REACHED = -1
BLK_INVALID = -2
BLK_SNAPSHOT_HOLDS_MEMORY = -3
BLK_NOTHING_TO_DO = -4
BLK_OUT_OF_MEMORY = -5
BLK_BUSY = -6
BLK_NEEDS_TOKENS = -7
BLK_UNSUPPORTED = -8
BLK_NEEDS_WIDTHS = -9
class blk_allocator(_Struct):
    _fields_ = [
        ("context", c_void_p),
        ("allocate", c_void_p),
        ("release", c_void_p),
    ]


BLK_DOCUMENT_REPLACES_INVALID = 1
class blk_document_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("flags", c_uint32),
        ("allocator", blk_allocator),
        ("text", c_void_p),
        ("text_bytes", c_uint64),
        ("text_bytes_max", c_uint64),
        ("undo_steps_max", c_uint32),
        ("edits_max", c_uint32),
        ("anchors_max", c_uint32),
        ("reserved", c_uint32),
    ]


blk_document_create = _declare("blk_document_create", blk_result, POINTER(blk_document_options), POINTER(c_void_p))
blk_document_destroy = _declare("blk_document_destroy", blk_result, c_void_p)
blk_document_reserve = _declare("blk_document_reserve", blk_result, c_void_p, c_uint64)
BLK_NEWLINE_LF = 0
BLK_NEWLINE_CRLF = 1
class blk_document_info(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("newline", c_uint32),
        ("version", c_uint64),
        ("content", c_uint32),
        ("has_mark", c_uint8),
        ("newline_mixed", c_uint8),
        ("can_undo", c_uint8),
        ("can_redo", c_uint8),
        ("reserved_bytes", c_uint64),
    ]


blk_document_info_get = _declare("blk_document_info_get", blk_result, c_void_p, POINTER(blk_document_info))
BLK_EDIT_MOVES_ANCHORS = 1
class blk_edit(_Struct):
    _fields_ = [
        ("start", c_uint64),
        ("end", c_uint64),
        ("text", c_void_p),
        ("text_bytes", c_uint64),
        ("flags", c_uint32),
        ("reserved", c_uint32),
    ]


BLK_COMMAND_CONTINUES = 1
BLK_COMMAND_FORGETS = 2
class blk_command(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("flags", c_uint32),
        ("edits", POINTER(blk_edit)),
        ("count", c_uint32),
        ("tag", c_uint32),
    ]


class blk_answer(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("undo_forgotten", c_uint32),
        ("missing_bytes", c_uint64),
        ("tag", c_uint32),
        ("is_almost_full", c_uint32),
    ]


blk_document_edit = _declare("blk_document_edit", blk_result, c_void_p, POINTER(blk_command), POINTER(blk_answer))
blk_document_newline_set = _declare("blk_document_newline_set", blk_result, c_void_p, c_uint32, c_uint32, POINTER(blk_answer))
blk_document_undo = _declare("blk_document_undo", blk_result, c_void_p, POINTER(blk_answer))
blk_document_redo = _declare("blk_document_redo", blk_result, c_void_p, POINTER(blk_answer))
blk_document_undo_tag = _declare("blk_document_undo_tag", blk_result, c_void_p, c_uint32, POINTER(c_uint32))
class blk_place(_Struct):
    _fields_ = [
        ("byte", c_uint64),
        ("line", c_uint64),
        ("point", c_uint64),
        ("unit", c_uint64),
    ]


class blk_change(_Struct):
    _fields_ = [
        ("start", blk_place),
        ("end_old", blk_place),
        ("end_new", blk_place),
    ]


blk_document_changes = _declare("blk_document_changes", c_uint32, c_void_p, POINTER(blk_change), c_uint32)
blk_document_changes_from = _declare("blk_document_changes_from", c_uint32, c_void_p, c_uint32, POINTER(blk_change), c_uint32)
blk_document_changes_since = _declare("blk_document_changes_since", c_uint64, c_void_p)
class blk_anchor(_Struct):
    _fields_ = [
        ("index", c_uint32),
        ("age", c_uint32),
    ]


BLK_SIDE_BEFORE = 0
BLK_SIDE_AFTER = 1
blk_anchor_add = _declare("blk_anchor_add", blk_result, c_void_p, c_uint64, c_uint32, POINTER(blk_anchor))
blk_anchor_remove = _declare("blk_anchor_remove", blk_result, c_void_p, blk_anchor)
blk_anchor_place = _declare("blk_anchor_place", blk_result, c_void_p, blk_anchor, POINTER(c_uint64))
blk_document_text = _declare("blk_document_text", c_void_p, c_void_p)
blk_snapshot_take = _declare("blk_snapshot_take", blk_result, c_void_p, POINTER(c_void_p))
blk_snapshot_release = _declare("blk_snapshot_release", None, c_void_p)
blk_snapshot_text = _declare("blk_snapshot_text", c_void_p, c_void_p)
blk_text_end = _declare("blk_text_end", blk_place, c_void_p)
blk_text_chunk = _declare("blk_text_chunk", blk_result, c_void_p, c_uint64, POINTER(c_void_p), POINTER(c_uint64))
blk_text_read = _declare("blk_text_read", blk_result, c_void_p, c_uint64, c_void_p, c_uint64, POINTER(c_uint64))
blk_text_place = _declare("blk_text_place", blk_result, c_void_p, c_uint64, POINTER(blk_place))
blk_text_line = _declare("blk_text_line", blk_result, c_void_p, c_uint64, POINTER(c_uint64), POINTER(c_uint64))
blk_text_has_unusual_breaks = _declare("blk_text_has_unusual_breaks", c_uint32, c_void_p)
blk_text_guess_indentation = _declare("blk_text_guess_indentation", None, c_void_p, POINTER(c_uint32), POINTER(c_uint32))
BLK_ENCODING_UTF8 = 0
BLK_ENCODING_UTF16 = 1
BLK_ENCODING_UTF32 = 2
class blk_position(_Struct):
    _fields_ = [
        ("line", c_uint64),
        ("column", c_uint64),
    ]


blk_text_position_find = _declare("blk_text_position_find", blk_result, c_void_p, blk_position, c_uint32, POINTER(c_uint64))
blk_text_position_of = _declare("blk_text_position_of", blk_result, c_void_p, c_uint64, c_uint32, POINTER(blk_position))
blk_text_range_find = _declare("blk_text_range_find", blk_result, c_void_p, blk_position, blk_position, c_uint32, POINTER(c_uint64), POINTER(c_uint64))
blk_text_grapheme_after = _declare("blk_text_grapheme_after", blk_result, c_void_p, c_uint64, POINTER(c_uint64))
blk_text_grapheme_before = _declare("blk_text_grapheme_before", blk_result, c_void_p, c_uint64, POINTER(c_uint64))
BLK_SAVE_MARK = 1
class blk_save(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("newline", c_uint32),
        ("flags", c_uint32),
        ("stage", c_uint32),
        ("byte", c_uint64),
    ]


blk_text_save = _declare("blk_text_save", blk_result, c_void_p, POINTER(blk_save), c_void_p, c_uint64, POINTER(c_uint64))
BLK_SEARCH_IGNORES_CASE = 1
BLK_SEARCH_APART = 2
class blk_search_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("flags", c_uint32),
        ("pattern", c_void_p),
        ("pattern_bytes", c_uint64),
        ("separators", c_void_p),
        ("separators_bytes", c_uint64),
        ("start", c_uint64),
        ("end", c_uint64),
    ]


class blk_search(_Struct):
    _fields_ = [
        ("inside", c_uint64 * 32),
    ]


class blk_match(_Struct):
    _fields_ = [
        ("start", c_uint64),
        ("end", c_uint64),
    ]


blk_search_open = _declare("blk_search_open", blk_result, c_void_p, POINTER(blk_search_options), POINTER(blk_search))
BLK_SEARCH_END = 0
BLK_SEARCH_FOUND = 1
BLK_SEARCH_MORE = 2
blk_search_next = _declare("blk_search_next", c_uint32, POINTER(blk_search), c_uint32, POINTER(blk_match))
class blk_grammar(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("numbers_count", c_uint32),
        ("numbers", POINTER(c_uint32)),
        ("text", c_void_p),
        ("text_bytes", c_uint64),
    ]


blk_languages_create = _declare("blk_languages_create", blk_result, POINTER(blk_allocator), POINTER(c_void_p), c_uint32, POINTER(c_void_p))
blk_languages_destroy = _declare("blk_languages_destroy", None, c_void_p)
blk_language_find = _declare("blk_language_find", blk_result, c_void_p, c_void_p, c_uint64, POINTER(c_uint32))
blk_language_name = _declare("blk_language_name", blk_result, c_void_p, c_uint32, POINTER(c_void_p), POINTER(c_uint64))
blk_lexer_create = _declare("blk_lexer_create", blk_result, POINTER(blk_allocator), c_void_p, POINTER(c_void_p))
blk_lexer_destroy = _declare("blk_lexer_destroy", None, c_void_p)
blk_lexer_clear = _declare("blk_lexer_clear", None, c_void_p)
blk_lexer_start = _declare("blk_lexer_start", blk_result, c_void_p, c_uint32, POINTER(c_uint32))
BLK_LANGUAGE_UNKNOWN = 2147483648
class blk_token(_Struct):
    _fields_ = [
        ("start", c_uint32),
        ("type", c_uint32),
        ("language", c_uint32),
    ]


BLK_COLOURS_GOOD = 0
BLK_COLOURS_TOO_LONG = 1
BLK_COLOURS_WRONG = 2
BLK_COLOURS_SLOW = 3
class blk_line_colours(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("state", c_uint32),
        ("text_bytes", c_uint64),
        ("text", c_void_p),
        ("tokens", POINTER(blk_token)),
        ("tokens_max", c_uint32),
        ("tokens_count", c_uint32),
        ("outcome", c_uint32),
        ("is_cut", c_uint32),
    ]


blk_lexer_line = _declare("blk_lexer_line", blk_result, c_void_p, POINTER(blk_line_colours))
blk_lexer_type = _declare("blk_lexer_type", blk_result, c_void_p, c_uint32, POINTER(c_void_p), POINTER(c_uint64))
blk_lexer_language_of_file = _declare("blk_lexer_language_of_file", blk_result, c_void_p, c_void_p, c_uint64, c_void_p, c_uint64, POINTER(c_uint32))
blk_failure_handler = CFUNCTYPE(None, c_void_p, c_char_p, c_char_p, c_uint32)
blk_failure_handler_set = _declare("blk_failure_handler_set", None, blk_failure_handler, c_void_p)
blk_version = _declare("blk_version", c_uint32)
blk_result_name = _declare("blk_result_name", c_char_p, blk_result)
blk_layout_json = _declare("blk_layout_json", c_uint64, c_char_p, c_uint64)
BLK_DOCUMENT_REFUSES_UNDO = 2
blk_document_edit_room = _declare("blk_document_edit_room", blk_result, c_void_p, POINTER(blk_command), c_uint32, c_uint64, POINTER(blk_answer))
blk_document_undo_room = _declare("blk_document_undo_room", blk_result, c_void_p, c_uint32, POINTER(blk_answer))
blk_document_undo_step = _declare("blk_document_undo_step", blk_result, c_void_p, c_uint32, POINTER(c_uint32), POINTER(c_uint32))
BLK_COMMAND_OF_OTHERS = 4
BLK_AUTHOR_REDO = 1
BLK_AUTHOR_IS_LAST = 2
BLK_AUTHOR_ONLY_ROOM = 4
class blk_author(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("reserved", c_uint32),
        ("context", c_void_p),
        ("fits", c_void_p),
        ("change", c_void_p),
        ("undo", c_void_p),
    ]


blk_document_author_set = _declare("blk_document_author_set", blk_result, c_void_p, POINTER(blk_author))
blk_document_use_start = _declare("blk_document_use_start", None, c_void_p)
blk_document_use_end = _declare("blk_document_use_end", None, c_void_p)
class blk_selection(_Struct):
    _fields_ = [
        ("anchor", c_uint64),
        ("cursor", c_uint64),
    ]


blk_line_compare = CFUNCTYPE(c_int32, c_void_p, c_void_p, c_uint64, c_void_p, c_uint64)
BLK_SETTING_TABS = 1
BLK_SETTING_STICKY_TAB_STOPS = 2
BLK_SETTING_KEEPS_OVERLAPS = 4
BLK_SETTING_IGNORES_TAB_STOPS = 8
BLK_SETTING_OVERTYPE = 16
BLK_SETTING_KEEPS_AUTO_SPACES = 32
BLK_SETTING_PASTE_INSERTS = 64
BLK_SETTING_EMPTY_CUTS_NOTHING = 128
BLK_SETTING_COMMENT_NO_SPACE = 256
BLK_SETTING_COMMENT_BLANKS = 512
BLK_SETTING_READ_ONLY = 1024
BLK_SETTING_PASTE_INDENTS = 2048
BLK_SETTING_PASTE_STRINGS_KEPT = 4096
BLK_SETTING_TRIMS_ON_DELETE = 8192
BLK_INDENT_FULL = 0
BLK_INDENT_ADVANCED = 1
BLK_INDENT_BRACKETS = 2
BLK_INDENT_KEEP = 3
BLK_INDENT_NONE = 4
BLK_CLOSE_BY_LANGUAGE = 0
BLK_CLOSE_ALWAYS = 1
BLK_CLOSE_BEFORE_WHITESPACE = 2
BLK_CLOSE_NEVER = 3
BLK_CLOSED_AUTO = 0
BLK_CLOSED_ALWAYS = 1
BLK_CLOSED_NEVER = 2
BLK_SURROUND_BY_LANGUAGE = 0
BLK_SURROUND_QUOTES = 1
BLK_SURROUND_BRACKETS = 2
BLK_SURROUND_NEVER = 3
BLK_PASTE_SPREAD = 0
BLK_PASTE_FULL = 1
BLK_MATCH_FIND = 0
BLK_MATCH_CASE = 1
BLK_MATCH_ANY_CASE = 2
class blk_editor_settings(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("flags", c_uint32),
        ("tab_size", c_uint32),
        ("indent_size", c_uint32),
        ("cursors_limit", c_uint32),
        ("page_size", c_uint32),
        ("auto_indent", c_uint32),
        ("close_brackets", c_uint32),
        ("close_quotes", c_uint32),
        ("close_comments", c_uint32),
        ("overtype_closed", c_uint32),
        ("delete_closed", c_uint32),
        ("surround", c_uint32),
        ("multi_paste", c_uint32),
        ("match_mode", c_uint32),
        ("reserved", c_uint32),
        ("word_separators_bytes", c_uint64),
        ("word_separators", c_void_p),
        ("compare", blk_line_compare),
        ("compare_context", c_void_p),
    ]


class blk_editor_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("cursors_max", c_uint32),
        ("allocator", blk_allocator),
        ("document", c_void_p),
        ("edits_max", c_uint32),
        ("text_bytes_max", c_uint32),
        ("undo_groups_max", c_uint32),
        ("undo_selections_max", c_uint32),
        ("line_bytes_max", c_uint32),
        ("closed_max", c_uint32),
        ("compose_bytes_max", c_uint32),
        ("sort_lines_max", c_uint32),
        ("cursor_undo_selections_max", c_uint32),
        ("find_bytes_max", c_uint32),
        ("snippet_markers_max", c_uint32),
        ("snippet_bytes_max", c_uint32),
        ("snippet_edits_max", c_uint32),
        ("linked_ranges_max", c_uint32),
        ("settings", POINTER(blk_editor_settings)),
    ]


blk_editor_create = _declare("blk_editor_create", blk_result, POINTER(blk_editor_options), POINTER(c_void_p))
blk_editor_destroy = _declare("blk_editor_destroy", None, c_void_p)
blk_editor_document = _declare("blk_editor_document", c_void_p, c_void_p)
blk_editor_use_start = _declare("blk_editor_use_start", None, c_void_p)
blk_editor_use_end = _declare("blk_editor_use_end", None, c_void_p)
blk_editor_settings_set = _declare("blk_editor_settings_set", blk_result, c_void_p, POINTER(blk_editor_settings))
blk_editor_settings_get = _declare("blk_editor_settings_get", blk_result, c_void_p, POINTER(blk_editor_settings))
blk_editor_language_set = _declare("blk_editor_language_set", blk_result, c_void_p, c_void_p, c_uint32)
blk_editor_focus_set = _declare("blk_editor_focus_set", None, c_void_p, c_uint32)
BLK_FIND_TEXT = 1
BLK_FIND_REVEALED = 2
BLK_FIND_REGEX = 4
BLK_FIND_WHOLE_WORD = 8
BLK_FIND_MATCHING_CASE = 16
class blk_find(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("fields", c_uint32),
        ("text_bytes", c_uint64),
        ("text", c_void_p),
        ("is_revealed", c_uint32),
        ("is_regex", c_uint32),
        ("is_whole_word", c_uint32),
        ("is_matching_case", c_uint32),
    ]


blk_editor_find_set = _declare("blk_editor_find_set", blk_result, c_void_p, POINTER(blk_find))
blk_editor_find_get = _declare("blk_editor_find_get", blk_result, c_void_p, POINTER(blk_find))
blk_editor_selections = _declare("blk_editor_selections", c_uint32, c_void_p, POINTER(blk_selection), c_uint32)
class blk_range(_Struct):
    _fields_ = [
        ("start", c_uint64),
        ("end", c_uint64),
    ]


class blk_line_range(_Struct):
    _fields_ = [
        ("start", c_uint32),
        ("end", c_uint32),
    ]


blk_first_word = CFUNCTYPE(c_uint64, c_void_p, c_void_p, c_uint64)
blk_editor_link = _declare("blk_editor_link", blk_result, c_void_p, POINTER(blk_range), c_uint32, blk_first_word, c_void_p)
blk_editor_linked = _declare("blk_editor_linked", c_uint32, c_void_p, POINTER(blk_range), c_uint32)
blk_editor_word = _declare("blk_editor_word", blk_result, c_void_p, c_uint64, POINTER(blk_range))
blk_editor_block = _declare("blk_editor_block", blk_result, c_void_p, c_uint64, POINTER(blk_range))
blk_editor_new_line_indent = _declare("blk_editor_new_line_indent", blk_result, c_void_p, c_uint64, c_uint32, c_uint32, c_uint32, POINTER(c_uint32))
class blk_block_indent(_Struct):
    _fields_ = [
        ("inside", c_uint32),
        ("after", c_uint32),
    ]


blk_editor_new_block_indent = _declare("blk_editor_new_block_indent", blk_result, c_void_p, c_uint64, c_uint32, c_uint32, c_uint32, POINTER(blk_block_indent))
class blk_copied(_Struct):
    _fields_ = [
        ("start", c_uint64),
        ("end", c_uint64),
        ("is_line", c_uint32),
        ("reserved", c_uint32),
    ]


blk_editor_copied = _declare("blk_editor_copied", c_uint32, c_void_p, POINTER(blk_copied), c_uint32)
BLK_FULL_NONE = 0
BLK_FULL_FIXED = 1
BLK_FULL_TEXT = 2
BLK_FULL_UNDO_STEPS = 3
BLK_FULL_ANCHORS = 4
BLK_FULL_EDITS = 5
BLK_FULL_EDITS_TEXT = 6
BLK_FULL_LINE = 7
BLK_FULL_SORT_LINES = 8
BLK_FULL_FIND = 9
BLK_FULL_SNIPPET_MARKERS = 10
BLK_FULL_SNIPPET_BYTES = 11
BLK_FULL_SNIPPET_EDITS = 12
BLK_FULL_OTHER_EDITS = 13
BLK_FULL_AUTHOR = 14
class blk_editor_answer(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("cursors_left_out", c_uint32),
        ("missing_bytes", c_uint64),
        ("undo_forgotten", c_uint32),
        ("is_almost_full", c_uint32),
        ("line_needed", c_uint32),
        ("is_open", c_uint32),
        ("is_showing_find_options", c_uint32),
        ("text_done", c_uint32),
        ("transforms_left_out", c_uint32),
        ("reserved", c_uint32),
        ("is_edited", c_uint32),
        ("limit_full", c_uint32),
    ]


blk_editor_select = _declare("blk_editor_select", blk_result, c_void_p, POINTER(blk_selection), c_uint32, POINTER(blk_editor_answer))
BLK_DO_MOVE_TO = 0
BLK_DO_LAST_MOVE_TO = 1
BLK_DO_LEFT = 2
BLK_DO_RIGHT = 3
BLK_DO_LEFT_HALF = 4
BLK_DO_RIGHT_HALF = 5
BLK_DO_UP = 6
BLK_DO_DOWN = 7
BLK_DO_BLANK_BEFORE = 8
BLK_DO_BLANK_AFTER = 9
BLK_DO_ROW_START = 10
BLK_DO_ROW_FIRST_TEXT = 11
BLK_DO_ROW_CENTER = 12
BLK_DO_ROW_END = 13
BLK_DO_ROW_LAST_TEXT = 14
BLK_DO_HOME = 15
BLK_DO_END = 16
BLK_DO_LINE_START = 17
BLK_DO_LINE_END = 18
BLK_DO_TOP = 19
BLK_DO_BOTTOM = 20
BLK_DO_SELECT_ALL = 21
BLK_DO_LINE_SELECT = 22
BLK_DO_LAST_LINE_SELECT = 23
BLK_DO_EXPAND_LINE = 24
BLK_DO_COLUMN_SELECT = 25
BLK_DO_COLUMN_LEFT = 26
BLK_DO_COLUMN_RIGHT = 27
BLK_DO_COLUMN_UP = 28
BLK_DO_COLUMN_DOWN = 29
BLK_DO_ADD_UP = 30
BLK_DO_ADD_DOWN = 31
BLK_DO_CREATE_CURSOR = 32
BLK_DO_WORD_LEFT = 33
BLK_DO_WORD_RIGHT = 34
BLK_DO_WORD_SELECT = 35
BLK_DO_LAST_WORD_SELECT = 36
BLK_DO_CANCEL = 37
BLK_DO_ONE_CURSOR = 38
BLK_DO_TYPE = 39
BLK_DO_DELETE_LEFT = 40
BLK_DO_DELETE_RIGHT = 41
BLK_DO_PASTE = 42
BLK_DO_CUT = 43
BLK_DO_TAB = 44
BLK_DO_OUTDENT = 45
BLK_DO_INDENT = 46
BLK_DO_COMPOSE_START = 47
BLK_DO_COMPOSE = 48
BLK_DO_COMPOSE_END = 49
BLK_DO_WORD_DELETE_LEFT = 50
BLK_DO_WORD_DELETE_RIGHT = 51
BLK_DO_DELETE_WORD = 52
BLK_DO_COPY_LINES = 53
BLK_DO_DUPLICATE = 54
BLK_DO_MOVE_LINES = 55
BLK_DO_SORT_LINES = 56
BLK_DO_DELETE_DUPLICATES = 57
BLK_DO_REVERSE_LINES = 58
BLK_DO_DELETE_LINES = 59
BLK_DO_LINE_BEFORE = 60
BLK_DO_LINE_AFTER = 61
BLK_DO_DELETE_ALL_LEFT = 62
BLK_DO_DELETE_ALL_RIGHT = 63
BLK_DO_JOIN_LINES = 64
BLK_DO_TRANSPOSE = 65
BLK_DO_CARET_LEFT = 66
BLK_DO_CARET_RIGHT = 67
BLK_DO_TRANSPOSE_LETTERS = 68
BLK_DO_CASE = 69
BLK_DO_LINE_COMMENT = 70
BLK_DO_BLOCK_COMMENT = 71
BLK_DO_TRIM_WHITESPACE = 72
BLK_DO_CURSOR_UNDO = 73
BLK_DO_CURSOR_REDO = 74
BLK_DO_UNDO = 75
BLK_DO_REDO = 76
BLK_DO_INDENTATION_TO_SPACES = 77
BLK_DO_INDENTATION_TO_TABS = 78
BLK_DO_REINDENT = 79
BLK_DO_REINDENT_SELECTED = 80
BLK_DO_SEQUENCE_CONTINUE = 81
BLK_DO_SEQUENCE_CANCEL = 82
BLK_DO_ADD_NEXT_MATCH = 83
BLK_DO_ADD_PREVIOUS_MATCH = 84
BLK_DO_MOVE_NEXT_MATCH = 85
BLK_DO_MOVE_PREVIOUS_MATCH = 86
BLK_DO_SELECT_MATCHES = 87
BLK_DO_SNIPPET_NEXT = 88
BLK_DO_SNIPPET_PREVIOUS = 89
BLK_DO_SNIPPET_FINISH = 90
BLK_DO_SNIPPET_LEAVE = 91
BLK_DO_MARK_SET = 92
BLK_DO_MARK_GO = 93
BLK_DO_MARK_SELECT = 94
BLK_DO_MARK_CANCEL = 95
BLK_DO_DROP_NOTHING = 96
BLK_DO_DROP = 97
BLK_DO_VALUE_PREVIOUS = 98
BLK_DO_VALUE_NEXT = 99
BLK_DO_FINAL_BREAK = 100
BLK_DO_UNUSUAL_BREAKS = 101
BLK_DO_BRACKET_JUMP = 102
BLK_DO_BRACKET_SELECT = 103
BLK_DO_BRACKET_SELECT_INSIDE = 104
BLK_DO_BRACKET_REMOVE = 105
BLK_DO_GROW = 106
BLK_DO_SHRINK = 107
BLK_DO_ADD_LINE_ENDS = 108
BLK_DO_ADD_TO_BOTTOM = 109
BLK_DO_ADD_TO_TOP = 110
BLK_DO_NEXT_CURSOR = 111
BLK_DO_PREVIOUS_CURSOR = 112
BLK_DO_LINE_BREAK = 113
BLK_HOW_SELECTING = 1
BLK_HOW_STICKY = 2
BLK_HOW_PAGED = 4
BLK_HOW_WHOLE_LINE = 8
BLK_HOW_CONTINUING = 16
BLK_HOW_KEYBOARD = 32
BLK_HOW_WHOLE_LINE_TEXT = 64
BLK_HOW_BLOCK = 128
BLK_HOW_SPACING = 256
BLK_HOW_WORD_ONLY = 512
BLK_HOW_DOWN = 1024
BLK_HOW_AUTO_SAVE = 2048
BLK_HOW_WITHOUT_TOKENS = 4096
BLK_HOW_COPYING = 8192
BLK_HOW_KEEPING_STRINGS = 16384
BLK_WORD_START = 0
BLK_WORD_START_FAST = 1
BLK_WORD_END = 2
BLK_WORD_ACCESSIBLE = 3
BLK_WORD_PART = 4
BLK_CASE_UPPER = 0
BLK_CASE_LOWER = 1
BLK_CASE_TITLE = 2
BLK_CASE_SNAKE = 3
BLK_CASE_CAMEL = 4
BLK_CASE_PASCAL = 5
BLK_CASE_KEBAB = 6
BLK_COMMENT_TOGGLE = 0
BLK_COMMENT_ADD = 1
BLK_COMMENT_REMOVE = 2
class blk_piece(_Struct):
    _fields_ = [
        ("text", c_void_p),
        ("text_bytes", c_uint64),
    ]


class blk_editor_command(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("kind", c_uint32),
        ("flags", c_uint32),
        ("count", c_uint32),
        ("place", c_uint64),
        ("from_", c_uint64),
        ("text_bytes", c_uint64),
        ("visible", c_uint32),
        ("way", c_uint32),
        ("texts_count", c_uint32),
        ("units_before", c_uint32),
        ("units_after", c_uint32),
        ("units_moved", c_int32),
        ("aside", c_uint32),
        ("reserved", c_uint32),
        ("text", c_void_p),
        ("texts", POINTER(blk_piece)),
    ]


blk_editor_do = _declare("blk_editor_do", blk_result, c_void_p, POINTER(blk_editor_command), POINTER(blk_editor_answer))
BLK_PAIR_DOES_NOTHING = 0
BLK_PAIR_CLOSES = 1
BLK_PAIR_GOES_OVER = 2
blk_editor_pair_typed = _declare("blk_editor_pair_typed", blk_result, c_void_p, c_uint64, blk_piece, c_uint32, POINTER(c_uint32), POINTER(blk_piece))
blk_editor_pair_deleted = _declare("blk_editor_pair_deleted", blk_result, c_void_p, c_uint64, POINTER(blk_range))
blk_editor_pair_closed = _declare("blk_editor_pair_closed", blk_result, c_void_p, c_uint64, blk_range)
blk_editor_pairs_count = _declare("blk_editor_pairs_count", c_uint32, c_void_p)
BLK_NEXT_END = 0
BLK_NEXT_WIDTHS = 1
BLK_NEXT_COLOURS = 2
BLK_NEXT_ROOM = 3
blk_editor_command_next = _declare("blk_editor_command_next", c_uint32, POINTER(blk_editor_command), blk_result, POINTER(blk_editor_answer))
blk_editor_edit = _declare("blk_editor_edit", blk_result, c_void_p, POINTER(blk_edit), c_uint32, POINTER(blk_editor_answer))
blk_editor_typing_start = _declare("blk_editor_typing_start", blk_result, c_void_p, blk_piece)
blk_editor_typing_end = _declare("blk_editor_typing_end", None, c_void_p)
BLK_SNIPPET_KEEPING_BLANKS = 1
BLK_SNIPPET_JOINED_TO_LAST = 2
BLK_SNIPPET_JOINED_TO_NEXT = 4
BLK_SNIPPET_HAS_TIME = 8
BLK_SNIPPET_HAS_RANDOM = 16
BLK_SNIPPET_WINDOWS_PATHS = 32
BLK_SNIPPET_WITHOUT_TOKENS = 64
BLK_BLANKS_USUAL = 0
BLK_BLANKS_ADJUSTED = 1
BLK_BLANKS_KEPT = 2
class blk_snippet_edit(_Struct):
    _fields_ = [
        ("start", c_uint64),
        ("end", c_uint64),
        ("text", blk_piece),
        ("blanks", c_uint32),
        ("reserved", c_uint32),
    ]


class blk_snippet(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("flags", c_uint32),
        ("text", blk_piece),
        ("edits", POINTER(blk_snippet_edit)),
        ("edits_count", c_uint32),
        ("units_before", c_uint32),
        ("units_after", c_uint32),
        ("offset_minutes", c_int32),
        ("time_ms", c_int64),
        ("random_first", c_uint64),
        ("random_second", c_uint64),
        ("path", blk_piece),
        ("relative_path", blk_piece),
        ("workspace_name", blk_piece),
        ("workspace_folder", blk_piece),
        ("clipboard", blk_piece),
        ("timezone", blk_piece),
    ]


blk_editor_snippet = _declare("blk_editor_snippet", blk_result, c_void_p, POINTER(blk_snippet), POINTER(blk_editor_answer))
class blk_snippet_state(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("is_open", c_uint32),
        ("has_previous", c_uint32),
        ("has_next", c_uint32),
        ("options_count", c_uint32),
        ("reserved", c_uint32),
        ("choice_start", c_uint64),
        ("choice_end", c_uint64),
    ]


blk_editor_snippet_state = _declare("blk_editor_snippet_state", blk_result, c_void_p, POINTER(blk_snippet_state))
blk_editor_snippet_option = _declare("blk_editor_snippet_option", blk_result, c_void_p, c_uint32, POINTER(blk_piece))
class blk_document_colours_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("lines_max", c_uint32),
        ("command_lines", c_uint32),
        ("language", c_uint32),
        ("allocator", blk_allocator),
        ("languages", c_void_p),
        ("document", c_void_p),
    ]


blk_document_colours_create = _declare("blk_document_colours_create", blk_result, POINTER(blk_document_colours_options), POINTER(c_void_p))
blk_document_colours_destroy = _declare("blk_document_colours_destroy", None, c_void_p)
blk_document_colours_language_set = _declare("blk_document_colours_language_set", blk_result, c_void_p, c_uint32)
blk_document_colours_run = _declare("blk_document_colours_run", c_uint32, c_void_p, c_uint32)
class blk_document_colours_info(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("lines_known", c_uint32),
        ("lines_max", c_uint32),
        ("is_full", c_uint32),
    ]


blk_document_colours_info_get = _declare("blk_document_colours_info_get", blk_result, c_void_p, POINTER(blk_document_colours_info))
blk_editor_colours_set = _declare("blk_editor_colours_set", blk_result, c_void_p, c_void_p)
blk_document_colours_type = _declare("blk_document_colours_type", blk_result, c_void_p, c_uint32, POINTER(c_void_p), POINTER(c_uint64))
class blk_document_brackets_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("brackets_max", c_uint32),
        ("allocator", blk_allocator),
        ("colours", c_void_p),
        ("languages", c_void_p),
        ("document", c_void_p),
        ("language", c_uint32),
        ("reserved", c_uint32),
    ]


blk_document_brackets_create = _declare("blk_document_brackets_create", blk_result, POINTER(blk_document_brackets_options), POINTER(c_void_p))
blk_document_brackets_destroy = _declare("blk_document_brackets_destroy", None, c_void_p)
blk_document_brackets_run = _declare("blk_document_brackets_run", c_uint32, c_void_p, c_uint32)
class blk_document_brackets_info(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("lines_known", c_uint32),
        ("version", c_uint64),
        ("is_full", c_uint32),
        ("reserved", c_uint32),
    ]


blk_document_brackets_info_get = _declare("blk_document_brackets_info_get", blk_result, c_void_p, POINTER(blk_document_brackets_info))
class blk_bracket_pair(_Struct):
    _fields_ = [
        ("open", blk_range),
        ("close", blk_range),
        ("end", c_uint64),
        ("level", c_uint32),
        ("level_same", c_uint32),
        ("is_closed", c_uint32),
        ("reserved", c_uint32),
    ]


BLK_BRACKET_BESIDE = 0
BLK_BRACKET_ENCLOSING = 1
BLK_BRACKET_AROUND = 2
blk_document_brackets_pair = _declare("blk_document_brackets_pair", blk_result, c_void_p, c_uint32, c_uint64, POINTER(blk_bracket_pair))
blk_document_brackets_next = _declare("blk_document_brackets_next", blk_result, c_void_p, c_uint64, c_uint32, POINTER(blk_range))
blk_editor_brackets_set = _declare("blk_editor_brackets_set", blk_result, c_void_p, c_void_p)
BLK_CODE_PLAIN = 0
BLK_CODE_COMMENT = 1
BLK_CODE_STRING = 2
BLK_CODE_REGEX = 3
BLK_LANGUAGE_OF_TEXT = 4294967295
class blk_code_token(_Struct):
    _fields_ = [
        ("start", c_uint32),
        ("language", c_uint32),
        ("kind", c_uint32),
        ("type", c_uint32),
        ("has_brackets", c_uint32),
    ]


class blk_code_inserted(_Struct):
    _fields_ = [
        ("line", c_uint32),
        ("column", c_uint32),
        ("letter", c_uint32),
        ("kind", c_uint32),
    ]


class blk_code_tokens(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("lines_count", c_uint32),
        ("version", c_uint64),
        ("tokens", POINTER(blk_code_token)),
        ("line_first", POINTER(c_uint32)),
        ("inserted", POINTER(blk_code_inserted)),
        ("tokens_count", c_uint32),
        ("inserted_count", c_uint32),
    ]


blk_editor_tokens_set = _declare("blk_editor_tokens_set", blk_result, c_void_p, POINTER(blk_code_tokens))
class blk_code_need(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("line", c_uint32),
        ("column", c_uint32),
        ("letter", c_uint32),
    ]


blk_editor_tokens_need = _declare("blk_editor_tokens_need", blk_result, c_void_p, POINTER(blk_code_need))
blk_document_brackets_tokens_set = _declare("blk_document_brackets_tokens_set", blk_result, c_void_p, POINTER(blk_code_tokens), c_uint32, c_uint32)
class blk_mark(_Struct):
    _fields_ = [
        ("index", c_uint32),
        ("age", c_uint32),
    ]


BLK_MARK_START_AFTER = 1
BLK_MARK_END_AFTER = 2
BLK_MARK_COLLAPSES = 4
BLK_PAINT_TEXT = 1
BLK_PAINT_BACK = 2
BLK_PAINT_BLOCK = 4
BLK_PAINT_BEFORE = 8
BLK_PAINT_AFTER = 16
BLK_PAINT_GLYPH = 32
BLK_PAINT_LINES = 64
BLK_PAINT_FIRST_LINE = 128
BLK_PAINT_MARGIN = 256
BLK_PAINT_NUMBER = 512
BLK_PAINT_RULER = 1024
BLK_PAINT_MINIMAP = 2048
BLK_DECORATION_WHOLE_LINE = 1
BLK_DECORATION_SHOW_EMPTY = 2
BLK_DECORATION_MOVES_LETTERS = 4
BLK_DECORATION_HIDE_IN_COMMENT = 8
BLK_DECORATION_HIDE_IN_STRING = 16
BLK_DECORATION_IS_PROBLEM = 32
BLK_DECORATION_IS_FONT = 64
BLK_DECORATION_KEEPS_LANE = 128
BLK_DECORATION_FROM_LEFT = 256
BLK_DECORATION_FROM_RIGHT = 512
BLK_GIVEN_LAYERS = 2
class blk_given_token(_Struct):
    _fields_ = [
        ("start", c_uint32),
        ("end", c_uint32),
        ("value", c_uint32),
    ]


class blk_given_answer(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("count", c_uint32),
        ("version", c_uint64),
        ("start", c_uint64),
        ("end", c_uint64),
        ("tokens", POINTER(blk_given_token)),
    ]


BLK_GIVEN_KEEPS_LINES = 1
blk_given_create = _declare("blk_given_create", blk_result, POINTER(blk_allocator), c_void_p, c_uint32, c_uint32, POINTER(c_void_p))
blk_given_destroy = _declare("blk_given_destroy", None, c_void_p)
blk_given_set = _declare("blk_given_set", blk_result, c_void_p, POINTER(blk_given_answer), POINTER(c_uint32))
blk_given_clear = _declare("blk_given_clear", None, c_void_p)
blk_server_value = CFUNCTYPE(c_uint32, c_void_p, c_uint32, c_uint32)
class blk_server_tokens(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("encoding", c_uint32),
        ("numbers", POINTER(c_uint32)),
        ("count", c_uint32),
        ("reserved", c_uint32),
        ("value_of", blk_server_value),
        ("context", c_void_p),
    ]


blk_server_tokens_read = _declare("blk_server_tokens_read", blk_result, c_void_p, POINTER(blk_server_tokens), POINTER(blk_given_token), POINTER(c_uint32), POINTER(c_uint32))
class blk_server_edit(_Struct):
    _fields_ = [
        ("start", c_uint32),
        ("removed", c_uint32),
        ("numbers", POINTER(c_uint32)),
        ("count", c_uint32),
        ("reserved", c_uint32),
    ]


class blk_server_change(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("count", c_uint32),
        ("numbers", POINTER(c_uint32)),
        ("edits", POINTER(blk_server_edit)),
        ("edits_count", c_uint32),
        ("reserved", c_uint32),
    ]


blk_server_tokens_change = _declare("blk_server_tokens_change", blk_result, POINTER(blk_server_change), POINTER(c_uint32), c_uint32, POINTER(c_uint32))
class blk_decoration(_Struct):
    _fields_ = [
        ("look", c_uint32),
        ("owner", c_uint32),
        ("order", c_int32),
        ("paint", c_uint32),
        ("flags", c_uint32),
        ("lane", c_uint32),
    ]


class blk_decoration_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("marks", c_uint32),
        ("start", c_uint64),
        ("end", c_uint64),
        ("decoration", blk_decoration),
    ]


blk_decorations_create = _declare("blk_decorations_create", blk_result, POINTER(blk_allocator), c_void_p, c_uint32, POINTER(c_void_p))
blk_decorations_destroy = _declare("blk_decorations_destroy", None, c_void_p)
blk_decorations_add = _declare("blk_decorations_add", blk_result, c_void_p, POINTER(blk_decoration_options), POINTER(blk_mark))
blk_decorations_change = _declare("blk_decorations_change", blk_result, c_void_p, blk_mark, POINTER(blk_decoration_options))
blk_decorations_remove = _declare("blk_decorations_remove", blk_result, c_void_p, blk_mark)
blk_decorations_clear = _declare("blk_decorations_clear", None, c_void_p, c_uint32)
blk_decorations_get = _declare("blk_decorations_get", blk_result, c_void_p, blk_mark, POINTER(blk_decoration_options))
class blk_decoration_found(_Struct):
    _fields_ = [
        ("mark", blk_mark),
        ("start", c_uint64),
        ("end", c_uint64),
        ("decoration", blk_decoration),
    ]


blk_decorations_find = _declare("blk_decorations_find", c_uint32, c_void_p, c_uint64, c_uint64, POINTER(blk_decoration_found), c_uint32)
BLK_WRAP_OFF = 0
BLK_WRAP_ON = 1
BLK_WRAP_COLUMN = 2
BLK_WRAP_BOUNDED = 3
BLK_WRAP_INHERIT = 4
BLK_WRAP_INDENT_NONE = 0
BLK_WRAP_INDENT_SAME = 1
BLK_WRAP_INDENT_ONE = 2
BLK_WRAP_INDENT_DEEP = 3
BLK_WHITESPACE_NONE = 0
BLK_WHITESPACE_BOUNDARY = 1
BLK_WHITESPACE_SELECTED = 2
BLK_WHITESPACE_TRAILING = 3
BLK_WHITESPACE_ALL = 4
BLK_VIEW_MEASURES_LETTERS = 1
BLK_VIEW_KEEPS_WORDS = 2
BLK_VIEW_CUTS_ESCAPED = 4
BLK_VIEW_WRAP_INDICATOR = 8
BLK_VIEW_PAST_LAST_LINE = 16
BLK_VIEW_ROWS_AROUND_ALWAYS = 32
BLK_VIEW_SHOWS_CONTROL = 64
BLK_VIEW_HIDES_PROBLEMS = 128
BLK_VIEW_HIDES_FONTS = 256
BLK_VIEW_IS_FOR_LONG_LINES = 512
BLK_VIEW_KEEPS_BREAKS = 1024
BLK_DIRECTION_FROM_LEFT = 0
BLK_DIRECTION_FROM_RIGHT = 1
BLK_DIRECTION_BY_TEXT = 2
class blk_view_settings(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("flags", c_uint32),
        ("width", c_uint32),
        ("height", c_uint32),
        ("row_height", c_uint32),
        ("units", c_uint32),
        ("narrow", c_uint32),
        ("wide", c_uint32),
        ("control", c_uint32),
        ("wrap", c_uint32),
        ("wrap_override_first", c_uint32),
        ("wrap_override_last", c_uint32),
        ("wrap_column", c_uint32),
        ("wrap_indent", c_uint32),
        ("space_top", c_uint32),
        ("space_bottom", c_uint32),
        ("bar_width", c_uint32),
        ("bar_height", c_uint32),
        ("columns_after", c_uint32),
        ("rows_around", c_uint32),
        ("reveal_left", c_uint32),
        ("reveal_right", c_uint32),
        ("whitespace", c_uint32),
        ("row_bytes_max", c_uint32),
        ("colour_lines", c_uint32),
        ("owner", c_uint32),
        ("break_before", blk_piece),
        ("break_after", blk_piece),
        ("direction", c_uint32),
        ("reserved", c_uint32),
    ]


blk_view_settings_usual = _declare("blk_view_settings_usual", blk_result, POINTER(blk_view_settings))
class blk_view_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("spans_max", c_uint32),
        ("zones_max", c_uint32),
        ("tall_max", c_uint32),
        ("hints_max", c_uint32),
        ("hint_bytes_max", c_uint32),
        ("letters_max", c_uint32),
        ("rows_max", c_uint32),
        ("text_bytes_max", c_uint32),
        ("row_bytes_max", c_uint32),
        ("pieces_max", c_uint32),
        ("tokens_max", c_uint32),
        ("decorations_max", c_uint32),
        ("selections_max", c_uint32),
        ("guides_max", c_uint32),
        ("reserved", c_uint32),
        ("allocator", blk_allocator),
        ("editor", c_void_p),
        ("settings", POINTER(blk_view_settings)),
        ("bidi_bytes_max", c_uint32),
        ("reserved_more", c_uint32),
    ]


BLK_FOLLOWERS_MAX = 32
blk_view_create = _declare("blk_view_create", blk_result, POINTER(blk_view_options), POINTER(c_void_p))
blk_view_destroy = _declare("blk_view_destroy", None, c_void_p)
blk_view_editor = _declare("blk_view_editor", c_void_p, c_void_p)
blk_view_use_start = _declare("blk_view_use_start", None, c_void_p)
blk_view_use_end = _declare("blk_view_use_end", None, c_void_p)
blk_view_settings_set = _declare("blk_view_settings_set", blk_result, c_void_p, POINTER(blk_view_settings))
blk_view_settings_get = _declare("blk_view_settings_get", blk_result, c_void_p, POINTER(blk_view_settings))
blk_view_decorations_set = _declare("blk_view_decorations_set", blk_result, c_void_p, c_void_p)
blk_view_given_set = _declare("blk_view_given_set", blk_result, c_void_p, c_uint32, c_void_p)
BLK_BRACKETS_SHOW_NEVER = 0
BLK_BRACKETS_SHOW_NEAR = 1
BLK_BRACKETS_SHOW_ALWAYS = 2
class blk_bracket_looks(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("shows", c_uint32),
        ("match", blk_decoration),
        ("look_first", c_uint32),
        ("looks_count", c_uint32),
        ("look_unexpected", c_uint32),
        ("order", c_int32),
        ("is_by_kind", c_uint32),
    ]


blk_view_brackets_set = _declare("blk_view_brackets_set", blk_result, c_void_p, POINTER(blk_bracket_looks))
blk_view_brackets_get = _declare("blk_view_brackets_get", blk_result, c_void_p, POINTER(blk_bracket_looks))
class blk_view_info(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("rows_count", c_uint32),
        ("height", c_uint64),
        ("scroll_top", c_uint64),
        ("width", c_uint32),
        ("scroll_left", c_uint32),
        ("columns_seen", c_uint32),
        ("wrap_column", c_uint32),
        ("is_wrapping_at_width", c_uint32),
        ("page_size", c_uint32),
        ("zones_width", c_uint32),
        ("rows_seen", c_uint32),
    ]


blk_view_info_get = _declare("blk_view_info_get", blk_result, c_void_p, POINTER(blk_view_info))
BLK_GUIDES_INDENTS = 1
BLK_GUIDES_PAIRS = 2
BLK_GUIDES_PAIR_ACTIVE = 4
BLK_GUIDES_ACROSS = 8
BLK_GUIDES_ACROSS_ACTIVE = 16
BLK_GUIDES_LIGHT_PAIR = 32
BLK_GUIDES_LIGHT_INDENT = 64
BLK_GUIDES_LIGHT_BOTH = 128
BLK_GUIDES_BY_KIND = 256
BLK_GUIDE_INDENT = 0
BLK_GUIDE_PAIR = 1
BLK_GUIDE_TOP = 2
BLK_GUIDE_BOTTOM = 3
class blk_guide(_Struct):
    _fields_ = [
        ("row", c_uint32),
        ("kind", c_uint32),
        ("level", c_uint32),
        ("is_active", c_uint32),
        ("x", c_uint64),
        ("width", c_uint64),
    ]


class blk_guides(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("flags", c_uint32),
        ("row_first", c_uint32),
        ("rows_count", c_uint32),
        ("guides", POINTER(blk_guide)),
        ("guides_max", c_uint32),
        ("guides_count", c_uint32),
        ("has_more", c_uint32),
        ("is_guess", c_uint32),
    ]


blk_view_guides = _declare("blk_view_guides", blk_result, c_void_p, POINTER(blk_guides))
blk_view_step = _declare("blk_view_step", c_uint32, c_void_p)
BLK_FONT_NORMAL = 0
BLK_FONT_BOLD = 1
BLK_FONT_ITALIC = 2
BLK_FONT_BOLD_ITALIC = 3
class blk_letter_width(_Struct):
    _fields_ = [
        ("text", c_uint8 * 32),
        ("text_bytes", c_uint32),
        ("font", c_uint32),
        ("width", c_uint32),
        ("reserved", c_uint32),
    ]


blk_view_widths_missing = _declare("blk_view_widths_missing", c_uint32, c_void_p, POINTER(blk_letter_width), c_uint32)
blk_view_widths_set = _declare("blk_view_widths_set", blk_result, c_void_p, POINTER(blk_letter_width), c_uint32)
blk_view_widths_clear = _declare("blk_view_widths_clear", None, c_void_p)
blk_view_scroll_set = _declare("blk_view_scroll_set", blk_result, c_void_p, c_uint64, c_uint64)
blk_view_widest_add = _declare("blk_view_widest_add", None, c_void_p, c_uint32)
BLK_REVEAL_NEAREST = 0
BLK_REVEAL_CENTER = 1
BLK_REVEAL_CENTER_OUTSIDE = 2
BLK_REVEAL_TOP = 3
BLK_REVEAL_BOTTOM = 4
BLK_REVEAL_NEAR_TOP = 5
BLK_REVEAL_NEAR_TOP_OUTSIDE = 6
BLK_REVEAL_IS_MINIMAL = 1
BLK_REVEAL_IS_MOUSE = 2
BLK_REVEAL_IS_VERTICAL = 4
blk_view_reveal = _declare("blk_view_reveal", blk_result, c_void_p, c_uint64, c_uint64, c_uint32, c_uint32)
blk_view_lines_hide = _declare("blk_view_lines_hide", blk_result, c_void_p, c_uint32, c_uint32)
blk_view_lines_show = _declare("blk_view_lines_show", blk_result, c_void_p, c_uint32, c_uint32)
BLK_STOPS_BOTH = 0
BLK_STOPS_RIGHT = 1
BLK_STOPS_LEFT = 2
BLK_STOPS_NONE = 3
class blk_hint(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("marks", c_uint32),
        ("start", c_uint64),
        ("end", c_uint64),
        ("is_after", c_uint32),
        ("stops", c_uint32),
        ("look", c_uint32),
        ("width", c_uint32),
        ("text", blk_piece),
    ]


blk_view_hint_add = _declare("blk_view_hint_add", blk_result, c_void_p, POINTER(blk_hint), POINTER(blk_mark))
blk_view_hint_remove = _declare("blk_view_hint_remove", blk_result, c_void_p, blk_mark)
BLK_ROW_PARTS = 65536
BLK_ZONE_IN_ROWS = 1
BLK_ZONE_IS_FIRST = 2
BLK_ZONE_IN_HIDDEN = 4
BLK_ZONE_AT_LEFT = 8
class blk_zone(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("flags", c_uint32),
        ("place", c_uint64),
        ("height", c_uint32),
        ("min_width", c_uint32),
        ("ordinal", c_int32),
        ("look", c_uint32),
    ]


blk_view_zone_add = _declare("blk_view_zone_add", blk_result, c_void_p, POINTER(blk_zone), POINTER(blk_mark))
blk_view_zone_change = _declare("blk_view_zone_change", blk_result, c_void_p, blk_mark, c_uint32)
blk_view_zone_remove = _declare("blk_view_zone_remove", blk_result, c_void_p, blk_mark)
blk_view_tall_add = _declare("blk_view_tall_add", blk_result, c_void_p, c_uint64, c_uint64, c_uint32, POINTER(blk_mark))
blk_view_tall_remove = _declare("blk_view_tall_remove", blk_result, c_void_p, blk_mark)
class blk_view_hit(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("aside", c_uint32),
        ("place", c_uint64),
        ("visible", c_uint32),
        ("row", c_uint32),
        ("line", c_uint32),
        ("is_past_row", c_uint32),
        ("is_past_end", c_uint32),
        ("is_in_zone", c_uint32),
        ("zone", blk_mark),
    ]


blk_view_hit_get = _declare("blk_view_hit_get", blk_result, c_void_p, c_int32, c_int32, POINTER(blk_view_hit))
class blk_view_box(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("left", c_uint32),
        ("top", c_uint64),
        ("height", c_uint32),
        ("row", c_uint32),
        ("flags", c_uint32),
        ("reserved", c_uint32),
    ]


BLK_BOX_IS_FROM_RIGHT = 1
BLK_BOX_LINE_FROM_RIGHT = 2
blk_view_box_get = _declare("blk_view_box_get", blk_result, c_void_p, c_uint64, c_uint32, POINTER(blk_view_box))
class blk_reader_page(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("rows_before", c_uint32),
        ("start", c_uint64),
        ("end", c_uint64),
        ("selection", blk_selection),
        ("skipped_start", c_uint64),
        ("skipped_end", c_uint64),
        ("is_last_line_empty", c_uint32),
        ("reserved", c_uint32),
    ]


blk_view_reader_page = _declare("blk_view_reader_page", blk_result, c_void_p, c_uint32, POINTER(blk_reader_page))
class blk_row_range(_Struct):
    _fields_ = [
        ("start", c_uint32),
        ("end", c_uint32),
    ]


BLK_FRAME_ROW_IS_LAST = 1
BLK_FRAME_ROW_IS_CUT = 2
BLK_FRAME_ROW_IS_LATE = 4
BLK_FRAME_ROW_MOVES_LETTERS = 8
BLK_FRAME_ROW_IS_FINAL = 16
BLK_FRAME_ROW_IS_ORDERED = 32
BLK_FRAME_ROW_FROM_RIGHT = 64
class blk_frame_row(_Struct):
    _fields_ = [
        ("stamp", c_uint64),
        ("top", c_uint64),
        ("height", c_uint32),
        ("row", c_uint32),
        ("line", c_uint32),
        ("row_in_line", c_uint32),
        ("start_width", c_uint64),
        ("width_before", c_uint64),
        ("width", c_uint64),
        ("text", c_uint32),
        ("bytes", c_uint32),
        ("pieces", c_uint32),
        ("pieces_count", c_uint32),
        ("decorations", c_uint32),
        ("decorations_count", c_uint32),
        ("flags", c_uint32),
        ("reserved", c_uint32),
    ]


BLK_PIECE_BLANKS = 1
BLK_PIECE_CONTROL = 2
BLK_PIECE_BEFORE = 4
BLK_PIECE_AFTER = 8
BLK_PIECE_WIDTH = 16
BLK_PIECE_NO_TYPE = 4294967295
class blk_row_piece(_Struct):
    _fields_ = [
        ("range", blk_row_range),
        ("token", c_uint32),
        ("flags", c_uint32),
        ("looks", c_uint32),
        ("looks_count", c_uint32),
        ("given", c_uint32 * 2),
    ]


BLK_ROW_STARTS = 1
BLK_ROW_ENDS = 2
BLK_ROW_IS_HIDDEN = 4
class blk_row_decoration(_Struct):
    _fields_ = [
        ("range", blk_row_range),
        ("decoration", blk_decoration),
        ("row_flags", c_uint32),
    ]


class blk_frame_zone(_Struct):
    _fields_ = [
        ("zone", blk_mark),
        ("look", c_uint32),
        ("height", c_uint32),
        ("top", c_uint64),
    ]


class blk_frame_selection(_Struct):
    _fields_ = [
        ("selection", c_uint32),
        ("row", c_uint32),
        ("range", blk_row_range),
        ("row_flags", c_uint32),
    ]


class blk_frame_cursor(_Struct):
    _fields_ = [
        ("selection", c_uint32),
        ("row", c_uint32),
        ("at", c_uint32),
    ]


class blk_frame(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("left_out", c_uint32),
        ("scroll_top", c_uint64),
        ("scroll_left", c_uint32),
        ("is_late", c_uint32),
        ("rows_count", c_uint32),
        ("text_bytes", c_uint32),
        ("pieces_count", c_uint32),
        ("looks_count", c_uint32),
        ("decorations_count", c_uint32),
        ("zones_count", c_uint32),
        ("selections_count", c_uint32),
        ("cursors_count", c_uint32),
        ("rows", POINTER(blk_frame_row)),
        ("text", c_void_p),
        ("pieces", POINTER(blk_row_piece)),
        ("looks", POINTER(c_uint32)),
        ("decorations", POINTER(blk_row_decoration)),
        ("zones", POINTER(blk_frame_zone)),
        ("selections", POINTER(blk_frame_selection)),
        ("cursors", POINTER(blk_frame_cursor)),
        ("widths_left_out", c_uint32),
        ("reserved", c_uint32),
    ]


blk_view_frame = _declare("blk_view_frame", blk_result, c_void_p, POINTER(blk_frame))
class blk_row_letter(_Struct):
    _fields_ = [
        ("range", blk_row_range),
        ("left", c_uint64),
        ("right", c_uint64),
    ]


blk_view_letters = _declare("blk_view_letters", blk_result, c_void_p, c_uint32, c_uint32, POINTER(blk_row_letter), c_uint32, POINTER(c_uint32))
class blk_row_run(_Struct):
    _fields_ = [
        ("range", blk_row_range),
        ("left", c_uint64),
        ("right", c_uint64),
        ("level", c_uint32),
        ("reserved", c_uint32),
    ]


blk_view_runs = _declare("blk_view_runs", blk_result, c_void_p, c_uint32, c_uint32, POINTER(blk_row_run), c_uint32, POINTER(c_uint32))
class blk_row_box(_Struct):
    _fields_ = [
        ("left", c_uint64),
        ("right", c_uint64),
    ]


blk_view_boxes = _declare("blk_view_boxes", blk_result, c_void_p, c_uint32, blk_row_range, POINTER(blk_row_box), c_uint32, POINTER(c_uint32))
class blk_ruler_part(_Struct):
    _fields_ = [
        ("from_", c_uint32),
        ("to", c_uint32),
    ]


class blk_ruler_mark(_Struct):
    _fields_ = [
        ("part", blk_ruler_part),
        ("look", c_uint32),
        ("order", c_int32),
        ("lane", c_uint32),
    ]


blk_view_ruler = _declare("blk_view_ruler", c_uint32, c_void_p, c_uint32, c_uint32, POINTER(blk_ruler_mark), c_uint32)
blk_view_lanes = _declare("blk_view_lanes", c_uint32, c_void_p, POINTER(c_uint32))
blk_view_lanes_at = _declare("blk_view_lanes_at", c_uint32, c_void_p, c_uint32, c_uint32)
class blk_finding_looks(_Struct):
    _fields_ = [
        ("match", blk_decoration),
        ("current", blk_decoration),
        ("current_line", blk_decoration),
        ("scope", blk_decoration),
    ]


class blk_finding_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("text_bytes_max", c_uint32),
        ("allocator", blk_allocator),
        ("matches_max", c_uint32),
        ("shown_max", c_uint32),
        ("scopes_max", c_uint32),
        ("edits_max", c_uint32),
        ("written_bytes_max", c_uint32),
        ("selections_max", c_uint32),
        ("looks", blk_finding_looks),
    ]


blk_finding_create = _declare("blk_finding_create", blk_result, POINTER(blk_finding_options), POINTER(c_void_p))
blk_finding_destroy = _declare("blk_finding_destroy", None, c_void_p)
blk_finding_open = _declare("blk_finding_open", blk_result, c_void_p, c_void_p)
blk_finding_close = _declare("blk_finding_close", None, c_void_p)
BLK_FINDING_REGEX = 1
BLK_FINDING_WHOLE_WORD = 2
BLK_FINDING_MATCHING_CASE = 4
BLK_FINDING_KEEPING_CASE = 8
BLK_FINDING_LOOPING = 16
BLK_FINDING_MOVING = 32
class blk_finding_asked(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("flags", c_uint32),
        ("text", blk_piece),
        ("replacement", blk_piece),
    ]


blk_finding_change = _declare("blk_finding_change", blk_result, c_void_p, POINTER(blk_finding_asked))
blk_finding_scopes_set = _declare("blk_finding_scopes_set", blk_result, c_void_p, POINTER(blk_range), c_uint32, c_uint32)
BLK_FINDING_TRIMMED = 64
blk_finding_scopes_take = _declare("blk_finding_scopes_take", blk_result, c_void_p, c_uint32)
BLK_SEED_MULTIPLE = 1
BLK_SEED_ONLY_TAKEN = 2
BLK_SEED_REGEX = 4
blk_editor_seed = _declare("blk_editor_seed", blk_result, c_void_p, c_uint32, c_void_p, c_uint32, POINTER(c_uint32))
BLK_FINDING_SEARCH = 0
BLK_FINDING_NEXT = 1
BLK_FINDING_PREVIOUS = 2
BLK_FINDING_GO = 3
BLK_FINDING_REPLACE = 4
BLK_FINDING_REPLACE_ALL = 5
BLK_FINDING_SELECT_ALL = 6
blk_finding_do = _declare("blk_finding_do", blk_result, c_void_p, c_uint32, c_uint32)
blk_finding_moved = _declare("blk_finding_moved", blk_result, c_void_p)
blk_finding_step = _declare("blk_finding_step", c_uint32, c_void_p, c_uint32)
BLK_FINDING_IS_CUT = 1
BLK_FINDING_CAN_GO_NEXT = 2
BLK_FINDING_CAN_GO_BACK = 4
BLK_FINDING_HAS_SCOPES = 8
BLK_FINDING_IS_BUSY = 16
BLK_PATTERN_GOOD = 0
BLK_PATTERN_WRONG = 1
BLK_PATTERN_UNKNOWN = 2
BLK_PATTERN_TOO_LARGE = 3
class blk_finding_state(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("flags", c_uint32),
        ("count", c_uint32),
        ("at", c_uint32),
        ("pattern", c_uint32),
        ("lines_left", c_uint32),
        ("left_out", c_uint32),
        ("result", blk_result),
        ("missing_bytes", c_uint64),
        ("undo_forgotten", c_uint32),
        ("reserved", c_uint32),
    ]


blk_finding_get = _declare("blk_finding_get", blk_result, c_void_p, POINTER(blk_finding_state))
blk_finding_match = _declare("blk_finding_match", blk_result, c_void_p, c_uint32, POINTER(blk_range))
blk_view_finding_set = _declare("blk_view_finding_set", None, c_void_p, c_void_p)
class blk_document_indents_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("lines_max", c_uint32),
        ("line_bytes_max", c_uint32),
        ("language", c_uint32),
        ("allocator", blk_allocator),
        ("document", c_void_p),
        ("languages", c_void_p),
        ("reserved", c_uint64),
    ]


blk_document_indents_create = _declare("blk_document_indents_create", blk_result, POINTER(blk_document_indents_options), POINTER(c_void_p))
blk_document_indents_destroy = _declare("blk_document_indents_destroy", None, c_void_p)
blk_document_indents_run = _declare("blk_document_indents_run", c_uint32, c_void_p, c_uint32)
class blk_document_indents_info(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("lines_known", c_uint32),
        ("lines_max", c_uint32),
        ("is_full", c_uint32),
    ]


blk_document_indents_info_get = _declare("blk_document_indents_info_get", blk_result, c_void_p, POINTER(blk_document_indents_info))
blk_document_indents_language_set = _declare("blk_document_indents_language_set", blk_result, c_void_p, c_uint32)
blk_editor_indents_set = _declare("blk_editor_indents_set", blk_result, c_void_p, c_void_p)
BLK_FOLDS_OFF = 1
BLK_FOLDS_HAS_RANGES = 2
BLK_FOLDS_FOLDS_IMPORTS = 4
BLK_FOLDS_OPENS_AFTER_END = 8
class blk_folds_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("flags", c_uint32),
        ("limit", c_uint32),
        ("limit_max", c_uint32),
        ("kept_max", c_uint32),
        ("reserved", c_uint32),
        ("allocator", blk_allocator),
        ("editor", c_void_p),
    ]


blk_folds_create = _declare("blk_folds_create", blk_result, POINTER(blk_folds_options), POINTER(c_void_p))
blk_folds_destroy = _declare("blk_folds_destroy", None, c_void_p)
blk_folds_settings_set = _declare("blk_folds_settings_set", blk_result, c_void_p, c_uint32, c_uint32)
blk_folds_settings_get = _declare("blk_folds_settings_get", c_uint32, c_void_p, POINTER(c_uint32))
BLK_FOLDS_DONE = 0
BLK_FOLDS_MORE = 1
BLK_FOLDS_NEEDS_RANGES = 2
blk_folds_step = _declare("blk_folds_step", blk_result, c_void_p, POINTER(c_uint32))
BLK_FOLD_PLAIN = 0
BLK_FOLD_COMMENT = 1
BLK_FOLD_IMPORTS = 2
BLK_FOLD_REGION = 3
BLK_FOLD_OWN = 4
class blk_fold_given(_Struct):
    _fields_ = [
        ("start_line", c_uint32),
        ("end_line", c_uint32),
        ("reserved", c_uint32),
        ("kind", c_uint32),
    ]


blk_folds_give = _declare("blk_folds_give", blk_result, c_void_p, c_uint64, POINTER(blk_fold_given), c_uint32)
blk_folds_forget_given = _declare("blk_folds_forget_given", None, c_void_p)
BLK_FOLDS_ALL_LEVELS = 4294967295
BLK_FOLDS_DO_FOLD = 0
BLK_FOLDS_DO_UNFOLD = 1
BLK_FOLDS_DO_FOLD_UP = 2
BLK_FOLDS_DO_UNFOLD_UP = 3
BLK_FOLDS_DO_TOGGLE = 4
BLK_FOLDS_DO_FOLD_LEVEL = 5
BLK_FOLDS_DO_FOLD_ALL = 6
BLK_FOLDS_DO_UNFOLD_ALL = 7
BLK_FOLDS_DO_FOLD_REST = 8
BLK_FOLDS_DO_UNFOLD_REST = 9
BLK_FOLDS_DO_FOLD_COMMENTS = 10
BLK_FOLDS_DO_FOLD_REGIONS = 11
BLK_FOLDS_DO_UNFOLD_REGIONS = 12
BLK_FOLDS_DO_TOGGLE_IMPORTS = 13
BLK_FOLDS_DO_MAKE = 14
BLK_FOLDS_DO_REMOVE_MADE = 15
BLK_FOLDS_DO_GO_PARENT = 16
BLK_FOLDS_DO_GO_PREVIOUS = 17
BLK_FOLDS_DO_GO_NEXT = 18
class blk_folds_command(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("kind", c_uint32),
        ("levels", c_uint32),
        ("lines_count", c_uint32),
        ("lines", POINTER(c_uint32)),
    ]


blk_folds_do = _declare("blk_folds_do", blk_result, c_void_p, POINTER(blk_folds_command))
BLK_FOLDS_PRESS_ICON = 0
BLK_FOLDS_PRESS_END = 1
BLK_FOLDS_PRESS_AFTER = 2
class blk_folds_press(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("line", c_uint32),
        ("where", c_uint32),
        ("is_around", c_uint32),
        ("is_recursive", c_uint32),
    ]


blk_folds_press_do = _declare("blk_folds_press_do", blk_result, c_void_p, POINTER(blk_folds_press))
blk_folds_reveal = _declare("blk_folds_reveal", blk_result, c_void_p)
class blk_folds_info(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("count", c_uint32),
        ("found", c_uint32),
        ("left_out", c_uint32),
        ("hidden_left_out", c_uint32),
        ("is_stale", c_uint32),
        ("has_folded_imports", c_uint32),
        ("reserved", c_uint32),
        ("version", c_uint64),
    ]


blk_folds_info_get = _declare("blk_folds_info_get", blk_result, c_void_p, POINTER(blk_folds_info))
BLK_FOLD_FOUND = 0
BLK_FOLD_MADE = 1
BLK_FOLD_RECOVERED = 2
class blk_fold(_Struct):
    _fields_ = [
        ("start_line", c_uint32),
        ("end_line", c_uint32),
        ("kind", c_uint32),
        ("source", c_uint32),
        ("is_collapsed", c_uint32),
    ]


blk_folds_get = _declare("blk_folds_get", blk_result, c_void_p, c_uint32, POINTER(blk_fold))
blk_folds_from = _declare("blk_folds_from", c_uint32, c_void_p, c_uint32)
blk_folds_at_line = _declare("blk_folds_at_line", blk_result, c_void_p, c_uint32, POINTER(blk_fold))
class blk_fold_saved(_Struct):
    _fields_ = [
        ("start_line", c_uint32),
        ("end_line", c_uint32),
        ("checksum", c_int32),
        ("source", c_uint32),
        ("is_collapsed", c_uint32),
    ]


blk_folds_save = _declare("blk_folds_save", c_uint32, c_void_p, POINTER(blk_fold_saved), c_uint32)
blk_folds_restore = _declare("blk_folds_restore", blk_result, c_void_p, POINTER(blk_fold_saved), c_uint32, c_uint32)
class blk_unit_range(_Struct):
    _fields_ = [
        ("line", c_uint32),
        ("start", c_uint32),
        ("line_end", c_uint32),
        ("end", c_uint32),
    ]


class blk_unit_edit(_Struct):
    _fields_ = [
        ("range", blk_unit_range),
        ("text", blk_piece),
    ]


BLK_PICKS_FIRST = 0
BLK_PICKS_RECENT = 1
BLK_PICKS_RECENT_BY_PREFIX = 2
class blk_picks_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("picks_max", c_uint32),
        ("text_bytes_max", c_uint32),
        ("selection", c_uint32),
        ("allocator", blk_allocator),
        ("reserved", c_uint64),
    ]


blk_picks_create = _declare("blk_picks_create", blk_result, POINTER(blk_picks_options), POINTER(c_void_p))
blk_picks_destroy = _declare("blk_picks_destroy", None, c_void_p)
blk_picks_selection_set = _declare("blk_picks_selection_set", blk_result, c_void_p, c_uint32)
blk_picks_selection_get = _declare("blk_picks_selection_get", c_uint32, c_void_p)
class blk_pick(_Struct):
    _fields_ = [
        ("key", blk_piece),
        ("insert", blk_piece),
        ("kind", c_uint32),
        ("reserved", c_uint32),
    ]


blk_picks_count = _declare("blk_picks_count", c_uint32, c_void_p)
blk_picks_get = _declare("blk_picks_get", blk_result, c_void_p, c_uint32, POINTER(blk_pick))
blk_picks_restore = _declare("blk_picks_restore", blk_result, c_void_p, POINTER(blk_pick))
BLK_COMPLETION_NONE = 4294967295
BLK_COMPLETION_SOURCES_MAX = 63
BLK_COMPLETION_CHOICES = 4294967295
BLK_COMPLETION_BLOCKS_MAX = 64
BLK_COMPLETION_DEPRECATED = 1
BLK_COMPLETION_LETTERS = 2
BLK_COMPLETION_COMMITS = 4
BLK_COMPLETION_REPLACE = 8
BLK_COMPLETION_GRACEFUL = 16
BLK_COMPLETION_WEAK = 32
BLK_COMPLETION_REOPEN = 64
BLK_COMPLETION_QUIET_IN_SNIPPETS = 128
BLK_COMPLETION_LOCALITY = 256
BLK_QUICK_OFF = 0
BLK_QUICK_ON = 1
BLK_QUICK_INLINE = 2
BLK_QUICK_WITHOUT_GHOST = 3
BLK_SNIPPETS_INLINE = 0
BLK_SNIPPETS_TOP = 1
BLK_SNIPPETS_BOTTOM = 2
BLK_SNIPPETS_NONE = 3
BLK_FOCUS_ALWAYS = 0
BLK_FOCUS_NEVER = 1
BLK_FOCUS_LETTER = 2
BLK_FOCUS_QUICK = 3
BLK_ENTER_OFF = 0
BLK_ENTER_ON = 1
BLK_ENTER_SMART = 2
class blk_completion_settings(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("flags", c_uint32),
        ("quick_plain", c_uint32),
        ("quick_comments", c_uint32),
        ("quick_strings", c_uint32),
        ("snippets", c_uint32),
        ("focus", c_uint32),
        ("enter", c_uint32),
        ("hidden_kinds", c_uint32),
        ("reserved", c_uint32),
    ]


blk_completion_settings_usual = _declare("blk_completion_settings_usual", blk_result, POINTER(blk_completion_settings))
class blk_completion_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("items_max", c_uint32),
        ("text_bytes_max", c_uint32),
        ("near_max", c_uint32),
        ("insert_bytes_max", c_uint32),
        ("edits_max", c_uint32),
        ("typed_bytes_max", c_uint32),
        ("letters_max", c_uint32),
        ("allocator", blk_allocator),
        ("editor", c_void_p),
        ("picks", c_void_p),
        ("settings", POINTER(blk_completion_settings)),
    ]


blk_completion_create = _declare("blk_completion_create", blk_result, POINTER(blk_completion_options), POINTER(c_void_p))
blk_completion_destroy = _declare("blk_completion_destroy", None, c_void_p)
blk_completion_settings_set = _declare("blk_completion_settings_set", blk_result, c_void_p, POINTER(blk_completion_settings))
blk_completion_settings_get = _declare("blk_completion_settings_get", blk_result, c_void_p, POINTER(blk_completion_settings))
blk_completion_sources_set = _declare("blk_completion_sources_set", blk_result, c_void_p, POINTER(blk_piece), c_uint32)
blk_completion_ghost_set = _declare("blk_completion_ghost_set", None, c_void_p, c_uint32)
blk_completion_follow = _declare("blk_completion_follow", None, c_void_p)
blk_completion_tick = _declare("blk_completion_tick", blk_result, c_void_p, POINTER(c_uint32))
blk_completion_ask = _declare("blk_completion_ask", blk_result, c_void_p, c_uint32)
blk_completion_cancel = _declare("blk_completion_cancel", None, c_void_p)
BLK_COMPLETION_HIDDEN = 0
BLK_COMPLETION_EMPTY = 1
BLK_COMPLETION_OPEN = 2
BLK_COMPLETION_FROZEN = 3
BLK_COMPLETION_INVOKED = 0
BLK_COMPLETION_LETTER = 1
BLK_COMPLETION_INCOMPLETE = 2
BLK_COMPLETION_ACCEPT = 1
BLK_COMPLETION_FALL_BACK = 2
class blk_completion_state(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("seen", c_uint32),
        ("count", c_uint32),
        ("selected", c_uint32),
        ("is_quick", c_uint32),
        ("is_enter", c_uint32),
        ("task", c_uint32),
        ("best", c_uint32),
        ("left_out", c_uint32),
        ("others_are_ready", c_uint32),
        ("request", c_uint32),
        ("cause", c_uint32),
        ("letter", c_uint32),
        ("line", c_uint32),
        ("unit", c_uint32),
        ("reserved", c_uint32),
        ("sources", c_uint64),
    ]


blk_completion_state_get = _declare("blk_completion_state_get", blk_result, c_void_p, POINTER(blk_completion_state))
BLK_PROPOSAL_METHOD = 0
BLK_PROPOSAL_FUNCTION = 1
BLK_PROPOSAL_CONSTRUCTOR = 2
BLK_PROPOSAL_FIELD = 3
BLK_PROPOSAL_VARIABLE = 4
BLK_PROPOSAL_CLASS = 5
BLK_PROPOSAL_STRUCT = 6
BLK_PROPOSAL_INTERFACE = 7
BLK_PROPOSAL_MODULE = 8
BLK_PROPOSAL_PROPERTY = 9
BLK_PROPOSAL_EVENT = 10
BLK_PROPOSAL_OPERATOR = 11
BLK_PROPOSAL_UNIT = 12
BLK_PROPOSAL_VALUE = 13
BLK_PROPOSAL_CONSTANT = 14
BLK_PROPOSAL_ENUM = 15
BLK_PROPOSAL_ENUM_MEMBER = 16
BLK_PROPOSAL_KEYWORD = 17
BLK_PROPOSAL_TEXT = 18
BLK_PROPOSAL_COLOR = 19
BLK_PROPOSAL_FILE = 20
BLK_PROPOSAL_REFERENCE = 21
BLK_PROPOSAL_CUSTOM_COLOR = 22
BLK_PROPOSAL_FOLDER = 23
BLK_PROPOSAL_TYPE_PARAMETER = 24
BLK_PROPOSAL_USER = 25
BLK_PROPOSAL_ISSUE = 26
BLK_PROPOSAL_TOOL = 27
BLK_PROPOSAL_SNIPPET = 28
BLK_PROPOSAL_KINDS = 29
BLK_PROPOSAL_RANGE = 1
BLK_PROPOSAL_TEMPLATE = 2
BLK_PROPOSAL_KEEPS_BLANKS = 4
BLK_PROPOSAL_PRESELECTED = 8
BLK_PROPOSAL_IS_DEPRECATED = 16
BLK_PROPOSAL_EDITS = 32
class blk_proposal(_Struct):
    _fields_ = [
        ("label", blk_piece),
        ("filter", blk_piece),
        ("sort", blk_piece),
        ("insert", blk_piece),
        ("range_insert", blk_unit_range),
        ("range_replace", blk_unit_range),
        ("kind", c_uint32),
        ("id", c_uint32),
        ("flags", c_uint32),
        ("reserved", c_uint32),
    ]


class blk_completion_list(_Struct):
    _fields_ = [
        ("source", c_uint32),
        ("is_incomplete", c_uint32),
        ("proposals", POINTER(blk_proposal)),
        ("count", c_uint32),
        ("reserved", c_uint32),
    ]


class blk_completion_answer(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("request", c_uint32),
        ("lists", POINTER(blk_completion_list)),
        ("blocks", POINTER(blk_range)),
        ("lists_count", c_uint32),
        ("blocks_count", c_uint32),
        ("reserved", c_uint64),
    ]


blk_completion_answer_give = _declare("blk_completion_answer_give", blk_result, c_void_p, POINTER(blk_completion_answer))
class blk_completion_item(_Struct):
    _fields_ = [
        ("label", blk_piece),
        ("id", c_uint32),
        ("source", c_uint32),
        ("kind", c_uint32),
        ("reserved", c_uint32),
    ]


blk_completion_get = _declare("blk_completion_get", blk_result, c_void_p, c_uint32, POINTER(blk_completion_item))
blk_completion_letters = _declare("blk_completion_letters", c_uint32, c_void_p, c_uint32, POINTER(c_uint32), c_uint32)
BLK_COMPLETION_NEXT = 0
BLK_COMPLETION_PREVIOUS = 1
BLK_COMPLETION_FIRST = 2
BLK_COMPLETION_LAST = 3
blk_completion_select = _declare("blk_completion_select", blk_result, c_void_p, c_uint32)
blk_completion_select_at = _declare("blk_completion_select_at", blk_result, c_void_p, c_uint32)
blk_completion_is_word_end = _declare("blk_completion_is_word_end", c_uint32, c_void_p)
blk_completion_will_type = _declare("blk_completion_will_type", blk_result, c_void_p, blk_piece, blk_piece, POINTER(c_uint32))
BLK_ACCEPT_OTHER_MODE = 1
BLK_ACCEPT_WITH_OTHERS = 2
BLK_ACCEPT_COMMIT = 4
BLK_ACCEPT_BEST = 8
BLK_ACCEPT_INSTEAD = 16
BLK_ACCEPT_ASKS = 32
BLK_ACCEPT_LATE = 64
class blk_completion_accept(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("at", c_uint32),
        ("flags", c_uint32),
        ("edits_count", c_uint32),
        ("edits", POINTER(blk_unit_edit)),
        ("values", POINTER(blk_snippet)),
    ]


class blk_completion_accepted(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("id", c_uint32),
        ("source", c_uint32),
        ("line_needed", c_uint32),
        ("missing_bytes", c_uint64),
        ("undo_forgotten", c_uint32),
        ("is_almost_full", c_uint32),
    ]


blk_completion_accept_one = _declare("blk_completion_accept_one", blk_result, c_void_p, POINTER(blk_completion_accept), POINTER(blk_completion_accepted))
blk_completion_preview = _declare("blk_completion_preview", blk_result, c_void_p, c_uint32, c_uint32, c_void_p, c_uint64, POINTER(blk_edit))
blk_completion_other = _declare("blk_completion_other", blk_result, c_void_p, c_uint32, POINTER(c_uint32))
blk_completion_late_edits = _declare("blk_completion_late_edits", blk_result, c_void_p, POINTER(blk_unit_edit), c_uint32, POINTER(blk_completion_accepted))
blk_view_near = _declare("blk_view_near", blk_result, c_void_p, c_uint32, POINTER(blk_range), c_uint32, POINTER(c_uint32))
class blk_hint_place(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("is_after", c_uint32),
        ("start", c_uint64),
        ("end", c_uint64),
    ]


blk_editor_hint_place = _declare("blk_editor_hint_place", blk_result, c_void_p, c_uint64, POINTER(blk_hint_place))
BLK_HINT_ROOM_ANY = 4294967295
BLK_HINT_LABEL_HIDDEN = 0
BLK_HINT_LABEL_WHOLE = 1
BLK_HINT_LABEL_CUT = 2
class blk_hint_label(_Struct):
    _fields_ = [
        ("text", blk_piece),
        ("line", c_uint32),
        ("hint", c_uint32),
        ("room", c_uint32),
        ("shown", c_uint32),
        ("shown_bytes", c_uint32),
        ("shown_units", c_uint32),
        ("pad", c_uint32),
        ("reserved", c_uint32),
    ]


blk_hint_labels_fit = _declare("blk_hint_labels_fit", blk_result, POINTER(blk_hint_label), c_uint32, c_uint32)
blk_hint_labels_keep = _declare("blk_hint_labels_keep", blk_result, POINTER(blk_hint_label), c_uint32, POINTER(c_uint32), c_uint32)
BLK_FORMATTING_ON_TYPE = 1
BLK_FORMATTING_ON_PASTE = 2
class blk_formatting_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("flags", c_uint32),
        ("allocator", blk_allocator),
        ("editor", c_void_p),
    ]


blk_formatting_create = _declare("blk_formatting_create", blk_result, POINTER(blk_formatting_options), POINTER(c_void_p))
blk_formatting_destroy = _declare("blk_formatting_destroy", None, c_void_p)
blk_formatting_flags_get = _declare("blk_formatting_flags_get", c_uint32, c_void_p)
blk_formatting_flags_set = _declare("blk_formatting_flags_set", blk_result, c_void_p, c_uint32)
blk_formatting_letters_set = _declare("blk_formatting_letters_set", blk_result, c_void_p, blk_piece)
blk_formatting_ask = _declare("blk_formatting_ask", blk_result, c_void_p, POINTER(blk_range))
blk_formatting_cancel = _declare("blk_formatting_cancel", None, c_void_p)
BLK_FORMATTING_TYPED = 1
BLK_FORMATTING_PASTED = 2
BLK_FORMATTING_ASKED = 3
class blk_formatting_state(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("request", c_uint32),
        ("cause", c_uint32),
        ("letter", c_uint32),
        ("start", c_uint64),
        ("end", c_uint64),
    ]


blk_formatting_state_get = _declare("blk_formatting_state_get", blk_result, c_void_p, POINTER(blk_formatting_state))
blk_formatting_answer = _declare("blk_formatting_answer", blk_result, c_void_p, c_uint32, POINTER(blk_edit), c_uint32, POINTER(blk_editor_answer))
BLK_SIGNATURES_AUTOMATIC = 1
BLK_SIGNATURES_CYCLE = 2
class blk_signatures_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("flags", c_uint32),
        ("allocator", blk_allocator),
        ("editor", c_void_p),
    ]


blk_signatures_create = _declare("blk_signatures_create", blk_result, POINTER(blk_signatures_options), POINTER(c_void_p))
blk_signatures_destroy = _declare("blk_signatures_destroy", None, c_void_p)
blk_signatures_flags_set = _declare("blk_signatures_flags_set", blk_result, c_void_p, c_uint32)
blk_signatures_flags_get = _declare("blk_signatures_flags_get", c_uint32, c_void_p)
blk_signatures_letters_set = _declare("blk_signatures_letters_set", blk_result, c_void_p, blk_piece, blk_piece)
blk_signatures_follow = _declare("blk_signatures_follow", None, c_void_p)
blk_signatures_tick = _declare("blk_signatures_tick", None, c_void_p)
blk_signatures_ask = _declare("blk_signatures_ask", None, c_void_p)
blk_signatures_cancel = _declare("blk_signatures_cancel", None, c_void_p)
BLK_SIGNATURES_INVOKED = 1
BLK_SIGNATURES_LETTER = 2
BLK_SIGNATURES_CHANGE = 3
class blk_signatures_state(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("seen", c_uint32),
        ("count", c_uint32),
        ("active", c_uint32),
        ("is_waiting", c_uint32),
        ("turn", c_uint32),
        ("request", c_uint32),
        ("cause", c_uint32),
        ("letter", c_uint32),
        ("is_again", c_uint32),
        ("line", c_uint32),
        ("unit", c_uint32),
    ]


blk_signatures_state_get = _declare("blk_signatures_state_get", blk_result, c_void_p, POINTER(blk_signatures_state))
blk_signatures_answer = _declare("blk_signatures_answer", blk_result, c_void_p, c_uint32, c_uint32, c_uint32)
blk_signatures_select = _declare("blk_signatures_select", None, c_void_p, c_uint32)
BLK_SUGGESTIONS_PREFIX = 0
BLK_SUGGESTIONS_SUBWORD = 1
BLK_SUGGESTIONS_SUBWORD_SMART = 2
class blk_suggestions_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("mode", c_uint32),
        ("allocator", blk_allocator),
        ("editor", c_void_p),
        ("count_max", c_uint32),
        ("text_bytes_max", c_uint32),
        ("parts_max", c_uint32),
        ("edits_max", c_uint32),
        ("proposal_bytes_max", c_uint32),
        ("reserved", c_uint32),
    ]


blk_suggestions_create = _declare("blk_suggestions_create", blk_result, POINTER(blk_suggestions_options), POINTER(c_void_p))
blk_suggestions_destroy = _declare("blk_suggestions_destroy", None, c_void_p)
class blk_suggestion(_Struct):
    _fields_ = [
        ("start", c_uint64),
        ("end", c_uint64),
        ("text", blk_piece),
        ("id", c_uint32),
        ("reserved", c_uint32),
    ]


BLK_SUGGESTIONS_KEEP = 1
blk_suggestions_set = _declare("blk_suggestions_set", blk_result, c_void_p, POINTER(blk_suggestion), c_uint32, c_uint32)
class blk_ghost_part(_Struct):
    _fields_ = [
        ("place", c_uint64),
        ("text", blk_piece),
        ("is_further", c_uint32),
        ("reserved", c_uint32),
    ]


class blk_suggestions_state(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("count", c_uint32),
        ("index", c_uint32),
        ("id", c_uint32),
        ("parts_count", c_uint32),
        ("reserved", c_uint32),
        ("parts", POINTER(blk_ghost_part)),
    ]


blk_suggestions_state_get = _declare("blk_suggestions_state_get", blk_result, c_void_p, c_uint32, POINTER(blk_suggestions_state))
blk_suggestions_select = _declare("blk_suggestions_select", None, c_void_p, c_uint32)
blk_suggestions_behind = _declare("blk_suggestions_behind", blk_result, c_void_p, POINTER(blk_edit), c_uint32, c_uint32)
BLK_SUGGESTIONS_ALL = 0
BLK_SUGGESTIONS_WORD = 1
BLK_SUGGESTIONS_LINE = 2
blk_suggestions_accept = _declare("blk_suggestions_accept", blk_result, c_void_p, c_uint32, POINTER(blk_edit), c_uint32, POINTER(blk_editor_answer))
class blk_next_edit_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("reserved", c_uint32),
        ("allocator", blk_allocator),
        ("editor", c_void_p),
        ("pieces_max", c_uint32),
        ("text_bytes_max", c_uint32),
        ("lines_max", c_uint32),
        ("reserved_more", c_uint32),
        ("boxes_max", c_uint32),
        ("lines_bytes_max", c_uint32),
    ]


blk_next_edit_create = _declare("blk_next_edit_create", blk_result, POINTER(blk_next_edit_options), POINTER(c_void_p))
blk_next_edit_destroy = _declare("blk_next_edit_destroy", None, c_void_p)
blk_next_edit_set = _declare("blk_next_edit_set", blk_result, c_void_p, POINTER(blk_suggestion))
class blk_next_edit_state(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("pieces_count", c_uint32),
        ("pieces", POINTER(blk_edit)),
        ("is_near", c_uint32),
        ("is_typed", c_uint32),
    ]


blk_next_edit_state_get = _declare("blk_next_edit_state_get", blk_result, c_void_p, POINTER(blk_next_edit_state))
blk_next_edit_accept = _declare("blk_next_edit_accept", blk_result, c_void_p, POINTER(blk_editor_answer))
BLK_OFFER_PLACE = 1
BLK_OFFER_LABEL = 2
BLK_OFFER_RENAME = 4
BLK_OFFER_ASKED = 8
class blk_offer(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("flags", c_uint32),
        ("edit", blk_suggestion),
        ("label", c_uint64),
    ]


blk_next_edit_offer = _declare("blk_next_edit_offer", blk_result, c_void_p, POINTER(blk_offer))
BLK_WAY_HIDDEN = 0
BLK_WAY_INSERTION = 1
BLK_WAY_ROWS = 2
BLK_WAY_DELETION = 3
BLK_WAY_WORDS = 4
BLK_WAY_LINES = 5
BLK_WAY_BESIDE = 6
BLK_WAY_MARK = 7
BLK_WAY_PLACE = 8
BLK_WAY_LABEL = 9
BLK_BOX_OLD = 0
BLK_BOX_OLD_LETTERS = 1
BLK_BOX_NEW = 2
BLK_BOX_NEW_LETTERS = 3
BLK_BOX_TEXT = 4
BLK_BOX_TEXT_OLD = 5
BLK_BOX_COVER = 6
BLK_BOX_ARROW = 7
BLK_BOX_MARK = 8
BLK_BOX_PLACE = 9
BLK_BOX_FAR = 10
BLK_BOX_TEXT_FROM_RIGHT = 11
BLK_BOX_TEXT_OLD_FROM_RIGHT = 12
BLK_BOX_ARROW_FROM_RIGHT = 13
class blk_next_edit_box(_Struct):
    _fields_ = [
        ("top", c_uint64),
        ("left", c_uint32),
        ("width", c_uint32),
        ("height", c_uint32),
        ("kind", c_uint32),
        ("text", c_uint32),
        ("text_bytes", c_uint32),
        ("colours_first", c_uint32),
        ("colours_count", c_uint32),
    ]


class blk_next_edit_colour(_Struct):
    _fields_ = [
        ("end", c_uint32),
        ("type", c_uint32),
    ]


BLK_SHOW_KEEPS_ROWS = 1
BLK_SHOW_KEEPS_LETTERS = 2
BLK_SHOW_NOT_BESIDE = 4
BLK_SHOW_MARKS = 8
BLK_SHOW_NOT_FAR = 16
BLK_SIDE_SEEN = 0
BLK_SIDE_ABOVE = 1
BLK_SIDE_BELOW = 2
class blk_next_edit_shown(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("way", c_uint32),
        ("room_place", c_uint64),
        ("boxes", POINTER(blk_next_edit_box)),
        ("text", c_void_p),
        ("colours", POINTER(blk_next_edit_colour)),
        ("boxes_count", c_uint32),
        ("left_out", c_uint32),
        ("room_line", c_uint32),
        ("room_height", c_uint32),
        ("room_width", c_uint32),
        ("line", c_uint32),
        ("side", c_uint32),
        ("is_first", c_uint32),
    ]


blk_next_edit_show = _declare("blk_next_edit_show", blk_result, c_void_p, c_uint32, POINTER(blk_next_edit_shown))
BLK_KEY_NONE = 0
BLK_KEY_JUMP = 1
BLK_KEY_ACCEPT = 2
blk_next_edit_key = _declare("blk_next_edit_key", c_uint32, c_void_p)
blk_next_edit_jump = _declare("blk_next_edit_jump", blk_result, c_void_p)
blk_next_edit_reject = _declare("blk_next_edit_reject", blk_result, c_void_p)
BLK_END_IGNORED = 0
BLK_END_ACCEPTED = 1
BLK_END_REJECTED = 2
class blk_next_edit_end(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("id", c_uint32),
        ("ending", c_uint32),
        ("way", c_uint32),
        ("is_typed_over", c_uint32),
        ("next", c_uint32),
        ("lost", c_uint32),
        ("reserved", c_uint32),
    ]


blk_next_edit_end_get = _declare("blk_next_edit_end_get", blk_result, c_void_p, POINTER(blk_next_edit_end))
class blk_rename_guess(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("names_count", c_uint32),
        ("place", c_uint64),
        ("name_old", blk_piece),
        ("name_new", blk_piece),
        ("names", POINTER(blk_edit)),
        ("others", POINTER(blk_edit)),
        ("others_count", c_uint32),
        ("reserved", c_uint32),
    ]


blk_next_edit_rename = _declare("blk_next_edit_rename", blk_result, c_void_p, POINTER(blk_suggestion), POINTER(blk_rename_guess))
BLK_ECHO_TEXT = 0
BLK_ECHO_READ = 1
BLK_ECHO_WRITE = 2
BLK_ECHO_KINDS = 3
class blk_echoes_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("text_bytes_max", c_uint32),
        ("matches_max", c_uint32),
        ("reserved", c_uint32),
        ("allocator", blk_allocator),
        ("looks", blk_decoration * 3),
    ]


blk_echoes_create = _declare("blk_echoes_create", blk_result, POINTER(blk_echoes_options), POINTER(c_void_p))
blk_echoes_destroy = _declare("blk_echoes_destroy", None, c_void_p)
blk_echoes_open = _declare("blk_echoes_open", blk_result, c_void_p, c_void_p)
blk_echoes_close = _declare("blk_echoes_close", None, c_void_p)
BLK_ECHOES_SEVERAL_LINES = 1
blk_echoes_of_selection = _declare("blk_echoes_of_selection", blk_result, c_void_p, c_uint32, c_uint32)
blk_echoes_of_word = _declare("blk_echoes_of_word", blk_result, c_void_p)
class blk_echo(_Struct):
    _fields_ = [
        ("range", blk_range),
        ("kind", c_uint32),
        ("reserved", c_uint32),
    ]


blk_echoes_give = _declare("blk_echoes_give", blk_result, c_void_p, POINTER(blk_echo), c_uint32)
blk_echoes_clear = _declare("blk_echoes_clear", None, c_void_p)
blk_echoes_step = _declare("blk_echoes_step", c_uint32, c_void_p, c_uint32)
blk_echoes_find = _declare("blk_echoes_find", c_uint32, c_void_p, c_uint64, c_uint64, POINTER(blk_echo), c_uint32)
blk_echoes_go = _declare("blk_echoes_go", blk_result, c_void_p, c_uint32)
blk_view_echoes_set = _declare("blk_view_echoes_set", blk_result, c_void_p, c_uint32, c_void_p)
class blk_diff_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("lines_max", c_uint32),
        ("text_bytes_max", c_uint64),
        ("allocator", blk_allocator),
    ]


blk_diff_create = _declare("blk_diff_create", blk_result, POINTER(blk_diff_options), POINTER(c_void_p))
blk_diff_destroy = _declare("blk_diff_destroy", None, c_void_p)
BLK_DIFF_IGNORES_BLANKS = 1
BLK_DIFF_WORD_PARTS = 2
BLK_DIFF_MOVES = 4
class blk_diff_question(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("flags", c_uint32),
        ("original", c_void_p),
        ("modified", c_void_p),
        ("steps_max", c_uint64),
    ]


blk_diff_open = _declare("blk_diff_open", blk_result, c_void_p, POINTER(blk_diff_question))
blk_diff_run = _declare("blk_diff_run", c_uint32, c_void_p, c_uint32)
class blk_diff_info(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("changes_count", c_uint32),
        ("moves_count", c_uint32),
        ("is_late", c_uint32),
        ("is_coarse", c_uint32),
        ("lacks_moves", c_uint32),
    ]


blk_diff_info_get = _declare("blk_diff_info_get", blk_result, c_void_p, POINTER(blk_diff_info))
class blk_diff_lines(_Struct):
    _fields_ = [
        ("original", blk_line_range),
        ("modified", blk_line_range),
    ]


class blk_diff_change(_Struct):
    _fields_ = [
        ("lines", blk_diff_lines),
        ("parts_first", c_uint32),
        ("parts_count", c_uint32),
    ]


class blk_diff_part(_Struct):
    _fields_ = [
        ("original", blk_range),
        ("modified", blk_range),
    ]


class blk_diff_move(_Struct):
    _fields_ = [
        ("lines", blk_diff_lines),
        ("changes_first", c_uint32),
        ("changes_count", c_uint32),
    ]


blk_diff_changes = _declare("blk_diff_changes", c_uint32, c_void_p, c_uint32, POINTER(blk_diff_change), c_uint32)
blk_diff_parts = _declare("blk_diff_parts", c_uint32, c_void_p, c_uint32, POINTER(blk_diff_part), c_uint32)
blk_diff_moves = _declare("blk_diff_moves", c_uint32, c_void_p, c_uint32, POINTER(blk_diff_move), c_uint32)
class blk_smaller_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("letters_max", c_uint32),
        ("allocator", blk_allocator),
        ("edits_max", c_uint32),
        ("text_bytes_max", c_uint32),
        ("rounds_max", c_uint32),
        ("reserved", c_uint32),
    ]


blk_smaller_create = _declare("blk_smaller_create", blk_result, POINTER(blk_smaller_options), POINTER(c_void_p))
blk_smaller_destroy = _declare("blk_smaller_destroy", None, c_void_p)
BLK_SMALLER_PRETTY = 1
class blk_smaller_question(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("flags", c_uint32),
        ("edits", POINTER(blk_edit)),
        ("count", c_uint32),
        ("reserved", c_uint32),
        ("steps_max", c_uint64),
    ]


class blk_smaller_answer(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("count", c_uint32),
        ("edits", POINTER(blk_edit)),
        ("is_coarse", c_uint32),
        ("reserved", c_uint32),
    ]


blk_smaller_run = _declare("blk_smaller_run", blk_result, c_void_p, c_void_p, POINTER(blk_smaller_question), POINTER(blk_smaller_answer))
class blk_symbol(_Struct):
    _fields_ = [
        ("start", c_uint64),
        ("end", c_uint64),
        ("depth", c_uint32),
        ("parent", c_uint32),
        ("marks", c_uint32),
        ("severity", c_uint32),
    ]


blk_symbols_at = _declare("blk_symbols_at", blk_result, POINTER(blk_symbol), c_uint32, c_uint64, POINTER(c_uint32))
class blk_outline_mark(_Struct):
    _fields_ = [
        ("start", c_uint64),
        ("end", c_uint64),
        ("reach", c_uint64),
        ("severity", c_uint32),
        ("symbol", c_uint32),
    ]


blk_symbols_mark = _declare("blk_symbols_mark", blk_result, POINTER(blk_symbol), c_uint32, POINTER(blk_outline_mark), c_uint32)
class blk_problem(_Struct):
    _fields_ = [
        ("start", c_uint64),
        ("end", c_uint64),
        ("file", c_uint32),
        ("severity", c_uint32),
        ("id", c_uint32),
        ("reserved", c_uint32),
    ]


BLK_PROBLEMS_BY_PLACE = 0
BLK_PROBLEMS_BY_SEVERITY = 1
blk_problems_sort = _declare("blk_problems_sort", blk_result, POINTER(blk_problem), c_uint32, c_uint32)
class blk_problems_question(_Struct):
    _fields_ = [
        ("place", c_uint64),
        ("file", c_uint32),
        ("current", c_uint32),
        ("is_next", c_uint32),
        ("reserved", c_uint32),
    ]


blk_problems_next = _declare("blk_problems_next", blk_result, POINTER(blk_problem), c_uint32, POINTER(blk_problems_question), POINTER(c_uint32))
class blk_reference(_Struct):
    _fields_ = [
        ("file", blk_piece),
        ("line", c_uint32),
        ("unit", c_uint32),
        ("line_end", c_uint32),
        ("unit_end", c_uint32),
        ("id", c_uint32),
        ("reserved", c_uint32),
    ]


blk_references_sort = _declare("blk_references_sort", blk_result, POINTER(blk_reference), c_uint32, POINTER(c_uint32))
blk_references_nearest = _declare("blk_references_nearest", blk_result, POINTER(blk_reference), c_uint32, POINTER(blk_reference), POINTER(c_uint32))
blk_references_next = _declare("blk_references_next", blk_result, POINTER(blk_reference), c_uint32, c_uint32, c_uint32, POINTER(c_uint32))
BLK_ACTION_SOLVES = 1
BLK_ACTION_PREFERRED = 2
BLK_ACTION_DISABLED = 4
BLK_ACTION_OF_AI = 8
BLK_ACTION_FLAGS = 15
class blk_action(_Struct):
    _fields_ = [
        ("kind", blk_piece),
        ("id", c_uint32),
        ("flags", c_uint32),
    ]


BLK_ACTIONS_OF_SOURCE = 1
BLK_ACTIONS_PREFERRED = 2
class blk_actions_filter(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("flags", c_uint32),
        ("include", blk_piece),
        ("excludes", POINTER(blk_piece)),
        ("excludes_count", c_uint32),
        ("reserved", c_uint32),
    ]


class blk_actions_info(_Struct):
    _fields_ = [
        ("count", c_uint32),
        ("good", c_uint32),
        ("has_fix", c_uint32),
        ("has_ai", c_uint32),
        ("is_all_ai", c_uint32),
        ("reserved", c_uint32),
    ]


blk_actions_choose = _declare("blk_actions_choose", blk_result, POINTER(blk_action), c_uint32, POINTER(blk_actions_filter), POINTER(blk_actions_info))
blk_actions_may_give = _declare("blk_actions_may_give", blk_result, POINTER(blk_actions_filter), POINTER(blk_piece), POINTER(c_uint32))
blk_actions_on_code = _declare("blk_actions_on_code", blk_result, c_void_p, POINTER(c_uint32))
BLK_HEADINGS_REGIONS = 1
BLK_HEADINGS_MARKS = 2
class blk_headings_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("flags", c_uint32),
        ("allocator", blk_allocator),
        ("pattern", blk_piece),
    ]


blk_headings_create = _declare("blk_headings_create", blk_result, POINTER(blk_headings_options), POINTER(c_void_p))
blk_headings_destroy = _declare("blk_headings_destroy", None, c_void_p)
blk_headings_open = _declare("blk_headings_open", blk_result, c_void_p, c_void_p, c_void_p, c_uint32)
class blk_heading(_Struct):
    _fields_ = [
        ("range", blk_range),
        ("label", blk_range),
        ("has_line", c_uint32),
        ("is_mark", c_uint32),
    ]


blk_headings_next = _declare("blk_headings_next", blk_result, c_void_p, c_uint32, POINTER(blk_heading))
BLK_SCAN_ADDRESSES = 0
BLK_SCAN_TINTS = 1
BLK_SCAN_LOOKALIKES = 2
BLK_LOOKALIKE_FOREIGN = 1
BLK_LOOKALIKE_INVISIBLE = 2
BLK_LOOKALIKE_AMBIGUOUS = 4
BLK_LOOKALIKE_ALLOWED_MAX = 256
class blk_lookalike_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("kinds", c_uint32),
        ("languages", c_uint32),
        ("allowed_count", c_uint32),
        ("allowed", POINTER(c_uint32)),
    ]


blk_lookalike_language = _declare("blk_lookalike_language", c_uint32, c_char_p, c_uint64)
blk_lookalike_usual_in = _declare("blk_lookalike_usual_in", c_uint32, POINTER(blk_lookalike_options), c_uint32)
blk_lookalike_language_name = _declare("blk_lookalike_language_name", c_char_p, c_uint32)
class blk_tint(_Struct):
    _fields_ = [
        ("red", c_uint8),
        ("green", c_uint8),
        ("blue", c_uint8),
        ("reserved", c_uint8),
        ("alpha", c_uint32),
    ]


class blk_scan(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("what", c_uint32),
        ("inside", c_uint32 * 8),
    ]


class blk_scan_found(_Struct):
    _fields_ = [
        ("range", blk_range),
        ("tint", blk_tint),
        ("lookalike", c_uint32),
        ("looks_like", c_uint32),
    ]


blk_scan_open = _declare("blk_scan_open", blk_result, c_void_p, c_uint32, c_uint32, POINTER(blk_scan))
blk_scan_next = _declare("blk_scan_next", blk_result, c_void_p, POINTER(blk_scan), POINTER(blk_lookalike_options), c_uint64, POINTER(c_uint64), POINTER(blk_scan_found))
BLK_TINT_RGB = 0
BLK_TINT_HSL = 1
BLK_TINT_HEX = 2
BLK_TINT_TEXT_MAX = 32
blk_tint_write = _declare("blk_tint_write", blk_result, POINTER(blk_tint), c_uint32, c_void_p, POINTER(c_uint32))
BLK_GROW_LINES = 1
BLK_GROW_SUBWORDS = 2
blk_growing_create = _declare("blk_growing_create", blk_result, POINTER(blk_allocator), c_uint32, POINTER(c_void_p))
blk_growing_destroy = _declare("blk_growing_destroy", None, c_void_p)
blk_editor_growing_set = _declare("blk_editor_growing_set", blk_result, c_void_p, c_void_p, c_uint32)
blk_editor_growing_get = _declare("blk_editor_growing_get", c_uint32, c_void_p)
BLK_STICKY_MAX = 20
class blk_sticky_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("lines_max", c_uint32),
        ("allocator", blk_allocator),
        ("view", c_void_p),
    ]


blk_sticky_create = _declare("blk_sticky_create", blk_result, POINTER(blk_sticky_options), POINTER(c_void_p))
blk_sticky_destroy = _declare("blk_sticky_destroy", None, c_void_p)
blk_sticky_frame = _declare("blk_sticky_frame", blk_result, c_void_p, POINTER(blk_frame), POINTER(c_uint32))
BLK_PATTERN_IGNORES_CASE = 1
BLK_PATTERN_UNICODE = 2
BLK_PATTERN_LINES = 4
BLK_PATTERN_DOT_ALL = 8
BLK_PATTERN_WHOLE_LETTERS = 32
BLK_PATTERN_WORDS = 64
BLK_PATTERN_LOOK_LIMITS = 128
BLK_PATTERN_GROUPS_MAX = 24
blk_pattern_create = _declare("blk_pattern_create", blk_result, POINTER(blk_allocator), POINTER(c_void_p))
blk_pattern_destroy = _declare("blk_pattern_destroy", None, c_void_p)
blk_letter_kind = CFUNCTYPE(c_uint32, c_void_p, c_uint32)
blk_pattern_words_set = _declare("blk_pattern_words_set", None, c_void_p, blk_letter_kind, c_void_p)
blk_pattern_set = _declare("blk_pattern_set", blk_result, c_void_p, c_void_p, c_uint64, c_uint32)
blk_pattern_find = _declare("blk_pattern_find", blk_result, c_void_p, c_void_p, c_uint64, POINTER(blk_range), POINTER(c_uint32))
class blk_pattern_before(_Struct):
    _fields_ = [
        ("text", blk_piece),
        ("start", c_uint64),
    ]


blk_pattern_find_after = _declare("blk_pattern_find_after", blk_result, c_void_p, c_void_p, POINTER(blk_pattern_before), c_uint64, POINTER(blk_range), POINTER(c_uint32))
blk_letter_columns = _declare("blk_letter_columns", c_uint32, c_uint32)
BLK_LARGE_WAITS = -100
BLK_LARGE_CHANGED = -101
BLK_LARGE_NOT_UTF8 = -102
BLK_LARGE_NOT_COUNTED = -103
blk_large_read = CFUNCTYPE(blk_result, c_void_p, c_uint64, c_void_p, c_uint64, POINTER(c_uint64))
class blk_large_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("window_bytes", c_uint32),
        ("allocator", blk_allocator),
        ("read", blk_large_read),
        ("read_context", c_void_p),
        ("file_bytes", c_uint64),
        ("file_bytes_max", c_uint64),
        ("edited_bytes_max", c_uint64),
        ("undo_bytes_max", c_uint64),
        ("anchors_max", c_uint32),
        ("reserved", c_uint32),
    ]


blk_large_create = _declare("blk_large_create", blk_result, POINTER(blk_large_options), POINTER(c_void_p))
blk_large_destroy = _declare("blk_large_destroy", blk_result, c_void_p)
blk_large_document = _declare("blk_large_document", c_void_p, c_void_p)
class blk_large_info(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("newline", c_uint32),
        ("bytes", c_uint64),
        ("lines", c_uint64),
        ("counted_bytes", c_uint64),
        ("window_start", c_uint64),
        ("window_end", c_uint64),
        ("reserved_bytes", c_uint64),
        ("edits", c_uint64),
        ("edited_bytes_left", c_uint64),
        ("has_mark", c_uint8),
        ("has_invalid", c_uint8),
        ("can_undo", c_uint8),
        ("can_redo", c_uint8),
        ("newline_mixed", c_uint8),
        ("reserved", c_uint8 * 3),
    ]


blk_large_info_get = _declare("blk_large_info_get", blk_result, c_void_p, POINTER(blk_large_info))
blk_large_show = _declare("blk_large_show", blk_result, c_void_p, c_uint64, POINTER(c_uint64))
blk_large_show_line = _declare("blk_large_show_line", blk_result, c_void_p, c_uint64, POINTER(c_uint64))
blk_large_slide = _declare("blk_large_slide", blk_result, c_void_p, POINTER(c_uint64), POINTER(c_uint64))
class blk_large_place_info(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("is_line_known", c_uint32),
        ("byte", c_uint64),
        ("line", c_uint64),
    ]


blk_large_place = _declare("blk_large_place", blk_result, c_void_p, c_uint64, POINTER(blk_large_place_info))
BLK_LARGE_CONTINUES = 1
blk_large_edited = _declare("blk_large_edited", blk_result, c_void_p, c_uint32)
class blk_large_undone(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("is_more", c_uint32),
        ("start", c_uint64),
        ("end", c_uint64),
    ]


blk_large_undo = _declare("blk_large_undo", blk_result, c_void_p, c_uint32, POINTER(blk_large_undone))
class blk_large_erased(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("has_changed", c_uint32),
        ("start", c_uint64),
        ("end", c_uint64),
        ("reserved", c_uint64),
    ]


blk_large_erase = _declare("blk_large_erase", blk_result, c_void_p, POINTER(blk_large_erased))
blk_large_copy = _declare("blk_large_copy", blk_result, c_void_p, c_uint64, c_void_p, c_uint64, POINTER(c_uint64))
blk_large_saved = _declare("blk_large_saved", blk_result, c_void_p, c_uint64)
BLK_LARGE_IS_REPLACED = 1
blk_large_file_set = _declare("blk_large_file_set", blk_result, c_void_p, c_uint64, c_uint32)
blk_large_find_create = _declare("blk_large_find_create", blk_result, c_void_p, POINTER(c_void_p))
blk_large_find_destroy = _declare("blk_large_find_destroy", blk_result, c_void_p)
BLK_LARGE_FIND_IGNORES_CASE = 1
BLK_LARGE_FIND_BACK = 2
class blk_large_find_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("flags", c_uint32),
        ("pattern", c_void_p),
        ("pattern_bytes", c_uint64),
        ("separators", c_void_p),
        ("separators_bytes", c_uint64),
        ("from_", c_uint64),
        ("pages", c_uint32),
        ("reserved", c_uint32),
    ]


class blk_large_found(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("text_bytes", c_uint32),
        ("start", c_uint64),
        ("end", c_uint64),
        ("next", c_uint64),
        ("reserved", c_uint64),
    ]


blk_large_find_next = _declare("blk_large_find_next", blk_result, c_void_p, POINTER(blk_large_find_options), POINTER(blk_large_found))
class blk_large_replaced(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("has_changed", c_uint32),
        ("next", c_uint64),
        ("count", c_uint64),
        ("skipped", c_uint64),
        ("reserved", c_uint64),
    ]


blk_large_replace = _declare("blk_large_replace", blk_result, c_void_p, POINTER(blk_large_find_options), c_void_p, c_uint64, POINTER(blk_large_replaced))
class blk_large_page(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("flags", c_uint32),
        ("number", c_uint32),
        ("age", c_uint32),
        ("from_", c_uint64),
        ("to", c_uint64),
        ("read_from", c_uint64),
        ("read_to", c_uint64),
        ("next", c_uint64),
    ]


class blk_large_counts(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("lines", c_uint32),
        ("sum", c_uint32),
        ("flags", c_uint32),
        ("number", c_uint32),
        ("age", c_uint32),
        ("from_", c_uint64),
        ("to", c_uint64),
    ]


blk_large_ask = _declare("blk_large_ask", blk_result, c_void_p, c_uint64, POINTER(blk_large_page))
blk_large_count = _declare("blk_large_count", blk_result, POINTER(blk_large_page), c_void_p, POINTER(blk_large_counts))
blk_large_counted = _declare("blk_large_counted", blk_result, c_void_p, POINTER(blk_large_counts))
blk_large_count_run = _declare("blk_large_count_run", blk_result, c_void_p, c_uint32)
class blk_lsp_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("message_bytes_max", c_uint32),
        ("values_max", c_uint32),
        ("out_bytes_max", c_uint32),
        ("requests_max", c_uint32),
        ("registrations_max", c_uint32),
        ("documents_max", c_uint32),
        ("notebooks_max", c_uint32),
        ("allocator", blk_allocator),
        ("flags", c_uint32),
        ("reserved", c_uint32),
    ]


BLK_LSP_GIVES_NAMED = 1
blk_lsp_create = _declare("blk_lsp_create", blk_result, POINTER(blk_lsp_options), POINTER(c_void_p))
blk_lsp_destroy = _declare("blk_lsp_destroy", None, c_void_p)
blk_lsp_pending = _declare("blk_lsp_pending", c_void_p, c_void_p, POINTER(c_uint32))
blk_lsp_sent = _declare("blk_lsp_sent", blk_result, c_void_p, c_uint32)
BLK_LSP_MORE = 0
BLK_LSP_READY = 1
BLK_LSP_ANSWERED = 2
BLK_LSP_FAILED = 3
BLK_LSP_ASKED = 4
BLK_LSP_TOLD = 5
BLK_LSP_SKIPPED = 6
BLK_LSP_STOPPED = 7
BLK_LSP_LOST = 8
BLK_LSP_CODE_LOST = -1
BLK_LSP_CODE_TOO_LONG = -2
BLK_LSP_CODE_BROKEN = -3
BLK_LSP_CODE_NO_METHOD = -32601
BLK_LSP_CODE_INTERNAL = -32603
BLK_LSP_CODE_CONTENT_CHANGED = -32801
BLK_LSP_CODE_CANCELLED = -32800
BLK_LSP_CODE_FAILED = -32803
BLK_LSP_NONE = 4294967295
class blk_lsp_event(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("kind", c_uint32),
        ("method", c_uint32),
        ("request", c_uint32),
        ("tag", c_uint64),
        ("value", c_uint32),
        ("code", c_int32),
        ("document", c_uint32),
        ("version", c_uint32),
        ("is_old", c_uint32),
        ("is_own_code", c_uint32),
        ("message", blk_piece),
    ]


blk_lsp_read = _declare("blk_lsp_read", blk_result, c_void_p, c_void_p, c_uint64, POINTER(c_uint64), POINTER(blk_lsp_event))
blk_lsp_lose = _declare("blk_lsp_lose", None, c_void_p)
BLK_LSP_ASKS_PROBLEMS = 1
class blk_lsp_start(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("flags", c_uint32),
        ("process", c_int64),
        ("name", blk_piece),
        ("version", blk_piece),
        ("folder", blk_piece),
        ("folder_name", blk_piece),
        ("options_json", blk_piece),
        ("locale", blk_piece),
        ("experimental_json", blk_piece),
    ]


blk_lsp_start_server = _declare("blk_lsp_start_server", blk_result, c_void_p, POINTER(blk_lsp_start))
blk_lsp_stop_server = _declare("blk_lsp_stop_server", blk_result, c_void_p)
blk_lsp_has = _declare("blk_lsp_has", c_uint32, c_void_p, c_uint32)
blk_lsp_encoding = _declare("blk_lsp_encoding", c_uint32, c_void_p)
blk_lsp_document_open = _declare("blk_lsp_document_open", blk_result, c_void_p, c_void_p, blk_piece, blk_piece, POINTER(c_uint32))
blk_lsp_document_changed = _declare("blk_lsp_document_changed", blk_result, c_void_p, c_uint32)
blk_lsp_document_saved = _declare("blk_lsp_document_saved", blk_result, c_void_p, c_uint32)
blk_lsp_document_hold = _declare("blk_lsp_document_hold", blk_result, c_void_p, c_uint32, c_uint32)
blk_lsp_document_close = _declare("blk_lsp_document_close", None, c_void_p, c_uint32)
blk_lsp_document_find = _declare("blk_lsp_document_find", c_uint32, c_void_p, blk_piece)
BLK_LSP_CELL_TEXT = 1
BLK_LSP_CELL_CODE = 2
class blk_lsp_cell(_Struct):
    _fields_ = [
        ("document", c_void_p),
        ("address", blk_piece),
        ("language", blk_piece),
        ("kind", c_uint32),
        ("number", c_uint32),
    ]


class blk_lsp_notebook(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("cells_count", c_uint32),
        ("cells", POINTER(blk_lsp_cell)),
        ("address", blk_piece),
        ("type", blk_piece),
    ]


blk_lsp_notebook_open = _declare("blk_lsp_notebook_open", blk_result, c_void_p, POINTER(blk_lsp_notebook), POINTER(c_uint32))
class blk_lsp_cells_change(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("notebook", c_uint32),
        ("first", c_uint32),
        ("removed", c_uint32),
        ("cells", POINTER(blk_lsp_cell)),
        ("cells_count", c_uint32),
        ("reserved", c_uint32),
    ]


blk_lsp_notebook_changed = _declare("blk_lsp_notebook_changed", blk_result, c_void_p, POINTER(blk_lsp_cells_change))
blk_lsp_notebook_saved = _declare("blk_lsp_notebook_saved", blk_result, c_void_p, c_uint32)
blk_lsp_notebook_close = _declare("blk_lsp_notebook_close", None, c_void_p, c_uint32)
class blk_lsp_question(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("method", c_uint32),
        ("document", c_uint32),
        ("tab_size", c_uint32),
        ("start", c_uint64),
        ("end", c_uint64),
        ("ranges", POINTER(blk_range)),
        ("ranges_count", c_uint32),
        ("uses_tabs", c_uint32),
        ("text", blk_piece),
        ("json", blk_piece),
        ("tag", c_uint64),
    ]


blk_lsp_question_ask = _declare("blk_lsp_question_ask", blk_result, c_void_p, POINTER(blk_lsp_question), POINTER(c_uint32))
blk_lsp_ask = _declare("blk_lsp_ask", blk_result, c_void_p, c_uint32, blk_piece, c_uint64, POINTER(c_uint32))
blk_lsp_tell = _declare("blk_lsp_tell", blk_result, c_void_p, c_uint32, blk_piece)
blk_lsp_ask_named = _declare("blk_lsp_ask_named", blk_result, c_void_p, blk_piece, blk_piece, c_uint64, POINTER(c_uint32))
blk_lsp_tell_named = _declare("blk_lsp_tell_named", blk_result, c_void_p, blk_piece, blk_piece)
blk_lsp_cancel = _declare("blk_lsp_cancel", blk_result, c_void_p, c_uint32)
blk_lsp_reply = _declare("blk_lsp_reply", blk_result, c_void_p, c_uint32, c_int32, blk_piece)
BLK_LSP_KIND_NULL = 0
BLK_LSP_KIND_FALSE = 1
BLK_LSP_KIND_TRUE = 2
BLK_LSP_KIND_NUMBER = 3
BLK_LSP_KIND_TEXT = 4
BLK_LSP_KIND_LIST = 5
BLK_LSP_KIND_OBJECT = 6
class blk_lsp_value(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("kind", c_uint32),
        ("count", c_uint32),
        ("first", c_uint32),
        ("next", c_uint32),
        ("reserved", c_uint32),
        ("text", blk_piece),
    ]


blk_lsp_value_get = _declare("blk_lsp_value_get", blk_result, c_void_p, c_uint32, POINTER(blk_lsp_value))
blk_lsp_value_json = _declare("blk_lsp_value_json", blk_result, c_void_p, c_uint32, c_void_p, c_uint32, POINTER(c_uint32))
blk_lsp_value_of = _declare("blk_lsp_value_of", c_uint32, c_void_p, c_uint32, c_char_p)
blk_lsp_value_integer = _declare("blk_lsp_value_integer", blk_result, c_void_p, c_uint32, POINTER(c_int64))
class blk_lsp_answer(_Struct):
    _fields_ = [
        ("lsp", c_void_p),
        ("text", c_void_p),
        ("place", c_uint64),
        ("value", c_uint32),
        ("reserved", c_uint32),
    ]


class blk_lsp_item(_Struct):
    _fields_ = [
        ("start", c_uint64),
        ("end", c_uint64),
        ("value", c_uint32),
        ("kind", c_uint32),
    ]


blk_lsp_items_get = _declare("blk_lsp_items_get", blk_result, POINTER(blk_lsp_answer), POINTER(blk_lsp_item), c_uint32, POINTER(c_uint32))
blk_lsp_around_get = _declare("blk_lsp_around_get", blk_result, POINTER(blk_lsp_answer), POINTER(blk_range), c_uint32, POINTER(c_uint32))
blk_lsp_edits_get = _declare("blk_lsp_edits_get", blk_result, POINTER(blk_lsp_answer), POINTER(blk_edit), c_uint32, POINTER(c_uint32))
BLK_LSP_FILE_EDITED = 0
BLK_LSP_FILE_CREATED = 1
BLK_LSP_FILE_RENAMED = 2
BLK_LSP_FILE_DELETED = 3
BLK_LSP_FILE_OVERWRITES = 1
BLK_LSP_FILE_MAY_BE_THERE = 2
BLK_LSP_FILE_WITH_ALL = 4
class blk_lsp_file_edit(_Struct):
    _fields_ = [
        ("address", blk_piece),
        ("address_new", blk_piece),
        ("kind", c_uint32),
        ("flags", c_uint32),
        ("document", c_uint32),
        ("is_old", c_uint32),
        ("edits", c_uint32),
        ("reserved", c_uint32),
    ]


blk_lsp_files_get = _declare("blk_lsp_files_get", blk_result, POINTER(blk_lsp_answer), POINTER(blk_lsp_file_edit), c_uint32, POINTER(c_uint32))
blk_lsp_references_get = _declare("blk_lsp_references_get", blk_result, POINTER(blk_lsp_answer), POINTER(blk_reference), c_uint32, POINTER(c_uint32))
blk_lsp_symbols_get = _declare("blk_lsp_symbols_get", blk_result, POINTER(blk_lsp_answer), POINTER(blk_symbol), POINTER(c_uint32), c_uint32, POINTER(c_uint32))
blk_lsp_folds_get = _declare("blk_lsp_folds_get", blk_result, POINTER(blk_lsp_answer), POINTER(blk_fold_given), c_uint32, POINTER(c_uint32))
blk_lsp_numbers_get = _declare("blk_lsp_numbers_get", blk_result, POINTER(blk_lsp_answer), POINTER(c_uint32), c_uint32, POINTER(c_uint32))
blk_lsp_token_edits_get = _declare("blk_lsp_token_edits_get", blk_result, POINTER(blk_lsp_answer), POINTER(blk_server_edit), c_uint32, POINTER(c_uint32), POINTER(c_uint32), c_uint32)
blk_lsp_proposals_get = _declare("blk_lsp_proposals_get", blk_result, POINTER(blk_lsp_answer), POINTER(blk_proposal), c_uint32, POINTER(c_uint32), POINTER(c_uint32))
blk_lsp_suggestions_get = _declare("blk_lsp_suggestions_get", blk_result, POINTER(blk_lsp_answer), POINTER(blk_suggestion), c_uint32, POINTER(c_uint32))
blk_lsp_problems_get = _declare("blk_lsp_problems_get", blk_result, POINTER(blk_lsp_answer), c_uint32, POINTER(blk_problem), c_uint32, POINTER(c_uint32))
blk_lsp_actions_get = _declare("blk_lsp_actions_get", blk_result, POINTER(blk_lsp_answer), POINTER(blk_action), c_uint32, POINTER(c_uint32))
class blk_lsp_signatures(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("count", c_uint32),
        ("active", c_uint32),
        ("signature", c_uint32),
        ("parameter", c_uint32),
        ("reserved", c_uint32),
    ]


blk_lsp_signatures_get = _declare("blk_lsp_signatures_get", blk_result, POINTER(blk_lsp_answer), POINTER(blk_lsp_signatures))
blk_lsp_words_get = _declare("blk_lsp_words_get", blk_result, POINTER(blk_lsp_answer), c_void_p, c_uint32, POINTER(c_uint32), POINTER(c_uint32))
blk_lsp_pattern_has = _declare("blk_lsp_pattern_has", c_uint32, POINTER(blk_lsp_answer), blk_piece)
blk_lsp_selector_score = _declare("blk_lsp_selector_score", c_uint32, POINTER(blk_lsp_answer), blk_piece, blk_piece)
blk_lsp_selector_score_cell = _declare("blk_lsp_selector_score_cell", c_uint32, POINTER(blk_lsp_answer), blk_piece, blk_piece, blk_piece, blk_piece)
BLK_LSP_CANCEL_REQUEST = 0
BLK_LSP_LOG_TRACE = 1
BLK_LSP_PROGRESS = 2
BLK_LSP_SET_TRACE = 3
BLK_LSP_CALL_HIERARCHY_INCOMING_CALLS = 4
BLK_LSP_CALL_HIERARCHY_OUTGOING_CALLS = 5
BLK_LSP_CLIENT_REGISTER_CAPABILITY = 6
BLK_LSP_CLIENT_UNREGISTER_CAPABILITY = 7
BLK_LSP_CODE_ACTION_RESOLVE = 8
BLK_LSP_CODE_LENS_RESOLVE = 9
BLK_LSP_COMPLETION_ITEM_RESOLVE = 10
BLK_LSP_DOCUMENT_LINK_RESOLVE = 11
BLK_LSP_EXIT = 12
BLK_LSP_INITIALIZE = 13
BLK_LSP_INITIALIZED = 14
BLK_LSP_INLAY_HINT_RESOLVE = 15
BLK_LSP_NOTEBOOK_DOCUMENT_DID_CHANGE = 16
BLK_LSP_NOTEBOOK_DOCUMENT_DID_CLOSE = 17
BLK_LSP_NOTEBOOK_DOCUMENT_DID_OPEN = 18
BLK_LSP_NOTEBOOK_DOCUMENT_DID_SAVE = 19
BLK_LSP_SHUTDOWN = 20
BLK_LSP_TELEMETRY_EVENT = 21
BLK_LSP_TEXT_DOCUMENT_CODE_ACTION = 22
BLK_LSP_TEXT_DOCUMENT_CODE_LENS = 23
BLK_LSP_TEXT_DOCUMENT_COLOR_PRESENTATION = 24
BLK_LSP_TEXT_DOCUMENT_COMPLETION = 25
BLK_LSP_TEXT_DOCUMENT_DECLARATION = 26
BLK_LSP_TEXT_DOCUMENT_DEFINITION = 27
BLK_LSP_TEXT_DOCUMENT_DIAGNOSTIC = 28
BLK_LSP_TEXT_DOCUMENT_DID_CHANGE = 29
BLK_LSP_TEXT_DOCUMENT_DID_CLOSE = 30
BLK_LSP_TEXT_DOCUMENT_DID_OPEN = 31
BLK_LSP_TEXT_DOCUMENT_DID_SAVE = 32
BLK_LSP_TEXT_DOCUMENT_DOCUMENT_COLOR = 33
BLK_LSP_TEXT_DOCUMENT_DOCUMENT_HIGHLIGHT = 34
BLK_LSP_TEXT_DOCUMENT_DOCUMENT_LINK = 35
BLK_LSP_TEXT_DOCUMENT_DOCUMENT_SYMBOL = 36
BLK_LSP_TEXT_DOCUMENT_FOLDING_RANGE = 37
BLK_LSP_TEXT_DOCUMENT_FORMATTING = 38
BLK_LSP_TEXT_DOCUMENT_HOVER = 39
BLK_LSP_TEXT_DOCUMENT_IMPLEMENTATION = 40
BLK_LSP_TEXT_DOCUMENT_INLAY_HINT = 41
BLK_LSP_TEXT_DOCUMENT_INLINE_COMPLETION = 42
BLK_LSP_TEXT_DOCUMENT_INLINE_VALUE = 43
BLK_LSP_TEXT_DOCUMENT_LINKED_EDITING_RANGE = 44
BLK_LSP_TEXT_DOCUMENT_MONIKER = 45
BLK_LSP_TEXT_DOCUMENT_ON_TYPE_FORMATTING = 46
BLK_LSP_TEXT_DOCUMENT_PREPARE_CALL_HIERARCHY = 47
BLK_LSP_TEXT_DOCUMENT_PREPARE_RENAME = 48
BLK_LSP_TEXT_DOCUMENT_PREPARE_TYPE_HIERARCHY = 49
BLK_LSP_TEXT_DOCUMENT_PUBLISH_DIAGNOSTICS = 50
BLK_LSP_TEXT_DOCUMENT_RANGE_FORMATTING = 51
BLK_LSP_TEXT_DOCUMENT_RANGES_FORMATTING = 52
BLK_LSP_TEXT_DOCUMENT_REFERENCES = 53
BLK_LSP_TEXT_DOCUMENT_RENAME = 54
BLK_LSP_TEXT_DOCUMENT_SELECTION_RANGE = 55
BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL = 56
BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL_DELTA = 57
BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_RANGE = 58
BLK_LSP_TEXT_DOCUMENT_SIGNATURE_HELP = 59
BLK_LSP_TEXT_DOCUMENT_TYPE_DEFINITION = 60
BLK_LSP_TEXT_DOCUMENT_WILL_SAVE = 61
BLK_LSP_TEXT_DOCUMENT_WILL_SAVE_WAIT_UNTIL = 62
BLK_LSP_TYPE_HIERARCHY_SUBTYPES = 63
BLK_LSP_TYPE_HIERARCHY_SUPERTYPES = 64
BLK_LSP_WINDOW_LOG_MESSAGE = 65
BLK_LSP_WINDOW_SHOW_DOCUMENT = 66
BLK_LSP_WINDOW_SHOW_MESSAGE = 67
BLK_LSP_WINDOW_SHOW_MESSAGE_REQUEST = 68
BLK_LSP_WINDOW_WORK_DONE_PROGRESS_CANCEL = 69
BLK_LSP_WINDOW_WORK_DONE_PROGRESS_CREATE = 70
BLK_LSP_WORKSPACE_APPLY_EDIT = 71
BLK_LSP_WORKSPACE_CODE_LENS_REFRESH = 72
BLK_LSP_WORKSPACE_CONFIGURATION = 73
BLK_LSP_WORKSPACE_DIAGNOSTIC = 74
BLK_LSP_WORKSPACE_DIAGNOSTIC_REFRESH = 75
BLK_LSP_WORKSPACE_DID_CHANGE_CONFIGURATION = 76
BLK_LSP_WORKSPACE_DID_CHANGE_WATCHED_FILES = 77
BLK_LSP_WORKSPACE_DID_CHANGE_WORKSPACE_FOLDERS = 78
BLK_LSP_WORKSPACE_DID_CREATE_FILES = 79
BLK_LSP_WORKSPACE_DID_DELETE_FILES = 80
BLK_LSP_WORKSPACE_DID_RENAME_FILES = 81
BLK_LSP_WORKSPACE_EXECUTE_COMMAND = 82
BLK_LSP_WORKSPACE_FOLDING_RANGE_REFRESH = 83
BLK_LSP_WORKSPACE_INLAY_HINT_REFRESH = 84
BLK_LSP_WORKSPACE_INLINE_VALUE_REFRESH = 85
BLK_LSP_WORKSPACE_SEMANTIC_TOKENS_REFRESH = 86
BLK_LSP_WORKSPACE_SYMBOL = 87
BLK_LSP_WORKSPACE_TEXT_DOCUMENT_CONTENT = 88
BLK_LSP_WORKSPACE_TEXT_DOCUMENT_CONTENT_REFRESH = 89
BLK_LSP_WORKSPACE_WILL_CREATE_FILES = 90
BLK_LSP_WORKSPACE_WILL_DELETE_FILES = 91
BLK_LSP_WORKSPACE_WILL_RENAME_FILES = 92
BLK_LSP_WORKSPACE_WORKSPACE_FOLDERS = 93
BLK_LSP_WORKSPACE_SYMBOL_RESOLVE = 94
class blk_together_limits(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("runs_max", c_uint32),
        ("edits_max", c_uint32),
        ("kept_bytes_max", c_uint32),
        ("inbox_bytes_max", c_uint32),
        ("messages_max", c_uint32),
        ("writes_max", c_uint32),
        ("people_max", c_uint32),
        ("present_max", c_uint32),
        ("selections_max", c_uint32),
    ]


BLK_TOGETHER_STARTS = 1
class blk_together_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("flags", c_uint32),
        ("allocator", blk_allocator),
        ("document", c_void_p),
        ("limits", POINTER(blk_together_limits)),
        ("session", c_uint64),
        ("person", c_uint64),
    ]


blk_together_create = _declare("blk_together_create", blk_result, POINTER(blk_together_options), POINTER(c_void_p))
blk_together_destroy = _declare("blk_together_destroy", blk_result, c_void_p)
blk_together_reserve = _declare("blk_together_reserve", blk_result, c_void_p, POINTER(blk_together_limits))
BLK_TOGETHER_FULL_NONE = 0
BLK_TOGETHER_FULL_RUNS = 1
BLK_TOGETHER_FULL_EDITS = 2
BLK_TOGETHER_FULL_KEPT = 3
BLK_TOGETHER_FULL_PEOPLE = 4
BLK_TOGETHER_FULL_INBOX = 5
BLK_TOGETHER_FULL_MESSAGES = 6
BLK_TOGETHER_FULL_WRITES = 7
BLK_TOGETHER_FULL_DOCUMENT = 8
BLK_TOGETHER_FULL_COUNT = 9
BLK_TOGETHER_FULL_PRESENT = 10
class blk_together_info(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("full", c_uint32),
        ("runs", c_uint32),
        ("runs_max", c_uint32),
        ("edits", c_uint32),
        ("edits_max", c_uint32),
        ("kept_bytes", c_uint32),
        ("kept_bytes_max", c_uint32),
        ("inbox_bytes", c_uint32),
        ("inbox_bytes_max", c_uint32),
        ("messages", c_uint32),
        ("messages_max", c_uint32),
        ("people", c_uint32),
        ("people_max", c_uint32),
        ("present", c_uint32),
        ("present_max", c_uint32),
        ("has_unsent", c_uint32),
        ("has_unseen", c_uint32),
        ("reserved_bytes", c_uint64),
        ("newline", c_uint32),
        ("has_mark", c_uint32),
        ("writes_max", c_uint32),
        ("reserved", c_uint32),
    ]


blk_together_info_get = _declare("blk_together_info_get", blk_result, c_void_p, POINTER(blk_together_info))
blk_together_mark_set = _declare("blk_together_mark_set", blk_result, c_void_p, c_uint32)
BLK_TOGETHER_MESSAGE_BYTES_MIN = 1024
BLK_TOGETHER_MESSAGE_WRONG = 0
BLK_TOGETHER_MESSAGE_EDITS = 1
BLK_TOGETHER_MESSAGE_SEEN = 2
BLK_TOGETHER_MESSAGE_CURSORS = 3
BLK_TOGETHER_MESSAGE_SAVING = 4
blk_together_message_kind = _declare("blk_together_message_kind", c_uint32, c_void_p, c_void_p, c_uint64)
blk_together_send = _declare("blk_together_send", blk_result, c_void_p, c_void_p, c_uint64, POINTER(c_uint64))
blk_together_receive = _declare("blk_together_receive", blk_result, c_void_p, c_void_p, c_uint64, c_uint32)
class blk_together_answer(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("is_more", c_uint32),
        ("waiting", c_uint32),
        ("full", c_uint32),
        ("tag", c_uint32),
        ("changed", c_uint32),
        ("missing_bytes", c_uint64),
    ]


blk_together_step = _declare("blk_together_step", blk_result, c_void_p, c_uint32, POINTER(blk_together_answer))
blk_together_forget_waiting = _declare("blk_together_forget_waiting", None, c_void_p)
blk_together_seen = _declare("blk_together_seen", blk_result, c_void_p, c_void_p, c_uint64, POINTER(c_uint64))
blk_together_missing = _declare("blk_together_missing", blk_result, c_void_p, blk_piece, POINTER(c_uint64), c_void_p, c_uint64, POINTER(c_uint64))
BLK_TOGETHER_NAME_BYTES_MAX = 64
class blk_together_cursors(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("count", c_uint32),
        ("selections", POINTER(blk_selection)),
        ("name", c_void_p),
        ("name_bytes", c_uint64),
    ]


blk_together_cursors_write = _declare("blk_together_cursors_write", blk_result, c_void_p, POINTER(blk_together_cursors), c_void_p, c_uint64, POINTER(c_uint64))
class blk_together_present(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("name_bytes", c_uint32),
        ("person", c_uint64),
        ("name", c_void_p),
        ("selections", c_uint64),
    ]


blk_together_present_get = _declare("blk_together_present_get", blk_result, c_void_p, c_uint32, POINTER(blk_together_present))
blk_together_selections = _declare("blk_together_selections", c_uint32, c_void_p, c_uint32, POINTER(blk_selection), c_uint32)
blk_together_gone = _declare("blk_together_gone", blk_result, c_void_p, c_uint64)
BLK_VIM_CLOSES_PAIRS = 1
BLK_VIM_FINDS_LINES = 2
class blk_vim_options(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("work_bytes_max", c_uint32),
        ("text_bytes_max", c_uint32),
        ("keys_max", c_uint32),
        ("repeat_keys_max", c_uint32),
        ("mappings_max", c_uint32),
        ("mapping_keys_max", c_uint32),
        ("insert_bytes_max", c_uint32),
        ("block_rows_max", c_uint32),
        ("windows_max", c_uint32),
        ("events_max", c_uint32),
        ("event_bytes_max", c_uint32),
        ("actions_max", c_uint32),
        ("commands_max", c_uint32),
        ("history_bytes_max", c_uint32),
        ("flags", c_uint32),
        ("allocator", blk_allocator),
    ]


blk_vim_create = _declare("blk_vim_create", blk_result, POINTER(blk_vim_options), POINTER(c_void_p))
blk_vim_destroy = _declare("blk_vim_destroy", None, c_void_p)
BLK_VIM_TAG_FIRST = 2147483648
blk_vim_window_open = _declare("blk_vim_window_open", blk_result, c_void_p, c_void_p, c_void_p, c_void_p, POINTER(c_uint32))
blk_vim_window_close = _declare("blk_vim_window_close", blk_result, c_void_p, c_uint32)
blk_vim_window_name = _declare("blk_vim_window_name", blk_result, c_void_p, c_uint32, blk_piece)
blk_vim_window_follow = _declare("blk_vim_window_follow", blk_result, c_void_p, c_uint32, c_uint32)
BLK_VIM_KEY_ESCAPE = 1114112
BLK_VIM_KEY_ENTER = 1114113
BLK_VIM_KEY_TAB = 1114114
BLK_VIM_KEY_BACKSPACE = 1114115
BLK_VIM_KEY_DELETE = 1114116
BLK_VIM_KEY_INSERT = 1114117
BLK_VIM_KEY_HOME = 1114118
BLK_VIM_KEY_END = 1114119
BLK_VIM_KEY_PAGE_UP = 1114120
BLK_VIM_KEY_PAGE_DOWN = 1114121
BLK_VIM_KEY_LEFT = 1114122
BLK_VIM_KEY_RIGHT = 1114123
BLK_VIM_KEY_UP = 1114124
BLK_VIM_KEY_DOWN = 1114125
BLK_VIM_KEY_F1 = 1114126
BLK_VIM_SHIFT = 2097152
BLK_VIM_CONTROL = 4194304
BLK_VIM_ALT = 8388608
BLK_VIM_SUPER = 16777216
blk_vim_key = _declare("blk_vim_key", blk_result, c_void_p, c_uint32, c_uint32, c_uint64, POINTER(c_uint32))
blk_vim_text = _declare("blk_vim_text", blk_result, c_void_p, c_uint32, blk_piece, c_uint64)
BLK_VIM_KEYS_MAP = 1
BLK_VIM_KEYS_FIRST = 2
blk_vim_keys = _declare("blk_vim_keys", blk_result, c_void_p, c_uint32, blk_piece, c_uint32, c_uint64)
blk_vim_wait_until = _declare("blk_vim_wait_until", c_uint64, c_void_p)
blk_vim_wait_end = _declare("blk_vim_wait_end", blk_result, c_void_p, c_uint64)
blk_vim_escape = _declare("blk_vim_escape", blk_result, c_void_p, c_uint32, c_uint64)
BLK_VIM_NORMAL = 0
BLK_VIM_INSERT = 1
BLK_VIM_REPLACE = 2
BLK_VIM_VISUAL = 3
BLK_VIM_VISUAL_LINE = 4
BLK_VIM_VISUAL_BLOCK = 5
BLK_VIM_COMMAND_LINE = 6
BLK_VIM_CURSOR_BLOCK = 0
BLK_VIM_CURSOR_BAR = 1
BLK_VIM_CURSOR_UNDER = 2
BLK_VIM_CURSOR_HALF = 3
BLK_VIM_CURSOR_HIDDEN = 4
BLK_VIM_STATE_OPERATOR = 1
BLK_VIM_STATE_WAITING = 2
BLK_VIM_STATE_MATCHES = 4
BLK_VIM_STATE_ONE_COMMAND = 8
BLK_VIM_STATE_FINDING = 16
BLK_VIM_STATE_ALMOST_FULL = 32
BLK_VIM_SAYS = 0
BLK_VIM_WARNS = 1
BLK_VIM_FAILS = 2
class blk_vim_state(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("mode", c_uint32),
        ("cursor_shape", c_uint32),
        ("flags", c_uint32),
        ("cursor", c_uint64),
        ("anchor", c_uint64),
        ("recording", c_uint32),
        ("find_letter", c_uint32),
        ("line_kind", c_uint32),
        ("line_cursor", c_uint32),
        ("line", blk_piece),
        ("question", blk_piece),
        ("keys", blk_piece),
        ("message", blk_piece),
        ("message_level", c_uint32),
        ("reserved", c_uint32),
        ("missing_bytes", c_uint64),
    ]


blk_vim_state_get = _declare("blk_vim_state_get", blk_result, c_void_p, c_uint32, POINTER(blk_vim_state))
class blk_vim_match(_Struct):
    _fields_ = [
        ("start", c_uint64),
        ("end", c_uint64),
        ("is_current", c_uint32),
        ("reserved", c_uint32),
    ]


blk_vim_matches = _declare("blk_vim_matches", c_uint32, c_void_p, c_uint32, c_uint64, c_uint64, POINTER(blk_vim_match), c_uint32)
BLK_VIM_EVENT_MODE = 1
BLK_VIM_EVENT_STATE = 2
BLK_VIM_EVENT_MESSAGE = 3
BLK_VIM_EVENT_BELL = 4
BLK_VIM_EVENT_SEARCH = 5
BLK_VIM_EVENT_YANK = 6
BLK_VIM_EVENT_OPTION = 7
BLK_VIM_EVENT_FIND = 8
BLK_VIM_EVENT_REQUEST = 9
BLK_VIM_REQUEST_CLIPBOARD_READ = 1
BLK_VIM_REQUEST_CLIPBOARD_WRITE = 2
BLK_VIM_REQUEST_ACTION = 3
BLK_VIM_REQUEST_COMMAND = 4
BLK_VIM_REQUEST_ROOM = 5
BLK_VIM_EVENT_WAITS = 1
BLK_VIM_EVENT_BANG = 2
BLK_VIM_EVENT_HAS_RANGE = 4
BLK_VIM_EVENT_HAS_COUNT = 8
BLK_VIM_EVENT_HAS_COLUMN = 16
BLK_VIM_EVENT_OF_KEYS = 32
BLK_VIM_CHARS = 0
BLK_VIM_LINES = 1
BLK_VIM_BLOCK = 2
class blk_vim_event(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("kind", c_uint32),
        ("window_number", c_uint32),
        ("request", c_uint32),
        ("request_number", c_uint32),
        ("flags", c_uint32),
        ("count", c_uint32),
        ("reg", c_uint32),
        ("letter", c_uint32),
        ("level", c_uint32),
        ("text_kind", c_uint32),
        ("reserved", c_uint32),
        ("start", c_uint64),
        ("end", c_uint64),
        ("line_first", c_uint64),
        ("line_last", c_uint64),
        ("name", blk_piece),
        ("text", blk_piece),
        ("missing_bytes", c_uint64),
        ("column", c_uint64),
    ]


blk_vim_event_next = _declare("blk_vim_event_next", blk_result, c_void_p, POINTER(blk_vim_event))
class blk_vim_reply(_Struct):
    _fields_ = [
        ("size", c_uint32),
        ("is_failed", c_uint32),
        ("text_kind", c_uint32),
        ("reserved", c_uint32),
        ("text", blk_piece),
        ("message", blk_piece),
        ("window_number", c_uint32),
        ("reserved_more", c_uint32),
    ]


blk_vim_answer = _declare("blk_vim_answer", blk_result, c_void_p, c_uint32, POINTER(blk_vim_reply), c_uint64)
blk_vim_command = _declare("blk_vim_command", blk_result, c_void_p, c_uint32, blk_piece, c_uint64)
BLK_VIM_MAP_NORMAL = 1
BLK_VIM_MAP_VISUAL = 2
BLK_VIM_MAP_OPERATOR = 4
BLK_VIM_MAP_INSERT = 8
BLK_VIM_MAP_LINE = 16
BLK_VIM_MAP_AGAIN = 256
BLK_VIM_MAP_OWN = 512
blk_vim_map = _declare("blk_vim_map", blk_result, c_void_p, c_uint32, blk_piece, blk_piece)
blk_vim_unmap = _declare("blk_vim_unmap", blk_result, c_void_p, c_uint32, blk_piece)
BLK_VIM_ACTION_OPERATOR = 1
BLK_VIM_ACTION_LETTER = 2
BLK_VIM_ACTION_WAITS = 4
BLK_VIM_ACTION_REPEATS = 8
BLK_VIM_ACTION_ENDS_VISUAL = 16
blk_vim_action_define = _declare("blk_vim_action_define", blk_result, c_void_p, blk_piece, c_uint32, blk_piece)
BLK_VIM_COMMAND_RANGE = 1
BLK_VIM_COMMAND_BANG = 2
BLK_VIM_COMMAND_ARGUMENTS = 4
BLK_VIM_COMMAND_WAITS = 8
blk_vim_command_define = _declare("blk_vim_command_define", blk_result, c_void_p, blk_piece, c_uint32, c_uint32)
blk_vim_register_get = _declare("blk_vim_register_get", blk_result, c_void_p, c_uint32, POINTER(blk_piece), POINTER(c_uint32))
blk_vim_register_set = _declare("blk_vim_register_set", blk_result, c_void_p, c_uint32, blk_piece, c_uint32)
blk_vim_option_get = _declare("blk_vim_option_get", blk_result, c_void_p, c_uint32, blk_piece, POINTER(blk_piece))

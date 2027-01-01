// Written by `tools/bindings` from `include/`. Do not edit it.
@file:Suppress("ktlint")

package io.github.osmait.blinky

/**
 * Every number and every function of the headers, with their names: `blinky.h` says what each one does.
 *
 * An address is a `Long`, and a struct is the address of one, also where C gives it by its value. What C answers by
 * its value is written in `answer`. [RawMemory] gives memory to them, and each struct, as [blk_piece], says where its
 * fields are. An `uint32_t` is an `Int` with the same bits.
 *
 * **Here a mistake is as in C**: it may stop the program, or be a wrong read of memory.
 */
public object Raw {
    init {
        Library.load()
        Library.rawStart(Raw::class.java)
    }

    public const val BLK_VERSION_MAJOR: Int = 0
    public const val BLK_VERSION_MINOR: Int = 8
    public const val BLK_VERSION_PATCH: Int = 0
    public const val BLK_VERSION: Int = 8000
    public const val BLK_OK: Int = 0
    public const val BLK_LIMIT_REACHED: Int = -1
    public const val BLK_INVALID: Int = -2
    public const val BLK_SNAPSHOT_HOLDS_MEMORY: Int = -3
    public const val BLK_NOTHING_TO_DO: Int = -4
    public const val BLK_OUT_OF_MEMORY: Int = -5
    public const val BLK_BUSY: Int = -6
    public const val BLK_NEEDS_TOKENS: Int = -7
    public const val BLK_UNSUPPORTED: Int = -8
    public const val BLK_NEEDS_WIDTHS: Int = -9
    public const val BLK_DOCUMENT_REPLACES_INVALID: Int = 1
    public const val BLK_NEWLINE_LF: Int = 0
    public const val BLK_NEWLINE_CRLF: Int = 1
    public const val BLK_EDIT_MOVES_ANCHORS: Int = 1
    public const val BLK_COMMAND_CONTINUES: Int = 1
    public const val BLK_COMMAND_FORGETS: Int = 2
    public const val BLK_SIDE_BEFORE: Int = 0
    public const val BLK_SIDE_AFTER: Int = 1
    public const val BLK_ENCODING_UTF8: Int = 0
    public const val BLK_ENCODING_UTF16: Int = 1
    public const val BLK_ENCODING_UTF32: Int = 2
    public const val BLK_SAVE_MARK: Int = 1
    public const val BLK_SEARCH_IGNORES_CASE: Int = 1
    public const val BLK_SEARCH_APART: Int = 2
    public const val BLK_SEARCH_END: Int = 0
    public const val BLK_SEARCH_FOUND: Int = 1
    public const val BLK_SEARCH_MORE: Int = 2
    public const val BLK_LANGUAGE_UNKNOWN: Int = Int.MIN_VALUE
    public const val BLK_COLOURS_GOOD: Int = 0
    public const val BLK_COLOURS_TOO_LONG: Int = 1
    public const val BLK_COLOURS_WRONG: Int = 2
    public const val BLK_COLOURS_SLOW: Int = 3
    public const val BLK_DOCUMENT_REFUSES_UNDO: Int = 2
    public const val BLK_COMMAND_OF_OTHERS: Int = 4
    public const val BLK_AUTHOR_REDO: Int = 1
    public const val BLK_AUTHOR_IS_LAST: Int = 2
    public const val BLK_AUTHOR_ONLY_ROOM: Int = 4
    public const val BLK_SETTING_TABS: Int = 1
    public const val BLK_SETTING_STICKY_TAB_STOPS: Int = 2
    public const val BLK_SETTING_KEEPS_OVERLAPS: Int = 4
    public const val BLK_SETTING_IGNORES_TAB_STOPS: Int = 8
    public const val BLK_SETTING_OVERTYPE: Int = 16
    public const val BLK_SETTING_KEEPS_AUTO_SPACES: Int = 32
    public const val BLK_SETTING_PASTE_INSERTS: Int = 64
    public const val BLK_SETTING_EMPTY_CUTS_NOTHING: Int = 128
    public const val BLK_SETTING_COMMENT_NO_SPACE: Int = 256
    public const val BLK_SETTING_COMMENT_BLANKS: Int = 512
    public const val BLK_SETTING_READ_ONLY: Int = 1024
    public const val BLK_SETTING_PASTE_INDENTS: Int = 2048
    public const val BLK_SETTING_PASTE_STRINGS_KEPT: Int = 4096
    public const val BLK_SETTING_TRIMS_ON_DELETE: Int = 8192
    public const val BLK_INDENT_FULL: Int = 0
    public const val BLK_INDENT_ADVANCED: Int = 1
    public const val BLK_INDENT_BRACKETS: Int = 2
    public const val BLK_INDENT_KEEP: Int = 3
    public const val BLK_INDENT_NONE: Int = 4
    public const val BLK_CLOSE_BY_LANGUAGE: Int = 0
    public const val BLK_CLOSE_ALWAYS: Int = 1
    public const val BLK_CLOSE_BEFORE_WHITESPACE: Int = 2
    public const val BLK_CLOSE_NEVER: Int = 3
    public const val BLK_CLOSED_AUTO: Int = 0
    public const val BLK_CLOSED_ALWAYS: Int = 1
    public const val BLK_CLOSED_NEVER: Int = 2
    public const val BLK_SURROUND_BY_LANGUAGE: Int = 0
    public const val BLK_SURROUND_QUOTES: Int = 1
    public const val BLK_SURROUND_BRACKETS: Int = 2
    public const val BLK_SURROUND_NEVER: Int = 3
    public const val BLK_PASTE_SPREAD: Int = 0
    public const val BLK_PASTE_FULL: Int = 1
    public const val BLK_MATCH_FIND: Int = 0
    public const val BLK_MATCH_CASE: Int = 1
    public const val BLK_MATCH_ANY_CASE: Int = 2
    public const val BLK_FIND_TEXT: Int = 1
    public const val BLK_FIND_REVEALED: Int = 2
    public const val BLK_FIND_REGEX: Int = 4
    public const val BLK_FIND_WHOLE_WORD: Int = 8
    public const val BLK_FIND_MATCHING_CASE: Int = 16
    public const val BLK_FULL_NONE: Int = 0
    public const val BLK_FULL_FIXED: Int = 1
    public const val BLK_FULL_TEXT: Int = 2
    public const val BLK_FULL_UNDO_STEPS: Int = 3
    public const val BLK_FULL_ANCHORS: Int = 4
    public const val BLK_FULL_EDITS: Int = 5
    public const val BLK_FULL_EDITS_TEXT: Int = 6
    public const val BLK_FULL_LINE: Int = 7
    public const val BLK_FULL_SORT_LINES: Int = 8
    public const val BLK_FULL_FIND: Int = 9
    public const val BLK_FULL_SNIPPET_MARKERS: Int = 10
    public const val BLK_FULL_SNIPPET_BYTES: Int = 11
    public const val BLK_FULL_SNIPPET_EDITS: Int = 12
    public const val BLK_FULL_OTHER_EDITS: Int = 13
    public const val BLK_FULL_AUTHOR: Int = 14
    public const val BLK_DO_MOVE_TO: Int = 0
    public const val BLK_DO_LAST_MOVE_TO: Int = 1
    public const val BLK_DO_LEFT: Int = 2
    public const val BLK_DO_RIGHT: Int = 3
    public const val BLK_DO_LEFT_HALF: Int = 4
    public const val BLK_DO_RIGHT_HALF: Int = 5
    public const val BLK_DO_UP: Int = 6
    public const val BLK_DO_DOWN: Int = 7
    public const val BLK_DO_BLANK_BEFORE: Int = 8
    public const val BLK_DO_BLANK_AFTER: Int = 9
    public const val BLK_DO_ROW_START: Int = 10
    public const val BLK_DO_ROW_FIRST_TEXT: Int = 11
    public const val BLK_DO_ROW_CENTER: Int = 12
    public const val BLK_DO_ROW_END: Int = 13
    public const val BLK_DO_ROW_LAST_TEXT: Int = 14
    public const val BLK_DO_HOME: Int = 15
    public const val BLK_DO_END: Int = 16
    public const val BLK_DO_LINE_START: Int = 17
    public const val BLK_DO_LINE_END: Int = 18
    public const val BLK_DO_TOP: Int = 19
    public const val BLK_DO_BOTTOM: Int = 20
    public const val BLK_DO_SELECT_ALL: Int = 21
    public const val BLK_DO_LINE_SELECT: Int = 22
    public const val BLK_DO_LAST_LINE_SELECT: Int = 23
    public const val BLK_DO_EXPAND_LINE: Int = 24
    public const val BLK_DO_COLUMN_SELECT: Int = 25
    public const val BLK_DO_COLUMN_LEFT: Int = 26
    public const val BLK_DO_COLUMN_RIGHT: Int = 27
    public const val BLK_DO_COLUMN_UP: Int = 28
    public const val BLK_DO_COLUMN_DOWN: Int = 29
    public const val BLK_DO_ADD_UP: Int = 30
    public const val BLK_DO_ADD_DOWN: Int = 31
    public const val BLK_DO_CREATE_CURSOR: Int = 32
    public const val BLK_DO_WORD_LEFT: Int = 33
    public const val BLK_DO_WORD_RIGHT: Int = 34
    public const val BLK_DO_WORD_SELECT: Int = 35
    public const val BLK_DO_LAST_WORD_SELECT: Int = 36
    public const val BLK_DO_CANCEL: Int = 37
    public const val BLK_DO_ONE_CURSOR: Int = 38
    public const val BLK_DO_TYPE: Int = 39
    public const val BLK_DO_DELETE_LEFT: Int = 40
    public const val BLK_DO_DELETE_RIGHT: Int = 41
    public const val BLK_DO_PASTE: Int = 42
    public const val BLK_DO_CUT: Int = 43
    public const val BLK_DO_TAB: Int = 44
    public const val BLK_DO_OUTDENT: Int = 45
    public const val BLK_DO_INDENT: Int = 46
    public const val BLK_DO_COMPOSE_START: Int = 47
    public const val BLK_DO_COMPOSE: Int = 48
    public const val BLK_DO_COMPOSE_END: Int = 49
    public const val BLK_DO_WORD_DELETE_LEFT: Int = 50
    public const val BLK_DO_WORD_DELETE_RIGHT: Int = 51
    public const val BLK_DO_DELETE_WORD: Int = 52
    public const val BLK_DO_COPY_LINES: Int = 53
    public const val BLK_DO_DUPLICATE: Int = 54
    public const val BLK_DO_MOVE_LINES: Int = 55
    public const val BLK_DO_SORT_LINES: Int = 56
    public const val BLK_DO_DELETE_DUPLICATES: Int = 57
    public const val BLK_DO_REVERSE_LINES: Int = 58
    public const val BLK_DO_DELETE_LINES: Int = 59
    public const val BLK_DO_LINE_BEFORE: Int = 60
    public const val BLK_DO_LINE_AFTER: Int = 61
    public const val BLK_DO_DELETE_ALL_LEFT: Int = 62
    public const val BLK_DO_DELETE_ALL_RIGHT: Int = 63
    public const val BLK_DO_JOIN_LINES: Int = 64
    public const val BLK_DO_TRANSPOSE: Int = 65
    public const val BLK_DO_CARET_LEFT: Int = 66
    public const val BLK_DO_CARET_RIGHT: Int = 67
    public const val BLK_DO_TRANSPOSE_LETTERS: Int = 68
    public const val BLK_DO_CASE: Int = 69
    public const val BLK_DO_LINE_COMMENT: Int = 70
    public const val BLK_DO_BLOCK_COMMENT: Int = 71
    public const val BLK_DO_TRIM_WHITESPACE: Int = 72
    public const val BLK_DO_CURSOR_UNDO: Int = 73
    public const val BLK_DO_CURSOR_REDO: Int = 74
    public const val BLK_DO_UNDO: Int = 75
    public const val BLK_DO_REDO: Int = 76
    public const val BLK_DO_INDENTATION_TO_SPACES: Int = 77
    public const val BLK_DO_INDENTATION_TO_TABS: Int = 78
    public const val BLK_DO_REINDENT: Int = 79
    public const val BLK_DO_REINDENT_SELECTED: Int = 80
    public const val BLK_DO_SEQUENCE_CONTINUE: Int = 81
    public const val BLK_DO_SEQUENCE_CANCEL: Int = 82
    public const val BLK_DO_ADD_NEXT_MATCH: Int = 83
    public const val BLK_DO_ADD_PREVIOUS_MATCH: Int = 84
    public const val BLK_DO_MOVE_NEXT_MATCH: Int = 85
    public const val BLK_DO_MOVE_PREVIOUS_MATCH: Int = 86
    public const val BLK_DO_SELECT_MATCHES: Int = 87
    public const val BLK_DO_SNIPPET_NEXT: Int = 88
    public const val BLK_DO_SNIPPET_PREVIOUS: Int = 89
    public const val BLK_DO_SNIPPET_FINISH: Int = 90
    public const val BLK_DO_SNIPPET_LEAVE: Int = 91
    public const val BLK_DO_MARK_SET: Int = 92
    public const val BLK_DO_MARK_GO: Int = 93
    public const val BLK_DO_MARK_SELECT: Int = 94
    public const val BLK_DO_MARK_CANCEL: Int = 95
    public const val BLK_DO_DROP_NOTHING: Int = 96
    public const val BLK_DO_DROP: Int = 97
    public const val BLK_DO_VALUE_PREVIOUS: Int = 98
    public const val BLK_DO_VALUE_NEXT: Int = 99
    public const val BLK_DO_FINAL_BREAK: Int = 100
    public const val BLK_DO_UNUSUAL_BREAKS: Int = 101
    public const val BLK_DO_BRACKET_JUMP: Int = 102
    public const val BLK_DO_BRACKET_SELECT: Int = 103
    public const val BLK_DO_BRACKET_SELECT_INSIDE: Int = 104
    public const val BLK_DO_BRACKET_REMOVE: Int = 105
    public const val BLK_DO_GROW: Int = 106
    public const val BLK_DO_SHRINK: Int = 107
    public const val BLK_DO_ADD_LINE_ENDS: Int = 108
    public const val BLK_DO_ADD_TO_BOTTOM: Int = 109
    public const val BLK_DO_ADD_TO_TOP: Int = 110
    public const val BLK_DO_NEXT_CURSOR: Int = 111
    public const val BLK_DO_PREVIOUS_CURSOR: Int = 112
    public const val BLK_DO_LINE_BREAK: Int = 113
    public const val BLK_HOW_SELECTING: Int = 1
    public const val BLK_HOW_STICKY: Int = 2
    public const val BLK_HOW_PAGED: Int = 4
    public const val BLK_HOW_WHOLE_LINE: Int = 8
    public const val BLK_HOW_CONTINUING: Int = 16
    public const val BLK_HOW_KEYBOARD: Int = 32
    public const val BLK_HOW_WHOLE_LINE_TEXT: Int = 64
    public const val BLK_HOW_BLOCK: Int = 128
    public const val BLK_HOW_SPACING: Int = 256
    public const val BLK_HOW_WORD_ONLY: Int = 512
    public const val BLK_HOW_DOWN: Int = 1024
    public const val BLK_HOW_AUTO_SAVE: Int = 2048
    public const val BLK_HOW_WITHOUT_TOKENS: Int = 4096
    public const val BLK_HOW_COPYING: Int = 8192
    public const val BLK_HOW_KEEPING_STRINGS: Int = 16384
    public const val BLK_WORD_START: Int = 0
    public const val BLK_WORD_START_FAST: Int = 1
    public const val BLK_WORD_END: Int = 2
    public const val BLK_WORD_ACCESSIBLE: Int = 3
    public const val BLK_WORD_PART: Int = 4
    public const val BLK_CASE_UPPER: Int = 0
    public const val BLK_CASE_LOWER: Int = 1
    public const val BLK_CASE_TITLE: Int = 2
    public const val BLK_CASE_SNAKE: Int = 3
    public const val BLK_CASE_CAMEL: Int = 4
    public const val BLK_CASE_PASCAL: Int = 5
    public const val BLK_CASE_KEBAB: Int = 6
    public const val BLK_COMMENT_TOGGLE: Int = 0
    public const val BLK_COMMENT_ADD: Int = 1
    public const val BLK_COMMENT_REMOVE: Int = 2
    public const val BLK_PAIR_DOES_NOTHING: Int = 0
    public const val BLK_PAIR_CLOSES: Int = 1
    public const val BLK_PAIR_GOES_OVER: Int = 2
    public const val BLK_NEXT_END: Int = 0
    public const val BLK_NEXT_WIDTHS: Int = 1
    public const val BLK_NEXT_COLOURS: Int = 2
    public const val BLK_NEXT_ROOM: Int = 3
    public const val BLK_SNIPPET_KEEPING_BLANKS: Int = 1
    public const val BLK_SNIPPET_JOINED_TO_LAST: Int = 2
    public const val BLK_SNIPPET_JOINED_TO_NEXT: Int = 4
    public const val BLK_SNIPPET_HAS_TIME: Int = 8
    public const val BLK_SNIPPET_HAS_RANDOM: Int = 16
    public const val BLK_SNIPPET_WINDOWS_PATHS: Int = 32
    public const val BLK_SNIPPET_WITHOUT_TOKENS: Int = 64
    public const val BLK_BLANKS_USUAL: Int = 0
    public const val BLK_BLANKS_ADJUSTED: Int = 1
    public const val BLK_BLANKS_KEPT: Int = 2
    public const val BLK_BRACKET_BESIDE: Int = 0
    public const val BLK_BRACKET_ENCLOSING: Int = 1
    public const val BLK_BRACKET_AROUND: Int = 2
    public const val BLK_CODE_PLAIN: Int = 0
    public const val BLK_CODE_COMMENT: Int = 1
    public const val BLK_CODE_STRING: Int = 2
    public const val BLK_CODE_REGEX: Int = 3
    public const val BLK_LANGUAGE_OF_TEXT: Int = -1
    public const val BLK_MARK_START_AFTER: Int = 1
    public const val BLK_MARK_END_AFTER: Int = 2
    public const val BLK_MARK_COLLAPSES: Int = 4
    public const val BLK_PAINT_TEXT: Int = 1
    public const val BLK_PAINT_BACK: Int = 2
    public const val BLK_PAINT_BLOCK: Int = 4
    public const val BLK_PAINT_BEFORE: Int = 8
    public const val BLK_PAINT_AFTER: Int = 16
    public const val BLK_PAINT_GLYPH: Int = 32
    public const val BLK_PAINT_LINES: Int = 64
    public const val BLK_PAINT_FIRST_LINE: Int = 128
    public const val BLK_PAINT_MARGIN: Int = 256
    public const val BLK_PAINT_NUMBER: Int = 512
    public const val BLK_PAINT_RULER: Int = 1024
    public const val BLK_PAINT_MINIMAP: Int = 2048
    public const val BLK_DECORATION_WHOLE_LINE: Int = 1
    public const val BLK_DECORATION_SHOW_EMPTY: Int = 2
    public const val BLK_DECORATION_MOVES_LETTERS: Int = 4
    public const val BLK_DECORATION_HIDE_IN_COMMENT: Int = 8
    public const val BLK_DECORATION_HIDE_IN_STRING: Int = 16
    public const val BLK_DECORATION_IS_PROBLEM: Int = 32
    public const val BLK_DECORATION_IS_FONT: Int = 64
    public const val BLK_DECORATION_KEEPS_LANE: Int = 128
    public const val BLK_DECORATION_FROM_LEFT: Int = 256
    public const val BLK_DECORATION_FROM_RIGHT: Int = 512
    public const val BLK_GIVEN_LAYERS: Int = 2
    public const val BLK_GIVEN_KEEPS_LINES: Int = 1
    public const val BLK_WRAP_OFF: Int = 0
    public const val BLK_WRAP_ON: Int = 1
    public const val BLK_WRAP_COLUMN: Int = 2
    public const val BLK_WRAP_BOUNDED: Int = 3
    public const val BLK_WRAP_INHERIT: Int = 4
    public const val BLK_WRAP_INDENT_NONE: Int = 0
    public const val BLK_WRAP_INDENT_SAME: Int = 1
    public const val BLK_WRAP_INDENT_ONE: Int = 2
    public const val BLK_WRAP_INDENT_DEEP: Int = 3
    public const val BLK_WHITESPACE_NONE: Int = 0
    public const val BLK_WHITESPACE_BOUNDARY: Int = 1
    public const val BLK_WHITESPACE_SELECTED: Int = 2
    public const val BLK_WHITESPACE_TRAILING: Int = 3
    public const val BLK_WHITESPACE_ALL: Int = 4
    public const val BLK_VIEW_MEASURES_LETTERS: Int = 1
    public const val BLK_VIEW_KEEPS_WORDS: Int = 2
    public const val BLK_VIEW_CUTS_ESCAPED: Int = 4
    public const val BLK_VIEW_WRAP_INDICATOR: Int = 8
    public const val BLK_VIEW_PAST_LAST_LINE: Int = 16
    public const val BLK_VIEW_ROWS_AROUND_ALWAYS: Int = 32
    public const val BLK_VIEW_SHOWS_CONTROL: Int = 64
    public const val BLK_VIEW_HIDES_PROBLEMS: Int = 128
    public const val BLK_VIEW_HIDES_FONTS: Int = 256
    public const val BLK_VIEW_IS_FOR_LONG_LINES: Int = 512
    public const val BLK_VIEW_KEEPS_BREAKS: Int = 1024
    public const val BLK_DIRECTION_FROM_LEFT: Int = 0
    public const val BLK_DIRECTION_FROM_RIGHT: Int = 1
    public const val BLK_DIRECTION_BY_TEXT: Int = 2
    public const val BLK_FOLLOWERS_MAX: Int = 32
    public const val BLK_BRACKETS_SHOW_NEVER: Int = 0
    public const val BLK_BRACKETS_SHOW_NEAR: Int = 1
    public const val BLK_BRACKETS_SHOW_ALWAYS: Int = 2
    public const val BLK_GUIDES_INDENTS: Int = 1
    public const val BLK_GUIDES_PAIRS: Int = 2
    public const val BLK_GUIDES_PAIR_ACTIVE: Int = 4
    public const val BLK_GUIDES_ACROSS: Int = 8
    public const val BLK_GUIDES_ACROSS_ACTIVE: Int = 16
    public const val BLK_GUIDES_LIGHT_PAIR: Int = 32
    public const val BLK_GUIDES_LIGHT_INDENT: Int = 64
    public const val BLK_GUIDES_LIGHT_BOTH: Int = 128
    public const val BLK_GUIDES_BY_KIND: Int = 256
    public const val BLK_GUIDE_INDENT: Int = 0
    public const val BLK_GUIDE_PAIR: Int = 1
    public const val BLK_GUIDE_TOP: Int = 2
    public const val BLK_GUIDE_BOTTOM: Int = 3
    public const val BLK_FONT_NORMAL: Int = 0
    public const val BLK_FONT_BOLD: Int = 1
    public const val BLK_FONT_ITALIC: Int = 2
    public const val BLK_FONT_BOLD_ITALIC: Int = 3
    public const val BLK_REVEAL_NEAREST: Int = 0
    public const val BLK_REVEAL_CENTER: Int = 1
    public const val BLK_REVEAL_CENTER_OUTSIDE: Int = 2
    public const val BLK_REVEAL_TOP: Int = 3
    public const val BLK_REVEAL_BOTTOM: Int = 4
    public const val BLK_REVEAL_NEAR_TOP: Int = 5
    public const val BLK_REVEAL_NEAR_TOP_OUTSIDE: Int = 6
    public const val BLK_REVEAL_IS_MINIMAL: Int = 1
    public const val BLK_REVEAL_IS_MOUSE: Int = 2
    public const val BLK_REVEAL_IS_VERTICAL: Int = 4
    public const val BLK_STOPS_BOTH: Int = 0
    public const val BLK_STOPS_RIGHT: Int = 1
    public const val BLK_STOPS_LEFT: Int = 2
    public const val BLK_STOPS_NONE: Int = 3
    public const val BLK_ROW_PARTS: Int = 65536
    public const val BLK_ZONE_IN_ROWS: Int = 1
    public const val BLK_ZONE_IS_FIRST: Int = 2
    public const val BLK_ZONE_IN_HIDDEN: Int = 4
    public const val BLK_ZONE_AT_LEFT: Int = 8
    public const val BLK_BOX_IS_FROM_RIGHT: Int = 1
    public const val BLK_BOX_LINE_FROM_RIGHT: Int = 2
    public const val BLK_FRAME_ROW_IS_LAST: Int = 1
    public const val BLK_FRAME_ROW_IS_CUT: Int = 2
    public const val BLK_FRAME_ROW_IS_LATE: Int = 4
    public const val BLK_FRAME_ROW_MOVES_LETTERS: Int = 8
    public const val BLK_FRAME_ROW_IS_FINAL: Int = 16
    public const val BLK_FRAME_ROW_IS_ORDERED: Int = 32
    public const val BLK_FRAME_ROW_FROM_RIGHT: Int = 64
    public const val BLK_PIECE_BLANKS: Int = 1
    public const val BLK_PIECE_CONTROL: Int = 2
    public const val BLK_PIECE_BEFORE: Int = 4
    public const val BLK_PIECE_AFTER: Int = 8
    public const val BLK_PIECE_WIDTH: Int = 16
    public const val BLK_PIECE_NO_TYPE: Int = -1
    public const val BLK_ROW_STARTS: Int = 1
    public const val BLK_ROW_ENDS: Int = 2
    public const val BLK_ROW_IS_HIDDEN: Int = 4
    public const val BLK_FINDING_REGEX: Int = 1
    public const val BLK_FINDING_WHOLE_WORD: Int = 2
    public const val BLK_FINDING_MATCHING_CASE: Int = 4
    public const val BLK_FINDING_KEEPING_CASE: Int = 8
    public const val BLK_FINDING_LOOPING: Int = 16
    public const val BLK_FINDING_MOVING: Int = 32
    public const val BLK_FINDING_TRIMMED: Int = 64
    public const val BLK_SEED_MULTIPLE: Int = 1
    public const val BLK_SEED_ONLY_TAKEN: Int = 2
    public const val BLK_SEED_REGEX: Int = 4
    public const val BLK_FINDING_SEARCH: Int = 0
    public const val BLK_FINDING_NEXT: Int = 1
    public const val BLK_FINDING_PREVIOUS: Int = 2
    public const val BLK_FINDING_GO: Int = 3
    public const val BLK_FINDING_REPLACE: Int = 4
    public const val BLK_FINDING_REPLACE_ALL: Int = 5
    public const val BLK_FINDING_SELECT_ALL: Int = 6
    public const val BLK_FINDING_IS_CUT: Int = 1
    public const val BLK_FINDING_CAN_GO_NEXT: Int = 2
    public const val BLK_FINDING_CAN_GO_BACK: Int = 4
    public const val BLK_FINDING_HAS_SCOPES: Int = 8
    public const val BLK_FINDING_IS_BUSY: Int = 16
    public const val BLK_PATTERN_GOOD: Int = 0
    public const val BLK_PATTERN_WRONG: Int = 1
    public const val BLK_PATTERN_UNKNOWN: Int = 2
    public const val BLK_PATTERN_TOO_LARGE: Int = 3
    public const val BLK_FOLDS_OFF: Int = 1
    public const val BLK_FOLDS_HAS_RANGES: Int = 2
    public const val BLK_FOLDS_FOLDS_IMPORTS: Int = 4
    public const val BLK_FOLDS_OPENS_AFTER_END: Int = 8
    public const val BLK_FOLDS_DONE: Int = 0
    public const val BLK_FOLDS_MORE: Int = 1
    public const val BLK_FOLDS_NEEDS_RANGES: Int = 2
    public const val BLK_FOLD_PLAIN: Int = 0
    public const val BLK_FOLD_COMMENT: Int = 1
    public const val BLK_FOLD_IMPORTS: Int = 2
    public const val BLK_FOLD_REGION: Int = 3
    public const val BLK_FOLD_OWN: Int = 4
    public const val BLK_FOLDS_ALL_LEVELS: Int = -1
    public const val BLK_FOLDS_DO_FOLD: Int = 0
    public const val BLK_FOLDS_DO_UNFOLD: Int = 1
    public const val BLK_FOLDS_DO_FOLD_UP: Int = 2
    public const val BLK_FOLDS_DO_UNFOLD_UP: Int = 3
    public const val BLK_FOLDS_DO_TOGGLE: Int = 4
    public const val BLK_FOLDS_DO_FOLD_LEVEL: Int = 5
    public const val BLK_FOLDS_DO_FOLD_ALL: Int = 6
    public const val BLK_FOLDS_DO_UNFOLD_ALL: Int = 7
    public const val BLK_FOLDS_DO_FOLD_REST: Int = 8
    public const val BLK_FOLDS_DO_UNFOLD_REST: Int = 9
    public const val BLK_FOLDS_DO_FOLD_COMMENTS: Int = 10
    public const val BLK_FOLDS_DO_FOLD_REGIONS: Int = 11
    public const val BLK_FOLDS_DO_UNFOLD_REGIONS: Int = 12
    public const val BLK_FOLDS_DO_TOGGLE_IMPORTS: Int = 13
    public const val BLK_FOLDS_DO_MAKE: Int = 14
    public const val BLK_FOLDS_DO_REMOVE_MADE: Int = 15
    public const val BLK_FOLDS_DO_GO_PARENT: Int = 16
    public const val BLK_FOLDS_DO_GO_PREVIOUS: Int = 17
    public const val BLK_FOLDS_DO_GO_NEXT: Int = 18
    public const val BLK_FOLDS_PRESS_ICON: Int = 0
    public const val BLK_FOLDS_PRESS_END: Int = 1
    public const val BLK_FOLDS_PRESS_AFTER: Int = 2
    public const val BLK_FOLD_FOUND: Int = 0
    public const val BLK_FOLD_MADE: Int = 1
    public const val BLK_FOLD_RECOVERED: Int = 2
    public const val BLK_PICKS_FIRST: Int = 0
    public const val BLK_PICKS_RECENT: Int = 1
    public const val BLK_PICKS_RECENT_BY_PREFIX: Int = 2
    public const val BLK_COMPLETION_NONE: Int = -1
    public const val BLK_COMPLETION_SOURCES_MAX: Int = 63
    public const val BLK_COMPLETION_CHOICES: Int = -1
    public const val BLK_COMPLETION_BLOCKS_MAX: Int = 64
    public const val BLK_COMPLETION_DEPRECATED: Int = 1
    public const val BLK_COMPLETION_LETTERS: Int = 2
    public const val BLK_COMPLETION_COMMITS: Int = 4
    public const val BLK_COMPLETION_REPLACE: Int = 8
    public const val BLK_COMPLETION_GRACEFUL: Int = 16
    public const val BLK_COMPLETION_WEAK: Int = 32
    public const val BLK_COMPLETION_REOPEN: Int = 64
    public const val BLK_COMPLETION_QUIET_IN_SNIPPETS: Int = 128
    public const val BLK_COMPLETION_LOCALITY: Int = 256
    public const val BLK_QUICK_OFF: Int = 0
    public const val BLK_QUICK_ON: Int = 1
    public const val BLK_QUICK_INLINE: Int = 2
    public const val BLK_QUICK_WITHOUT_GHOST: Int = 3
    public const val BLK_SNIPPETS_INLINE: Int = 0
    public const val BLK_SNIPPETS_TOP: Int = 1
    public const val BLK_SNIPPETS_BOTTOM: Int = 2
    public const val BLK_SNIPPETS_NONE: Int = 3
    public const val BLK_FOCUS_ALWAYS: Int = 0
    public const val BLK_FOCUS_NEVER: Int = 1
    public const val BLK_FOCUS_LETTER: Int = 2
    public const val BLK_FOCUS_QUICK: Int = 3
    public const val BLK_ENTER_OFF: Int = 0
    public const val BLK_ENTER_ON: Int = 1
    public const val BLK_ENTER_SMART: Int = 2
    public const val BLK_COMPLETION_HIDDEN: Int = 0
    public const val BLK_COMPLETION_EMPTY: Int = 1
    public const val BLK_COMPLETION_OPEN: Int = 2
    public const val BLK_COMPLETION_FROZEN: Int = 3
    public const val BLK_COMPLETION_INVOKED: Int = 0
    public const val BLK_COMPLETION_LETTER: Int = 1
    public const val BLK_COMPLETION_INCOMPLETE: Int = 2
    public const val BLK_COMPLETION_ACCEPT: Int = 1
    public const val BLK_COMPLETION_FALL_BACK: Int = 2
    public const val BLK_PROPOSAL_METHOD: Int = 0
    public const val BLK_PROPOSAL_FUNCTION: Int = 1
    public const val BLK_PROPOSAL_CONSTRUCTOR: Int = 2
    public const val BLK_PROPOSAL_FIELD: Int = 3
    public const val BLK_PROPOSAL_VARIABLE: Int = 4
    public const val BLK_PROPOSAL_CLASS: Int = 5
    public const val BLK_PROPOSAL_STRUCT: Int = 6
    public const val BLK_PROPOSAL_INTERFACE: Int = 7
    public const val BLK_PROPOSAL_MODULE: Int = 8
    public const val BLK_PROPOSAL_PROPERTY: Int = 9
    public const val BLK_PROPOSAL_EVENT: Int = 10
    public const val BLK_PROPOSAL_OPERATOR: Int = 11
    public const val BLK_PROPOSAL_UNIT: Int = 12
    public const val BLK_PROPOSAL_VALUE: Int = 13
    public const val BLK_PROPOSAL_CONSTANT: Int = 14
    public const val BLK_PROPOSAL_ENUM: Int = 15
    public const val BLK_PROPOSAL_ENUM_MEMBER: Int = 16
    public const val BLK_PROPOSAL_KEYWORD: Int = 17
    public const val BLK_PROPOSAL_TEXT: Int = 18
    public const val BLK_PROPOSAL_COLOR: Int = 19
    public const val BLK_PROPOSAL_FILE: Int = 20
    public const val BLK_PROPOSAL_REFERENCE: Int = 21
    public const val BLK_PROPOSAL_CUSTOM_COLOR: Int = 22
    public const val BLK_PROPOSAL_FOLDER: Int = 23
    public const val BLK_PROPOSAL_TYPE_PARAMETER: Int = 24
    public const val BLK_PROPOSAL_USER: Int = 25
    public const val BLK_PROPOSAL_ISSUE: Int = 26
    public const val BLK_PROPOSAL_TOOL: Int = 27
    public const val BLK_PROPOSAL_SNIPPET: Int = 28
    public const val BLK_PROPOSAL_KINDS: Int = 29
    public const val BLK_PROPOSAL_RANGE: Int = 1
    public const val BLK_PROPOSAL_TEMPLATE: Int = 2
    public const val BLK_PROPOSAL_KEEPS_BLANKS: Int = 4
    public const val BLK_PROPOSAL_PRESELECTED: Int = 8
    public const val BLK_PROPOSAL_IS_DEPRECATED: Int = 16
    public const val BLK_PROPOSAL_EDITS: Int = 32
    public const val BLK_COMPLETION_NEXT: Int = 0
    public const val BLK_COMPLETION_PREVIOUS: Int = 1
    public const val BLK_COMPLETION_FIRST: Int = 2
    public const val BLK_COMPLETION_LAST: Int = 3
    public const val BLK_ACCEPT_OTHER_MODE: Int = 1
    public const val BLK_ACCEPT_WITH_OTHERS: Int = 2
    public const val BLK_ACCEPT_COMMIT: Int = 4
    public const val BLK_ACCEPT_BEST: Int = 8
    public const val BLK_ACCEPT_INSTEAD: Int = 16
    public const val BLK_ACCEPT_ASKS: Int = 32
    public const val BLK_ACCEPT_LATE: Int = 64
    public const val BLK_HINT_ROOM_ANY: Int = -1
    public const val BLK_HINT_LABEL_HIDDEN: Int = 0
    public const val BLK_HINT_LABEL_WHOLE: Int = 1
    public const val BLK_HINT_LABEL_CUT: Int = 2
    public const val BLK_FORMATTING_ON_TYPE: Int = 1
    public const val BLK_FORMATTING_ON_PASTE: Int = 2
    public const val BLK_FORMATTING_TYPED: Int = 1
    public const val BLK_FORMATTING_PASTED: Int = 2
    public const val BLK_FORMATTING_ASKED: Int = 3
    public const val BLK_SIGNATURES_AUTOMATIC: Int = 1
    public const val BLK_SIGNATURES_CYCLE: Int = 2
    public const val BLK_SIGNATURES_INVOKED: Int = 1
    public const val BLK_SIGNATURES_LETTER: Int = 2
    public const val BLK_SIGNATURES_CHANGE: Int = 3
    public const val BLK_SUGGESTIONS_PREFIX: Int = 0
    public const val BLK_SUGGESTIONS_SUBWORD: Int = 1
    public const val BLK_SUGGESTIONS_SUBWORD_SMART: Int = 2
    public const val BLK_SUGGESTIONS_KEEP: Int = 1
    public const val BLK_SUGGESTIONS_ALL: Int = 0
    public const val BLK_SUGGESTIONS_WORD: Int = 1
    public const val BLK_SUGGESTIONS_LINE: Int = 2
    public const val BLK_OFFER_PLACE: Int = 1
    public const val BLK_OFFER_LABEL: Int = 2
    public const val BLK_OFFER_RENAME: Int = 4
    public const val BLK_OFFER_ASKED: Int = 8
    public const val BLK_WAY_HIDDEN: Int = 0
    public const val BLK_WAY_INSERTION: Int = 1
    public const val BLK_WAY_ROWS: Int = 2
    public const val BLK_WAY_DELETION: Int = 3
    public const val BLK_WAY_WORDS: Int = 4
    public const val BLK_WAY_LINES: Int = 5
    public const val BLK_WAY_BESIDE: Int = 6
    public const val BLK_WAY_MARK: Int = 7
    public const val BLK_WAY_PLACE: Int = 8
    public const val BLK_WAY_LABEL: Int = 9
    public const val BLK_BOX_OLD: Int = 0
    public const val BLK_BOX_OLD_LETTERS: Int = 1
    public const val BLK_BOX_NEW: Int = 2
    public const val BLK_BOX_NEW_LETTERS: Int = 3
    public const val BLK_BOX_TEXT: Int = 4
    public const val BLK_BOX_TEXT_OLD: Int = 5
    public const val BLK_BOX_COVER: Int = 6
    public const val BLK_BOX_ARROW: Int = 7
    public const val BLK_BOX_MARK: Int = 8
    public const val BLK_BOX_PLACE: Int = 9
    public const val BLK_BOX_FAR: Int = 10
    public const val BLK_BOX_TEXT_FROM_RIGHT: Int = 11
    public const val BLK_BOX_TEXT_OLD_FROM_RIGHT: Int = 12
    public const val BLK_BOX_ARROW_FROM_RIGHT: Int = 13
    public const val BLK_SHOW_KEEPS_ROWS: Int = 1
    public const val BLK_SHOW_KEEPS_LETTERS: Int = 2
    public const val BLK_SHOW_NOT_BESIDE: Int = 4
    public const val BLK_SHOW_MARKS: Int = 8
    public const val BLK_SHOW_NOT_FAR: Int = 16
    public const val BLK_SIDE_SEEN: Int = 0
    public const val BLK_SIDE_ABOVE: Int = 1
    public const val BLK_SIDE_BELOW: Int = 2
    public const val BLK_KEY_NONE: Int = 0
    public const val BLK_KEY_JUMP: Int = 1
    public const val BLK_KEY_ACCEPT: Int = 2
    public const val BLK_END_IGNORED: Int = 0
    public const val BLK_END_ACCEPTED: Int = 1
    public const val BLK_END_REJECTED: Int = 2
    public const val BLK_ECHO_TEXT: Int = 0
    public const val BLK_ECHO_READ: Int = 1
    public const val BLK_ECHO_WRITE: Int = 2
    public const val BLK_ECHO_KINDS: Int = 3
    public const val BLK_ECHOES_SEVERAL_LINES: Int = 1
    public const val BLK_DIFF_IGNORES_BLANKS: Int = 1
    public const val BLK_DIFF_WORD_PARTS: Int = 2
    public const val BLK_DIFF_MOVES: Int = 4
    public const val BLK_SMALLER_PRETTY: Int = 1
    public const val BLK_PROBLEMS_BY_PLACE: Int = 0
    public const val BLK_PROBLEMS_BY_SEVERITY: Int = 1
    public const val BLK_ACTION_SOLVES: Int = 1
    public const val BLK_ACTION_PREFERRED: Int = 2
    public const val BLK_ACTION_DISABLED: Int = 4
    public const val BLK_ACTION_OF_AI: Int = 8
    public const val BLK_ACTION_FLAGS: Int = 15
    public const val BLK_ACTIONS_OF_SOURCE: Int = 1
    public const val BLK_ACTIONS_PREFERRED: Int = 2
    public const val BLK_HEADINGS_REGIONS: Int = 1
    public const val BLK_HEADINGS_MARKS: Int = 2
    public const val BLK_SCAN_ADDRESSES: Int = 0
    public const val BLK_SCAN_TINTS: Int = 1
    public const val BLK_SCAN_LOOKALIKES: Int = 2
    public const val BLK_LOOKALIKE_FOREIGN: Int = 1
    public const val BLK_LOOKALIKE_INVISIBLE: Int = 2
    public const val BLK_LOOKALIKE_AMBIGUOUS: Int = 4
    public const val BLK_LOOKALIKE_ALLOWED_MAX: Int = 256
    public const val BLK_TINT_RGB: Int = 0
    public const val BLK_TINT_HSL: Int = 1
    public const val BLK_TINT_HEX: Int = 2
    public const val BLK_TINT_TEXT_MAX: Int = 32
    public const val BLK_GROW_LINES: Int = 1
    public const val BLK_GROW_SUBWORDS: Int = 2
    public const val BLK_STICKY_MAX: Int = 20
    public const val BLK_PATTERN_IGNORES_CASE: Int = 1
    public const val BLK_PATTERN_UNICODE: Int = 2
    public const val BLK_PATTERN_LINES: Int = 4
    public const val BLK_PATTERN_DOT_ALL: Int = 8
    public const val BLK_PATTERN_WHOLE_LETTERS: Int = 32
    public const val BLK_PATTERN_WORDS: Int = 64
    public const val BLK_PATTERN_LOOK_LIMITS: Int = 128
    public const val BLK_PATTERN_GROUPS_MAX: Int = 24
    public const val BLK_LARGE_WAITS: Int = -100
    public const val BLK_LARGE_CHANGED: Int = -101
    public const val BLK_LARGE_NOT_UTF8: Int = -102
    public const val BLK_LARGE_NOT_COUNTED: Int = -103
    public const val BLK_LARGE_CONTINUES: Int = 1
    public const val BLK_LARGE_IS_REPLACED: Int = 1
    public const val BLK_LARGE_FIND_IGNORES_CASE: Int = 1
    public const val BLK_LARGE_FIND_BACK: Int = 2
    public const val BLK_LSP_GIVES_NAMED: Int = 1
    public const val BLK_LSP_MORE: Int = 0
    public const val BLK_LSP_READY: Int = 1
    public const val BLK_LSP_ANSWERED: Int = 2
    public const val BLK_LSP_FAILED: Int = 3
    public const val BLK_LSP_ASKED: Int = 4
    public const val BLK_LSP_TOLD: Int = 5
    public const val BLK_LSP_SKIPPED: Int = 6
    public const val BLK_LSP_STOPPED: Int = 7
    public const val BLK_LSP_LOST: Int = 8
    public const val BLK_LSP_CODE_LOST: Int = -1
    public const val BLK_LSP_CODE_TOO_LONG: Int = -2
    public const val BLK_LSP_CODE_BROKEN: Int = -3
    public const val BLK_LSP_CODE_NO_METHOD: Int = -32601
    public const val BLK_LSP_CODE_INTERNAL: Int = -32603
    public const val BLK_LSP_CODE_CONTENT_CHANGED: Int = -32801
    public const val BLK_LSP_CODE_CANCELLED: Int = -32800
    public const val BLK_LSP_CODE_FAILED: Int = -32803
    public const val BLK_LSP_NONE: Int = -1
    public const val BLK_LSP_ASKS_PROBLEMS: Int = 1
    public const val BLK_LSP_CELL_TEXT: Int = 1
    public const val BLK_LSP_CELL_CODE: Int = 2
    public const val BLK_LSP_KIND_NULL: Int = 0
    public const val BLK_LSP_KIND_FALSE: Int = 1
    public const val BLK_LSP_KIND_TRUE: Int = 2
    public const val BLK_LSP_KIND_NUMBER: Int = 3
    public const val BLK_LSP_KIND_TEXT: Int = 4
    public const val BLK_LSP_KIND_LIST: Int = 5
    public const val BLK_LSP_KIND_OBJECT: Int = 6
    public const val BLK_LSP_FILE_EDITED: Int = 0
    public const val BLK_LSP_FILE_CREATED: Int = 1
    public const val BLK_LSP_FILE_RENAMED: Int = 2
    public const val BLK_LSP_FILE_DELETED: Int = 3
    public const val BLK_LSP_FILE_OVERWRITES: Int = 1
    public const val BLK_LSP_FILE_MAY_BE_THERE: Int = 2
    public const val BLK_LSP_FILE_WITH_ALL: Int = 4
    public const val BLK_LSP_CANCEL_REQUEST: Int = 0
    public const val BLK_LSP_LOG_TRACE: Int = 1
    public const val BLK_LSP_PROGRESS: Int = 2
    public const val BLK_LSP_SET_TRACE: Int = 3
    public const val BLK_LSP_CALL_HIERARCHY_INCOMING_CALLS: Int = 4
    public const val BLK_LSP_CALL_HIERARCHY_OUTGOING_CALLS: Int = 5
    public const val BLK_LSP_CLIENT_REGISTER_CAPABILITY: Int = 6
    public const val BLK_LSP_CLIENT_UNREGISTER_CAPABILITY: Int = 7
    public const val BLK_LSP_CODE_ACTION_RESOLVE: Int = 8
    public const val BLK_LSP_CODE_LENS_RESOLVE: Int = 9
    public const val BLK_LSP_COMPLETION_ITEM_RESOLVE: Int = 10
    public const val BLK_LSP_DOCUMENT_LINK_RESOLVE: Int = 11
    public const val BLK_LSP_EXIT: Int = 12
    public const val BLK_LSP_INITIALIZE: Int = 13
    public const val BLK_LSP_INITIALIZED: Int = 14
    public const val BLK_LSP_INLAY_HINT_RESOLVE: Int = 15
    public const val BLK_LSP_NOTEBOOK_DOCUMENT_DID_CHANGE: Int = 16
    public const val BLK_LSP_NOTEBOOK_DOCUMENT_DID_CLOSE: Int = 17
    public const val BLK_LSP_NOTEBOOK_DOCUMENT_DID_OPEN: Int = 18
    public const val BLK_LSP_NOTEBOOK_DOCUMENT_DID_SAVE: Int = 19
    public const val BLK_LSP_SHUTDOWN: Int = 20
    public const val BLK_LSP_TELEMETRY_EVENT: Int = 21
    public const val BLK_LSP_TEXT_DOCUMENT_CODE_ACTION: Int = 22
    public const val BLK_LSP_TEXT_DOCUMENT_CODE_LENS: Int = 23
    public const val BLK_LSP_TEXT_DOCUMENT_COLOR_PRESENTATION: Int = 24
    public const val BLK_LSP_TEXT_DOCUMENT_COMPLETION: Int = 25
    public const val BLK_LSP_TEXT_DOCUMENT_DECLARATION: Int = 26
    public const val BLK_LSP_TEXT_DOCUMENT_DEFINITION: Int = 27
    public const val BLK_LSP_TEXT_DOCUMENT_DIAGNOSTIC: Int = 28
    public const val BLK_LSP_TEXT_DOCUMENT_DID_CHANGE: Int = 29
    public const val BLK_LSP_TEXT_DOCUMENT_DID_CLOSE: Int = 30
    public const val BLK_LSP_TEXT_DOCUMENT_DID_OPEN: Int = 31
    public const val BLK_LSP_TEXT_DOCUMENT_DID_SAVE: Int = 32
    public const val BLK_LSP_TEXT_DOCUMENT_DOCUMENT_COLOR: Int = 33
    public const val BLK_LSP_TEXT_DOCUMENT_DOCUMENT_HIGHLIGHT: Int = 34
    public const val BLK_LSP_TEXT_DOCUMENT_DOCUMENT_LINK: Int = 35
    public const val BLK_LSP_TEXT_DOCUMENT_DOCUMENT_SYMBOL: Int = 36
    public const val BLK_LSP_TEXT_DOCUMENT_FOLDING_RANGE: Int = 37
    public const val BLK_LSP_TEXT_DOCUMENT_FORMATTING: Int = 38
    public const val BLK_LSP_TEXT_DOCUMENT_HOVER: Int = 39
    public const val BLK_LSP_TEXT_DOCUMENT_IMPLEMENTATION: Int = 40
    public const val BLK_LSP_TEXT_DOCUMENT_INLAY_HINT: Int = 41
    public const val BLK_LSP_TEXT_DOCUMENT_INLINE_COMPLETION: Int = 42
    public const val BLK_LSP_TEXT_DOCUMENT_INLINE_VALUE: Int = 43
    public const val BLK_LSP_TEXT_DOCUMENT_LINKED_EDITING_RANGE: Int = 44
    public const val BLK_LSP_TEXT_DOCUMENT_MONIKER: Int = 45
    public const val BLK_LSP_TEXT_DOCUMENT_ON_TYPE_FORMATTING: Int = 46
    public const val BLK_LSP_TEXT_DOCUMENT_PREPARE_CALL_HIERARCHY: Int = 47
    public const val BLK_LSP_TEXT_DOCUMENT_PREPARE_RENAME: Int = 48
    public const val BLK_LSP_TEXT_DOCUMENT_PREPARE_TYPE_HIERARCHY: Int = 49
    public const val BLK_LSP_TEXT_DOCUMENT_PUBLISH_DIAGNOSTICS: Int = 50
    public const val BLK_LSP_TEXT_DOCUMENT_RANGE_FORMATTING: Int = 51
    public const val BLK_LSP_TEXT_DOCUMENT_RANGES_FORMATTING: Int = 52
    public const val BLK_LSP_TEXT_DOCUMENT_REFERENCES: Int = 53
    public const val BLK_LSP_TEXT_DOCUMENT_RENAME: Int = 54
    public const val BLK_LSP_TEXT_DOCUMENT_SELECTION_RANGE: Int = 55
    public const val BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL: Int = 56
    public const val BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL_DELTA: Int = 57
    public const val BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_RANGE: Int = 58
    public const val BLK_LSP_TEXT_DOCUMENT_SIGNATURE_HELP: Int = 59
    public const val BLK_LSP_TEXT_DOCUMENT_TYPE_DEFINITION: Int = 60
    public const val BLK_LSP_TEXT_DOCUMENT_WILL_SAVE: Int = 61
    public const val BLK_LSP_TEXT_DOCUMENT_WILL_SAVE_WAIT_UNTIL: Int = 62
    public const val BLK_LSP_TYPE_HIERARCHY_SUBTYPES: Int = 63
    public const val BLK_LSP_TYPE_HIERARCHY_SUPERTYPES: Int = 64
    public const val BLK_LSP_WINDOW_LOG_MESSAGE: Int = 65
    public const val BLK_LSP_WINDOW_SHOW_DOCUMENT: Int = 66
    public const val BLK_LSP_WINDOW_SHOW_MESSAGE: Int = 67
    public const val BLK_LSP_WINDOW_SHOW_MESSAGE_REQUEST: Int = 68
    public const val BLK_LSP_WINDOW_WORK_DONE_PROGRESS_CANCEL: Int = 69
    public const val BLK_LSP_WINDOW_WORK_DONE_PROGRESS_CREATE: Int = 70
    public const val BLK_LSP_WORKSPACE_APPLY_EDIT: Int = 71
    public const val BLK_LSP_WORKSPACE_CODE_LENS_REFRESH: Int = 72
    public const val BLK_LSP_WORKSPACE_CONFIGURATION: Int = 73
    public const val BLK_LSP_WORKSPACE_DIAGNOSTIC: Int = 74
    public const val BLK_LSP_WORKSPACE_DIAGNOSTIC_REFRESH: Int = 75
    public const val BLK_LSP_WORKSPACE_DID_CHANGE_CONFIGURATION: Int = 76
    public const val BLK_LSP_WORKSPACE_DID_CHANGE_WATCHED_FILES: Int = 77
    public const val BLK_LSP_WORKSPACE_DID_CHANGE_WORKSPACE_FOLDERS: Int = 78
    public const val BLK_LSP_WORKSPACE_DID_CREATE_FILES: Int = 79
    public const val BLK_LSP_WORKSPACE_DID_DELETE_FILES: Int = 80
    public const val BLK_LSP_WORKSPACE_DID_RENAME_FILES: Int = 81
    public const val BLK_LSP_WORKSPACE_EXECUTE_COMMAND: Int = 82
    public const val BLK_LSP_WORKSPACE_FOLDING_RANGE_REFRESH: Int = 83
    public const val BLK_LSP_WORKSPACE_INLAY_HINT_REFRESH: Int = 84
    public const val BLK_LSP_WORKSPACE_INLINE_VALUE_REFRESH: Int = 85
    public const val BLK_LSP_WORKSPACE_SEMANTIC_TOKENS_REFRESH: Int = 86
    public const val BLK_LSP_WORKSPACE_SYMBOL: Int = 87
    public const val BLK_LSP_WORKSPACE_TEXT_DOCUMENT_CONTENT: Int = 88
    public const val BLK_LSP_WORKSPACE_TEXT_DOCUMENT_CONTENT_REFRESH: Int = 89
    public const val BLK_LSP_WORKSPACE_WILL_CREATE_FILES: Int = 90
    public const val BLK_LSP_WORKSPACE_WILL_DELETE_FILES: Int = 91
    public const val BLK_LSP_WORKSPACE_WILL_RENAME_FILES: Int = 92
    public const val BLK_LSP_WORKSPACE_WORKSPACE_FOLDERS: Int = 93
    public const val BLK_LSP_WORKSPACE_SYMBOL_RESOLVE: Int = 94
    public const val BLK_TOGETHER_STARTS: Int = 1
    public const val BLK_TOGETHER_FULL_NONE: Int = 0
    public const val BLK_TOGETHER_FULL_RUNS: Int = 1
    public const val BLK_TOGETHER_FULL_EDITS: Int = 2
    public const val BLK_TOGETHER_FULL_KEPT: Int = 3
    public const val BLK_TOGETHER_FULL_PEOPLE: Int = 4
    public const val BLK_TOGETHER_FULL_INBOX: Int = 5
    public const val BLK_TOGETHER_FULL_MESSAGES: Int = 6
    public const val BLK_TOGETHER_FULL_WRITES: Int = 7
    public const val BLK_TOGETHER_FULL_DOCUMENT: Int = 8
    public const val BLK_TOGETHER_FULL_COUNT: Int = 9
    public const val BLK_TOGETHER_FULL_PRESENT: Int = 10
    public const val BLK_TOGETHER_MESSAGE_BYTES_MIN: Int = 1024
    public const val BLK_TOGETHER_MESSAGE_WRONG: Int = 0
    public const val BLK_TOGETHER_MESSAGE_EDITS: Int = 1
    public const val BLK_TOGETHER_MESSAGE_SEEN: Int = 2
    public const val BLK_TOGETHER_MESSAGE_CURSORS: Int = 3
    public const val BLK_TOGETHER_MESSAGE_SAVING: Int = 4
    public const val BLK_TOGETHER_NAME_BYTES_MAX: Int = 64
    public const val BLK_VIM_CLOSES_PAIRS: Int = 1
    public const val BLK_VIM_FINDS_LINES: Int = 2
    public const val BLK_VIM_TAG_FIRST: Int = Int.MIN_VALUE
    public const val BLK_VIM_KEY_ESCAPE: Int = 1114112
    public const val BLK_VIM_KEY_ENTER: Int = 1114113
    public const val BLK_VIM_KEY_TAB: Int = 1114114
    public const val BLK_VIM_KEY_BACKSPACE: Int = 1114115
    public const val BLK_VIM_KEY_DELETE: Int = 1114116
    public const val BLK_VIM_KEY_INSERT: Int = 1114117
    public const val BLK_VIM_KEY_HOME: Int = 1114118
    public const val BLK_VIM_KEY_END: Int = 1114119
    public const val BLK_VIM_KEY_PAGE_UP: Int = 1114120
    public const val BLK_VIM_KEY_PAGE_DOWN: Int = 1114121
    public const val BLK_VIM_KEY_LEFT: Int = 1114122
    public const val BLK_VIM_KEY_RIGHT: Int = 1114123
    public const val BLK_VIM_KEY_UP: Int = 1114124
    public const val BLK_VIM_KEY_DOWN: Int = 1114125
    public const val BLK_VIM_KEY_F1: Int = 1114126
    public const val BLK_VIM_SHIFT: Int = 2097152
    public const val BLK_VIM_CONTROL: Int = 4194304
    public const val BLK_VIM_ALT: Int = 8388608
    public const val BLK_VIM_SUPER: Int = 16777216
    public const val BLK_VIM_KEYS_MAP: Int = 1
    public const val BLK_VIM_KEYS_FIRST: Int = 2
    public const val BLK_VIM_NORMAL: Int = 0
    public const val BLK_VIM_INSERT: Int = 1
    public const val BLK_VIM_REPLACE: Int = 2
    public const val BLK_VIM_VISUAL: Int = 3
    public const val BLK_VIM_VISUAL_LINE: Int = 4
    public const val BLK_VIM_VISUAL_BLOCK: Int = 5
    public const val BLK_VIM_COMMAND_LINE: Int = 6
    public const val BLK_VIM_CURSOR_BLOCK: Int = 0
    public const val BLK_VIM_CURSOR_BAR: Int = 1
    public const val BLK_VIM_CURSOR_UNDER: Int = 2
    public const val BLK_VIM_CURSOR_HALF: Int = 3
    public const val BLK_VIM_CURSOR_HIDDEN: Int = 4
    public const val BLK_VIM_STATE_OPERATOR: Int = 1
    public const val BLK_VIM_STATE_WAITING: Int = 2
    public const val BLK_VIM_STATE_MATCHES: Int = 4
    public const val BLK_VIM_STATE_ONE_COMMAND: Int = 8
    public const val BLK_VIM_STATE_FINDING: Int = 16
    public const val BLK_VIM_STATE_ALMOST_FULL: Int = 32
    public const val BLK_VIM_SAYS: Int = 0
    public const val BLK_VIM_WARNS: Int = 1
    public const val BLK_VIM_FAILS: Int = 2
    public const val BLK_VIM_EVENT_MODE: Int = 1
    public const val BLK_VIM_EVENT_STATE: Int = 2
    public const val BLK_VIM_EVENT_MESSAGE: Int = 3
    public const val BLK_VIM_EVENT_BELL: Int = 4
    public const val BLK_VIM_EVENT_SEARCH: Int = 5
    public const val BLK_VIM_EVENT_YANK: Int = 6
    public const val BLK_VIM_EVENT_OPTION: Int = 7
    public const val BLK_VIM_EVENT_FIND: Int = 8
    public const val BLK_VIM_EVENT_REQUEST: Int = 9
    public const val BLK_VIM_REQUEST_CLIPBOARD_READ: Int = 1
    public const val BLK_VIM_REQUEST_CLIPBOARD_WRITE: Int = 2
    public const val BLK_VIM_REQUEST_ACTION: Int = 3
    public const val BLK_VIM_REQUEST_COMMAND: Int = 4
    public const val BLK_VIM_REQUEST_ROOM: Int = 5
    public const val BLK_VIM_EVENT_WAITS: Int = 1
    public const val BLK_VIM_EVENT_BANG: Int = 2
    public const val BLK_VIM_EVENT_HAS_RANGE: Int = 4
    public const val BLK_VIM_EVENT_HAS_COUNT: Int = 8
    public const val BLK_VIM_EVENT_HAS_COLUMN: Int = 16
    public const val BLK_VIM_EVENT_OF_KEYS: Int = 32
    public const val BLK_VIM_CHARS: Int = 0
    public const val BLK_VIM_LINES: Int = 1
    public const val BLK_VIM_BLOCK: Int = 2
    public const val BLK_VIM_MAP_NORMAL: Int = 1
    public const val BLK_VIM_MAP_VISUAL: Int = 2
    public const val BLK_VIM_MAP_OPERATOR: Int = 4
    public const val BLK_VIM_MAP_INSERT: Int = 8
    public const val BLK_VIM_MAP_LINE: Int = 16
    public const val BLK_VIM_MAP_AGAIN: Int = 256
    public const val BLK_VIM_MAP_OWN: Int = 512
    public const val BLK_VIM_ACTION_OPERATOR: Int = 1
    public const val BLK_VIM_ACTION_LETTER: Int = 2
    public const val BLK_VIM_ACTION_WAITS: Int = 4
    public const val BLK_VIM_ACTION_REPEATS: Int = 8
    public const val BLK_VIM_ACTION_ENDS_VISUAL: Int = 16
    public const val BLK_VIM_COMMAND_RANGE: Int = 1
    public const val BLK_VIM_COMMAND_BANG: Int = 2
    public const val BLK_VIM_COMMAND_ARGUMENTS: Int = 4
    public const val BLK_VIM_COMMAND_WAITS: Int = 8

    @JvmStatic public external fun blk_document_create(options: Long, document: Long): Int
    @JvmStatic public external fun blk_document_destroy(document: Long): Int
    @JvmStatic public external fun blk_document_reserve(document: Long, text_bytes: Long): Int
    @JvmStatic public external fun blk_document_info_get(document: Long, info: Long): Int
    @JvmStatic public external fun blk_document_edit(document: Long, command: Long, answer: Long): Int
    @JvmStatic public external fun blk_document_newline_set(document: Long, newline: Int, flags: Int, answer: Long): Int
    @JvmStatic public external fun blk_document_undo(document: Long, answer: Long): Int
    @JvmStatic public external fun blk_document_redo(document: Long, answer: Long): Int
    @JvmStatic public external fun blk_document_undo_tag(document: Long, is_redo: Int, tag: Long): Int
    @JvmStatic public external fun blk_document_changes(document: Long, changes: Long, changes_max: Int): Int
    @JvmStatic public external fun blk_document_changes_from(document: Long, first: Int, changes: Long, changes_max: Int): Int
    @JvmStatic public external fun blk_document_changes_since(document: Long): Long
    @JvmStatic public external fun blk_anchor_add(document: Long, byte: Long, side: Int, anchor: Long): Int
    @JvmStatic public external fun blk_anchor_remove(document: Long, anchor: Long): Int
    @JvmStatic public external fun blk_anchor_place(document: Long, anchor: Long, byte: Long): Int
    @JvmStatic public external fun blk_document_text(document: Long): Long
    @JvmStatic public external fun blk_snapshot_take(document: Long, snapshot: Long): Int
    @JvmStatic public external fun blk_snapshot_release(snapshot: Long)
    @JvmStatic public external fun blk_snapshot_text(snapshot: Long): Long
    @JvmStatic public external fun blk_text_end(text: Long, answer: Long)
    @JvmStatic public external fun blk_text_chunk(text: Long, byte: Long, letters: Long, letters_bytes: Long): Int
    @JvmStatic public external fun blk_text_read(text: Long, byte: Long, buffer: Long, buffer_bytes: Long, copied_bytes: Long): Int
    @JvmStatic public external fun blk_text_place(text: Long, byte: Long, place: Long): Int
    @JvmStatic public external fun blk_text_line(text: Long, line: Long, start_byte: Long, end_byte: Long): Int
    @JvmStatic public external fun blk_text_has_unusual_breaks(text: Long): Int
    @JvmStatic public external fun blk_text_guess_indentation(text: Long, tab_size: Long, inserts_spaces: Long)
    @JvmStatic public external fun blk_text_position_find(text: Long, position: Long, encoding: Int, byte: Long): Int
    @JvmStatic public external fun blk_text_position_of(text: Long, byte: Long, encoding: Int, position: Long): Int
    @JvmStatic public external fun blk_text_range_find(text: Long, first: Long, last: Long, encoding: Int, start_byte: Long, end_byte: Long): Int
    @JvmStatic public external fun blk_text_grapheme_after(text: Long, byte: Long, after: Long): Int
    @JvmStatic public external fun blk_text_grapheme_before(text: Long, byte: Long, before: Long): Int
    @JvmStatic public external fun blk_text_save(text: Long, save: Long, buffer: Long, buffer_bytes: Long, written_bytes: Long): Int
    @JvmStatic public external fun blk_search_open(text: Long, options: Long, search: Long): Int
    @JvmStatic public external fun blk_search_next(search: Long, work_bytes: Int, match: Long): Int
    @JvmStatic public external fun blk_languages_create(allocator: Long, grammars: Long, grammars_count: Int, languages: Long): Int
    @JvmStatic public external fun blk_languages_destroy(languages: Long)
    @JvmStatic public external fun blk_language_find(languages: Long, name: Long, name_bytes: Long, language: Long): Int
    @JvmStatic public external fun blk_language_name(languages: Long, language: Int, name: Long, name_bytes: Long): Int
    @JvmStatic public external fun blk_lexer_create(allocator: Long, languages: Long, lexer: Long): Int
    @JvmStatic public external fun blk_lexer_destroy(lexer: Long)
    @JvmStatic public external fun blk_lexer_clear(lexer: Long)
    @JvmStatic public external fun blk_lexer_start(lexer: Long, language: Int, state: Long): Int
    @JvmStatic public external fun blk_lexer_line(lexer: Long, colours: Long): Int
    @JvmStatic public external fun blk_lexer_type(lexer: Long, type: Int, name: Long, name_bytes: Long): Int
    @JvmStatic public external fun blk_lexer_language_of_file(lexer: Long, path: Long, path_bytes: Long, first_line: Long, first_line_bytes: Long, language: Long): Int
    @JvmStatic public external fun blk_failure_handler_set(handler: Long, context: Long)
    @JvmStatic public external fun blk_version(): Int
    @JvmStatic public external fun blk_result_name(result: Int): Long
    @JvmStatic public external fun blk_layout_json(buffer: Long, buffer_bytes: Long): Long
    @JvmStatic public external fun blk_document_edit_room(document: Long, command: Long, more_edits: Int, more_bytes: Long, answer: Long): Int
    @JvmStatic public external fun blk_document_undo_room(document: Long, is_redo: Int, answer: Long): Int
    @JvmStatic public external fun blk_document_undo_step(document: Long, is_redo: Int, place: Long, tag: Long): Int
    @JvmStatic public external fun blk_document_author_set(document: Long, author: Long): Int
    @JvmStatic public external fun blk_document_use_start(document: Long)
    @JvmStatic public external fun blk_document_use_end(document: Long)
    @JvmStatic public external fun blk_editor_create(options: Long, editor: Long): Int
    @JvmStatic public external fun blk_editor_destroy(editor: Long)
    @JvmStatic public external fun blk_editor_document(editor: Long): Long
    @JvmStatic public external fun blk_editor_use_start(editor: Long)
    @JvmStatic public external fun blk_editor_use_end(editor: Long)
    @JvmStatic public external fun blk_editor_settings_set(editor: Long, settings: Long): Int
    @JvmStatic public external fun blk_editor_settings_get(editor: Long, settings: Long): Int
    @JvmStatic public external fun blk_editor_language_set(editor: Long, languages: Long, language: Int): Int
    @JvmStatic public external fun blk_editor_focus_set(editor: Long, has_focus: Int)
    @JvmStatic public external fun blk_editor_find_set(editor: Long, find: Long): Int
    @JvmStatic public external fun blk_editor_find_get(editor: Long, find: Long): Int
    @JvmStatic public external fun blk_editor_selections(editor: Long, selections: Long, selections_max: Int): Int
    @JvmStatic public external fun blk_editor_link(editor: Long, ranges: Long, ranges_count: Int, first_word: Long, context: Long): Int
    @JvmStatic public external fun blk_editor_linked(editor: Long, ranges: Long, ranges_max: Int): Int
    @JvmStatic public external fun blk_editor_word(editor: Long, place: Long, word: Long): Int
    @JvmStatic public external fun blk_editor_block(editor: Long, place: Long, block: Long): Int
    @JvmStatic public external fun blk_editor_new_line_indent(editor: Long, place: Long, tab_size: Int, indent_size: Int, flags: Int, columns: Long): Int
    @JvmStatic public external fun blk_editor_new_block_indent(editor: Long, place: Long, tab_size: Int, indent_size: Int, flags: Int, indent: Long): Int
    @JvmStatic public external fun blk_editor_copied(editor: Long, copied: Long, copied_max: Int): Int
    @JvmStatic public external fun blk_editor_select(editor: Long, selections: Long, count: Int, answer: Long): Int
    @JvmStatic public external fun blk_editor_do(editor: Long, command: Long, answer: Long): Int
    @JvmStatic public external fun blk_editor_pair_typed(editor: Long, place: Long, letter: Long, flags: Int, does: Long, close: Long): Int
    @JvmStatic public external fun blk_editor_pair_deleted(editor: Long, place: Long, pair: Long): Int
    @JvmStatic public external fun blk_editor_pair_closed(editor: Long, place: Long, pair: Long): Int
    @JvmStatic public external fun blk_editor_pairs_count(editor: Long): Int
    @JvmStatic public external fun blk_editor_command_next(command: Long, result: Int, answer: Long): Int
    @JvmStatic public external fun blk_editor_edit(editor: Long, edits: Long, count: Int, answer: Long): Int
    @JvmStatic public external fun blk_editor_typing_start(editor: Long, text: Long): Int
    @JvmStatic public external fun blk_editor_typing_end(editor: Long)
    @JvmStatic public external fun blk_editor_snippet(editor: Long, snippet: Long, answer: Long): Int
    @JvmStatic public external fun blk_editor_snippet_state(editor: Long, state: Long): Int
    @JvmStatic public external fun blk_editor_snippet_option(editor: Long, index: Int, option: Long): Int
    @JvmStatic public external fun blk_document_colours_create(options: Long, colours: Long): Int
    @JvmStatic public external fun blk_document_colours_destroy(colours: Long)
    @JvmStatic public external fun blk_document_colours_language_set(colours: Long, language: Int): Int
    @JvmStatic public external fun blk_document_colours_run(colours: Long, lines: Int): Int
    @JvmStatic public external fun blk_document_colours_info_get(colours: Long, info: Long): Int
    @JvmStatic public external fun blk_editor_colours_set(editor: Long, colours: Long): Int
    @JvmStatic public external fun blk_document_colours_type(colours: Long, type: Int, name: Long, name_bytes: Long): Int
    @JvmStatic public external fun blk_document_brackets_create(options: Long, brackets: Long): Int
    @JvmStatic public external fun blk_document_brackets_destroy(brackets: Long)
    @JvmStatic public external fun blk_document_brackets_run(brackets: Long, lines: Int): Int
    @JvmStatic public external fun blk_document_brackets_info_get(brackets: Long, info: Long): Int
    @JvmStatic public external fun blk_document_brackets_pair(brackets: Long, how: Int, place: Long, pair: Long): Int
    @JvmStatic public external fun blk_document_brackets_next(brackets: Long, place: Long, is_back: Int, bracket: Long): Int
    @JvmStatic public external fun blk_editor_brackets_set(editor: Long, brackets: Long): Int
    @JvmStatic public external fun blk_editor_tokens_set(editor: Long, tokens: Long): Int
    @JvmStatic public external fun blk_editor_tokens_need(editor: Long, need: Long): Int
    @JvmStatic public external fun blk_document_brackets_tokens_set(brackets: Long, tokens: Long, line_start: Int, line_end: Int): Int
    @JvmStatic public external fun blk_given_create(allocator: Long, document: Long, count_max: Int, flags: Int, given: Long): Int
    @JvmStatic public external fun blk_given_destroy(given: Long)
    @JvmStatic public external fun blk_given_set(given: Long, answer: Long, left_out: Long): Int
    @JvmStatic public external fun blk_given_clear(given: Long)
    @JvmStatic public external fun blk_server_tokens_read(text: Long, said: Long, tokens: Long, tokens_count: Long, wrong: Long): Int
    @JvmStatic public external fun blk_server_tokens_change(change: Long, numbers: Long, max: Int, count: Long): Int
    @JvmStatic public external fun blk_decorations_create(allocator: Long, document: Long, count_max: Int, decorations: Long): Int
    @JvmStatic public external fun blk_decorations_destroy(decorations: Long)
    @JvmStatic public external fun blk_decorations_add(decorations: Long, options: Long, added: Long): Int
    @JvmStatic public external fun blk_decorations_change(decorations: Long, decoration: Long, options: Long): Int
    @JvmStatic public external fun blk_decorations_remove(decorations: Long, decoration: Long): Int
    @JvmStatic public external fun blk_decorations_clear(decorations: Long, owner: Int)
    @JvmStatic public external fun blk_decorations_get(decorations: Long, decoration: Long, options: Long): Int
    @JvmStatic public external fun blk_decorations_find(decorations: Long, start: Long, end: Long, found: Long, found_max: Int): Int
    @JvmStatic public external fun blk_view_settings_usual(settings: Long): Int
    @JvmStatic public external fun blk_view_create(options: Long, view: Long): Int
    @JvmStatic public external fun blk_view_destroy(view: Long)
    @JvmStatic public external fun blk_view_editor(view: Long): Long
    @JvmStatic public external fun blk_view_use_start(view: Long)
    @JvmStatic public external fun blk_view_use_end(view: Long)
    @JvmStatic public external fun blk_view_settings_set(view: Long, settings: Long): Int
    @JvmStatic public external fun blk_view_settings_get(view: Long, settings: Long): Int
    @JvmStatic public external fun blk_view_decorations_set(view: Long, decorations: Long): Int
    @JvmStatic public external fun blk_view_given_set(view: Long, layer: Int, given: Long): Int
    @JvmStatic public external fun blk_view_brackets_set(view: Long, looks: Long): Int
    @JvmStatic public external fun blk_view_brackets_get(view: Long, looks: Long): Int
    @JvmStatic public external fun blk_view_info_get(view: Long, info: Long): Int
    @JvmStatic public external fun blk_view_guides(view: Long, guides: Long): Int
    @JvmStatic public external fun blk_view_step(view: Long): Int
    @JvmStatic public external fun blk_view_widths_missing(view: Long, letters: Long, letters_max: Int): Int
    @JvmStatic public external fun blk_view_widths_set(view: Long, letters: Long, letters_count: Int): Int
    @JvmStatic public external fun blk_view_widths_clear(view: Long)
    @JvmStatic public external fun blk_view_scroll_set(view: Long, top: Long, left: Long): Int
    @JvmStatic public external fun blk_view_widest_add(view: Long, width: Int)
    @JvmStatic public external fun blk_view_reveal(view: Long, start: Long, end: Long, kind: Int, flags: Int): Int
    @JvmStatic public external fun blk_view_lines_hide(view: Long, line: Int, lines: Int): Int
    @JvmStatic public external fun blk_view_lines_show(view: Long, line: Int, lines: Int): Int
    @JvmStatic public external fun blk_view_hint_add(view: Long, hint: Long, added: Long): Int
    @JvmStatic public external fun blk_view_hint_remove(view: Long, hint: Long): Int
    @JvmStatic public external fun blk_view_zone_add(view: Long, zone: Long, added: Long): Int
    @JvmStatic public external fun blk_view_zone_change(view: Long, zone: Long, height: Int): Int
    @JvmStatic public external fun blk_view_zone_remove(view: Long, zone: Long): Int
    @JvmStatic public external fun blk_view_tall_add(view: Long, start: Long, end: Long, height: Int, added: Long): Int
    @JvmStatic public external fun blk_view_tall_remove(view: Long, tall: Long): Int
    @JvmStatic public external fun blk_view_hit_get(view: Long, x: Int, y: Int, hit: Long): Int
    @JvmStatic public external fun blk_view_box_get(view: Long, place: Long, aside: Int, box: Long): Int
    @JvmStatic public external fun blk_view_reader_page(view: Long, rows: Int, page: Long): Int
    @JvmStatic public external fun blk_view_frame(view: Long, frame: Long): Int
    @JvmStatic public external fun blk_view_letters(view: Long, row: Int, first: Int, letters: Long, letters_max: Int, count: Long): Int
    @JvmStatic public external fun blk_view_runs(view: Long, row: Int, first: Int, runs: Long, runs_max: Int, count: Long): Int
    @JvmStatic public external fun blk_view_boxes(view: Long, row: Int, range: Long, boxes: Long, boxes_max: Int, count: Long): Int
    @JvmStatic public external fun blk_view_ruler(view: Long, height: Int, height_min: Int, marks: Long, marks_max: Int): Int
    @JvmStatic public external fun blk_view_lanes(view: Long, always: Long): Int
    @JvmStatic public external fun blk_view_lanes_at(view: Long, line: Int, always: Int): Int
    @JvmStatic public external fun blk_finding_create(options: Long, finding: Long): Int
    @JvmStatic public external fun blk_finding_destroy(finding: Long)
    @JvmStatic public external fun blk_finding_open(finding: Long, editor: Long): Int
    @JvmStatic public external fun blk_finding_close(finding: Long)
    @JvmStatic public external fun blk_finding_change(finding: Long, asked: Long): Int
    @JvmStatic public external fun blk_finding_scopes_set(finding: Long, scopes: Long, count: Int, flags: Int): Int
    @JvmStatic public external fun blk_finding_scopes_take(finding: Long, flags: Int): Int
    @JvmStatic public external fun blk_editor_seed(editor: Long, flags: Int, text: Long, text_max: Int, text_bytes: Long): Int
    @JvmStatic public external fun blk_finding_do(finding: Long, command: Int, index: Int): Int
    @JvmStatic public external fun blk_finding_moved(finding: Long): Int
    @JvmStatic public external fun blk_finding_step(finding: Long, work: Int): Int
    @JvmStatic public external fun blk_finding_get(finding: Long, state: Long): Int
    @JvmStatic public external fun blk_finding_match(finding: Long, index: Int, match: Long): Int
    @JvmStatic public external fun blk_view_finding_set(view: Long, finding: Long)
    @JvmStatic public external fun blk_document_indents_create(options: Long, indents: Long): Int
    @JvmStatic public external fun blk_document_indents_destroy(indents: Long)
    @JvmStatic public external fun blk_document_indents_run(indents: Long, lines: Int): Int
    @JvmStatic public external fun blk_document_indents_info_get(indents: Long, info: Long): Int
    @JvmStatic public external fun blk_document_indents_language_set(indents: Long, language: Int): Int
    @JvmStatic public external fun blk_editor_indents_set(editor: Long, indents: Long): Int
    @JvmStatic public external fun blk_folds_create(options: Long, folds: Long): Int
    @JvmStatic public external fun blk_folds_destroy(folds: Long)
    @JvmStatic public external fun blk_folds_settings_set(folds: Long, flags: Int, limit: Int): Int
    @JvmStatic public external fun blk_folds_settings_get(folds: Long, limit: Long): Int
    @JvmStatic public external fun blk_folds_step(folds: Long, state: Long): Int
    @JvmStatic public external fun blk_folds_give(folds: Long, document_version: Long, ranges: Long, count: Int): Int
    @JvmStatic public external fun blk_folds_forget_given(folds: Long)
    @JvmStatic public external fun blk_folds_do(folds: Long, command: Long): Int
    @JvmStatic public external fun blk_folds_press_do(folds: Long, press: Long): Int
    @JvmStatic public external fun blk_folds_reveal(folds: Long): Int
    @JvmStatic public external fun blk_folds_info_get(folds: Long, info: Long): Int
    @JvmStatic public external fun blk_folds_get(folds: Long, at: Int, fold: Long): Int
    @JvmStatic public external fun blk_folds_from(folds: Long, line: Int): Int
    @JvmStatic public external fun blk_folds_at_line(folds: Long, line: Int, fold: Long): Int
    @JvmStatic public external fun blk_folds_save(folds: Long, saved: Long, saved_max: Int): Int
    @JvmStatic public external fun blk_folds_restore(folds: Long, saved: Long, count: Int, has_folded_imports: Int): Int
    @JvmStatic public external fun blk_picks_create(options: Long, picks: Long): Int
    @JvmStatic public external fun blk_picks_destroy(picks: Long)
    @JvmStatic public external fun blk_picks_selection_set(picks: Long, selection: Int): Int
    @JvmStatic public external fun blk_picks_selection_get(picks: Long): Int
    @JvmStatic public external fun blk_picks_count(picks: Long): Int
    @JvmStatic public external fun blk_picks_get(picks: Long, at: Int, pick: Long): Int
    @JvmStatic public external fun blk_picks_restore(picks: Long, pick: Long): Int
    @JvmStatic public external fun blk_completion_settings_usual(settings: Long): Int
    @JvmStatic public external fun blk_completion_create(options: Long, completion: Long): Int
    @JvmStatic public external fun blk_completion_destroy(completion: Long)
    @JvmStatic public external fun blk_completion_settings_set(completion: Long, settings: Long): Int
    @JvmStatic public external fun blk_completion_settings_get(completion: Long, settings: Long): Int
    @JvmStatic public external fun blk_completion_sources_set(completion: Long, letters: Long, count: Int): Int
    @JvmStatic public external fun blk_completion_ghost_set(completion: Long, has_ghost: Int)
    @JvmStatic public external fun blk_completion_follow(completion: Long)
    @JvmStatic public external fun blk_completion_tick(completion: Long, line_needed: Long): Int
    @JvmStatic public external fun blk_completion_ask(completion: Long, is_best: Int): Int
    @JvmStatic public external fun blk_completion_cancel(completion: Long)
    @JvmStatic public external fun blk_completion_state_get(completion: Long, state: Long): Int
    @JvmStatic public external fun blk_completion_answer_give(completion: Long, answer: Long): Int
    @JvmStatic public external fun blk_completion_get(completion: Long, at: Int, item: Long): Int
    @JvmStatic public external fun blk_completion_letters(completion: Long, at: Int, places: Long, places_max: Int): Int
    @JvmStatic public external fun blk_completion_select(completion: Long, go: Int): Int
    @JvmStatic public external fun blk_completion_select_at(completion: Long, at: Int): Int
    @JvmStatic public external fun blk_completion_is_word_end(completion: Long): Int
    @JvmStatic public external fun blk_completion_will_type(completion: Long, text: Long, commits: Long, accepts: Long): Int
    @JvmStatic public external fun blk_completion_accept_one(completion: Long, accept: Long, accepted: Long): Int
    @JvmStatic public external fun blk_completion_preview(completion: Long, at: Int, flags: Int, text: Long, text_bytes_max: Long, edit: Long): Int
    @JvmStatic public external fun blk_completion_other(completion: Long, is_next: Int, at: Long): Int
    @JvmStatic public external fun blk_completion_late_edits(completion: Long, edits: Long, edits_count: Int, accepted: Long): Int
    @JvmStatic public external fun blk_view_near(view: Long, lines_more: Int, ranges: Long, ranges_max: Int, count: Long): Int
    @JvmStatic public external fun blk_editor_hint_place(editor: Long, place: Long, found: Long): Int
    @JvmStatic public external fun blk_hint_labels_fit(labels: Long, count: Int, units_max: Int): Int
    @JvmStatic public external fun blk_hint_labels_keep(now: Long, now_count: Int, had: Long, had_count: Int): Int
    @JvmStatic public external fun blk_formatting_create(options: Long, formatting: Long): Int
    @JvmStatic public external fun blk_formatting_destroy(formatting: Long)
    @JvmStatic public external fun blk_formatting_flags_get(formatting: Long): Int
    @JvmStatic public external fun blk_formatting_flags_set(formatting: Long, flags: Int): Int
    @JvmStatic public external fun blk_formatting_letters_set(formatting: Long, letters: Long): Int
    @JvmStatic public external fun blk_formatting_ask(formatting: Long, range: Long): Int
    @JvmStatic public external fun blk_formatting_cancel(formatting: Long)
    @JvmStatic public external fun blk_formatting_state_get(formatting: Long, state: Long): Int
    @JvmStatic public external fun blk_formatting_answer(formatting: Long, request: Int, edits: Long, count: Int, answer: Long): Int
    @JvmStatic public external fun blk_signatures_create(options: Long, signatures: Long): Int
    @JvmStatic public external fun blk_signatures_destroy(signatures: Long)
    @JvmStatic public external fun blk_signatures_flags_set(signatures: Long, flags: Int): Int
    @JvmStatic public external fun blk_signatures_flags_get(signatures: Long): Int
    @JvmStatic public external fun blk_signatures_letters_set(signatures: Long, letters: Long, again: Long): Int
    @JvmStatic public external fun blk_signatures_follow(signatures: Long)
    @JvmStatic public external fun blk_signatures_tick(signatures: Long)
    @JvmStatic public external fun blk_signatures_ask(signatures: Long)
    @JvmStatic public external fun blk_signatures_cancel(signatures: Long)
    @JvmStatic public external fun blk_signatures_state_get(signatures: Long, state: Long): Int
    @JvmStatic public external fun blk_signatures_answer(signatures: Long, request: Int, count: Int, active: Int): Int
    @JvmStatic public external fun blk_signatures_select(signatures: Long, is_next: Int)
    @JvmStatic public external fun blk_suggestions_create(options: Long, suggestions: Long): Int
    @JvmStatic public external fun blk_suggestions_destroy(suggestions: Long)
    @JvmStatic public external fun blk_suggestions_set(suggestions: Long, list: Long, count: Int, flags: Int): Int
    @JvmStatic public external fun blk_suggestions_state_get(suggestions: Long, cursor: Int, state: Long): Int
    @JvmStatic public external fun blk_suggestions_select(suggestions: Long, is_next: Int)
    @JvmStatic public external fun blk_suggestions_behind(suggestions: Long, proposal: Long, mode: Int, is_preview: Int): Int
    @JvmStatic public external fun blk_suggestions_accept(suggestions: Long, part: Int, others: Long, others_count: Int, answer: Long): Int
    @JvmStatic public external fun blk_next_edit_create(options: Long, next_edit: Long): Int
    @JvmStatic public external fun blk_next_edit_destroy(next_edit: Long)
    @JvmStatic public external fun blk_next_edit_set(next_edit: Long, edit: Long): Int
    @JvmStatic public external fun blk_next_edit_state_get(next_edit: Long, state: Long): Int
    @JvmStatic public external fun blk_next_edit_accept(next_edit: Long, answer: Long): Int
    @JvmStatic public external fun blk_next_edit_offer(next_edit: Long, offer: Long): Int
    @JvmStatic public external fun blk_next_edit_show(next_edit: Long, flags: Int, shown: Long): Int
    @JvmStatic public external fun blk_next_edit_key(next_edit: Long): Int
    @JvmStatic public external fun blk_next_edit_jump(next_edit: Long): Int
    @JvmStatic public external fun blk_next_edit_reject(next_edit: Long): Int
    @JvmStatic public external fun blk_next_edit_end_get(next_edit: Long, end: Long): Int
    @JvmStatic public external fun blk_next_edit_rename(next_edit: Long, edit: Long, guess: Long): Int
    @JvmStatic public external fun blk_echoes_create(options: Long, echoes: Long): Int
    @JvmStatic public external fun blk_echoes_destroy(echoes: Long)
    @JvmStatic public external fun blk_echoes_open(echoes: Long, editor: Long): Int
    @JvmStatic public external fun blk_echoes_close(echoes: Long)
    @JvmStatic public external fun blk_echoes_of_selection(echoes: Long, flags: Int, units_max: Int): Int
    @JvmStatic public external fun blk_echoes_of_word(echoes: Long): Int
    @JvmStatic public external fun blk_echoes_give(echoes: Long, given: Long, count: Int): Int
    @JvmStatic public external fun blk_echoes_clear(echoes: Long)
    @JvmStatic public external fun blk_echoes_step(echoes: Long, work: Int): Int
    @JvmStatic public external fun blk_echoes_find(echoes: Long, start: Long, end: Long, found: Long, found_max: Int): Int
    @JvmStatic public external fun blk_echoes_go(echoes: Long, is_back: Int): Int
    @JvmStatic public external fun blk_view_echoes_set(view: Long, place: Int, echoes: Long): Int
    @JvmStatic public external fun blk_diff_create(options: Long, diff: Long): Int
    @JvmStatic public external fun blk_diff_destroy(diff: Long)
    @JvmStatic public external fun blk_diff_open(diff: Long, question: Long): Int
    @JvmStatic public external fun blk_diff_run(diff: Long, work: Int): Int
    @JvmStatic public external fun blk_diff_info_get(diff: Long, info: Long): Int
    @JvmStatic public external fun blk_diff_changes(diff: Long, first: Int, changes: Long, changes_max: Int): Int
    @JvmStatic public external fun blk_diff_parts(diff: Long, first: Int, parts: Long, parts_max: Int): Int
    @JvmStatic public external fun blk_diff_moves(diff: Long, first: Int, moves: Long, moves_max: Int): Int
    @JvmStatic public external fun blk_smaller_create(options: Long, smaller: Long): Int
    @JvmStatic public external fun blk_smaller_destroy(smaller: Long)
    @JvmStatic public external fun blk_smaller_run(smaller: Long, document: Long, question: Long, answer: Long): Int
    @JvmStatic public external fun blk_symbols_at(symbols: Long, count: Int, place: Long, found: Long): Int
    @JvmStatic public external fun blk_symbols_mark(symbols: Long, count: Int, marks: Long, marks_count: Int): Int
    @JvmStatic public external fun blk_problems_sort(problems: Long, count: Int, order: Int): Int
    @JvmStatic public external fun blk_problems_next(problems: Long, count: Int, question: Long, next: Long): Int
    @JvmStatic public external fun blk_references_sort(references: Long, count: Int, left: Long): Int
    @JvmStatic public external fun blk_references_nearest(references: Long, count: Int, place: Long, nearest: Long): Int
    @JvmStatic public external fun blk_references_next(references: Long, count: Int, current: Int, is_next: Int, next: Long): Int
    @JvmStatic public external fun blk_actions_choose(actions: Long, count: Int, filter: Long, info: Long): Int
    @JvmStatic public external fun blk_actions_may_give(filter: Long, kind: Long, may: Long): Int
    @JvmStatic public external fun blk_actions_on_code(editor: Long, is_on_code: Long): Int
    @JvmStatic public external fun blk_headings_create(options: Long, headings: Long): Int
    @JvmStatic public external fun blk_headings_destroy(headings: Long)
    @JvmStatic public external fun blk_headings_open(headings: Long, text: Long, languages: Long, language: Int): Int
    @JvmStatic public external fun blk_headings_next(headings: Long, work: Int, heading: Long): Int
    @JvmStatic public external fun blk_lookalike_language(name: Long, name_bytes: Long): Int
    @JvmStatic public external fun blk_lookalike_usual_in(options: Long, letter: Int): Int
    @JvmStatic public external fun blk_lookalike_language_name(language: Int): Long
    @JvmStatic public external fun blk_scan_open(text: Long, what: Int, line: Int, scan: Long): Int
    @JvmStatic public external fun blk_scan_next(text: Long, scan: Long, options: Long, to: Long, bytes: Long, found: Long): Int
    @JvmStatic public external fun blk_tint_write(tint: Long, form: Int, text: Long, text_bytes: Long): Int
    @JvmStatic public external fun blk_growing_create(allocator: Long, cursors_max: Int, growing: Long): Int
    @JvmStatic public external fun blk_growing_destroy(growing: Long)
    @JvmStatic public external fun blk_editor_growing_set(editor: Long, growing: Long, flags: Int): Int
    @JvmStatic public external fun blk_editor_growing_get(editor: Long): Int
    @JvmStatic public external fun blk_sticky_create(options: Long, sticky: Long): Int
    @JvmStatic public external fun blk_sticky_destroy(sticky: Long)
    @JvmStatic public external fun blk_sticky_frame(sticky: Long, frame: Long, end_lines: Long): Int
    @JvmStatic public external fun blk_pattern_create(allocator: Long, pattern: Long): Int
    @JvmStatic public external fun blk_pattern_destroy(pattern: Long)
    @JvmStatic public external fun blk_pattern_words_set(pattern: Long, kind: Long, context: Long)
    @JvmStatic public external fun blk_pattern_set(pattern: Long, source: Long, source_bytes: Long, flags: Int): Int
    @JvmStatic public external fun blk_pattern_find(pattern: Long, text: Long, from: Long, groups: Long, groups_count: Long): Int
    @JvmStatic public external fun blk_pattern_find_after(pattern: Long, text: Long, before: Long, from: Long, groups: Long, groups_count: Long): Int
    @JvmStatic public external fun blk_letter_columns(point: Int): Int
    @JvmStatic public external fun blk_large_create(options: Long, large: Long): Int
    @JvmStatic public external fun blk_large_destroy(large: Long): Int
    @JvmStatic public external fun blk_large_document(large: Long): Long
    @JvmStatic public external fun blk_large_info_get(large: Long, info: Long): Int
    @JvmStatic public external fun blk_large_show(large: Long, byte: Long, place: Long): Int
    @JvmStatic public external fun blk_large_show_line(large: Long, line: Long, place: Long): Int
    @JvmStatic public external fun blk_large_slide(large: Long, start: Long, end: Long): Int
    @JvmStatic public external fun blk_large_place(large: Long, place: Long, info: Long): Int
    @JvmStatic public external fun blk_large_edited(large: Long, flags: Int): Int
    @JvmStatic public external fun blk_large_undo(large: Long, is_redo: Int, undone: Long): Int
    @JvmStatic public external fun blk_large_erase(large: Long, erased: Long): Int
    @JvmStatic public external fun blk_large_copy(large: Long, byte: Long, buffer: Long, bytes: Long, copied: Long): Int
    @JvmStatic public external fun blk_large_saved(large: Long, edits: Long): Int
    @JvmStatic public external fun blk_large_file_set(large: Long, file_bytes: Long, flags: Int): Int
    @JvmStatic public external fun blk_large_find_create(large: Long, find: Long): Int
    @JvmStatic public external fun blk_large_find_destroy(find: Long): Int
    @JvmStatic public external fun blk_large_find_next(find: Long, options: Long, found: Long): Int
    @JvmStatic public external fun blk_large_replace(find: Long, options: Long, text: Long, text_bytes: Long, replaced: Long): Int
    @JvmStatic public external fun blk_large_ask(large: Long, after: Long, page: Long): Int
    @JvmStatic public external fun blk_large_count(page: Long, bytes: Long, counts: Long): Int
    @JvmStatic public external fun blk_large_counted(large: Long, counts: Long): Int
    @JvmStatic public external fun blk_large_count_run(large: Long, pages: Int): Int
    @JvmStatic public external fun blk_lsp_create(options: Long, lsp: Long): Int
    @JvmStatic public external fun blk_lsp_destroy(lsp: Long)
    @JvmStatic public external fun blk_lsp_pending(lsp: Long, bytes: Long): Long
    @JvmStatic public external fun blk_lsp_sent(lsp: Long, bytes: Int): Int
    @JvmStatic public external fun blk_lsp_read(lsp: Long, bytes: Long, bytes_count: Long, taken: Long, event: Long): Int
    @JvmStatic public external fun blk_lsp_lose(lsp: Long)
    @JvmStatic public external fun blk_lsp_start_server(lsp: Long, start: Long): Int
    @JvmStatic public external fun blk_lsp_stop_server(lsp: Long): Int
    @JvmStatic public external fun blk_lsp_has(lsp: Long, method: Int): Int
    @JvmStatic public external fun blk_lsp_encoding(lsp: Long): Int
    @JvmStatic public external fun blk_lsp_document_open(lsp: Long, document: Long, address: Long, language: Long, document_number: Long): Int
    @JvmStatic public external fun blk_lsp_document_changed(lsp: Long, document: Int): Int
    @JvmStatic public external fun blk_lsp_document_saved(lsp: Long, document: Int): Int
    @JvmStatic public external fun blk_lsp_document_hold(lsp: Long, document: Int, request: Int): Int
    @JvmStatic public external fun blk_lsp_document_close(lsp: Long, document: Int)
    @JvmStatic public external fun blk_lsp_document_find(lsp: Long, address: Long): Int
    @JvmStatic public external fun blk_lsp_notebook_open(lsp: Long, notebook: Long, notebook_number: Long): Int
    @JvmStatic public external fun blk_lsp_notebook_changed(lsp: Long, change: Long): Int
    @JvmStatic public external fun blk_lsp_notebook_saved(lsp: Long, notebook: Int): Int
    @JvmStatic public external fun blk_lsp_notebook_close(lsp: Long, notebook: Int)
    @JvmStatic public external fun blk_lsp_question_ask(lsp: Long, question: Long, request: Long): Int
    @JvmStatic public external fun blk_lsp_ask(lsp: Long, method: Int, params: Long, tag: Long, request: Long): Int
    @JvmStatic public external fun blk_lsp_tell(lsp: Long, method: Int, params: Long): Int
    @JvmStatic public external fun blk_lsp_ask_named(lsp: Long, name: Long, params: Long, tag: Long, request: Long): Int
    @JvmStatic public external fun blk_lsp_tell_named(lsp: Long, name: Long, params: Long): Int
    @JvmStatic public external fun blk_lsp_cancel(lsp: Long, request: Int): Int
    @JvmStatic public external fun blk_lsp_reply(lsp: Long, request: Int, code: Int, result: Long): Int
    @JvmStatic public external fun blk_lsp_value_get(lsp: Long, value: Int, what: Long): Int
    @JvmStatic public external fun blk_lsp_value_json(lsp: Long, value: Int, json: Long, json_max: Int, json_bytes: Long): Int
    @JvmStatic public external fun blk_lsp_value_of(lsp: Long, value: Int, key: Long): Int
    @JvmStatic public external fun blk_lsp_value_integer(lsp: Long, value: Int, number: Long): Int
    @JvmStatic public external fun blk_lsp_items_get(from: Long, items: Long, items_max: Int, count: Long): Int
    @JvmStatic public external fun blk_lsp_around_get(from: Long, ranges: Long, ranges_max: Int, count: Long): Int
    @JvmStatic public external fun blk_lsp_edits_get(from: Long, edits: Long, edits_max: Int, count: Long): Int
    @JvmStatic public external fun blk_lsp_files_get(from: Long, files: Long, files_max: Int, count: Long): Int
    @JvmStatic public external fun blk_lsp_references_get(from: Long, references: Long, references_max: Int, count: Long): Int
    @JvmStatic public external fun blk_lsp_symbols_get(from: Long, symbols: Long, values: Long, symbols_max: Int, count: Long): Int
    @JvmStatic public external fun blk_lsp_folds_get(from: Long, folds: Long, folds_max: Int, count: Long): Int
    @JvmStatic public external fun blk_lsp_numbers_get(from: Long, numbers: Long, numbers_max: Int, count: Long): Int
    @JvmStatic public external fun blk_lsp_token_edits_get(from: Long, edits: Long, edits_max: Int, count: Long, numbers: Long, numbers_max: Int): Int
    @JvmStatic public external fun blk_lsp_proposals_get(from: Long, proposals: Long, proposals_max: Int, count: Long, is_incomplete: Long): Int
    @JvmStatic public external fun blk_lsp_suggestions_get(from: Long, suggestions: Long, suggestions_max: Int, count: Long): Int
    @JvmStatic public external fun blk_lsp_problems_get(from: Long, file: Int, problems: Long, problems_max: Int, count: Long): Int
    @JvmStatic public external fun blk_lsp_actions_get(from: Long, actions: Long, actions_max: Int, count: Long): Int
    @JvmStatic public external fun blk_lsp_signatures_get(from: Long, signatures: Long): Int
    @JvmStatic public external fun blk_lsp_words_get(from: Long, words: Long, words_max: Int, words_bytes: Long, is_markdown: Long): Int
    @JvmStatic public external fun blk_lsp_pattern_has(from: Long, address: Long): Int
    @JvmStatic public external fun blk_lsp_selector_score(from: Long, address: Long, language: Long): Int
    @JvmStatic public external fun blk_lsp_selector_score_cell(from: Long, address: Long, language: Long, notebook: Long, type: Long): Int
    @JvmStatic public external fun blk_together_create(options: Long, together: Long): Int
    @JvmStatic public external fun blk_together_destroy(together: Long): Int
    @JvmStatic public external fun blk_together_reserve(together: Long, limits: Long): Int
    @JvmStatic public external fun blk_together_info_get(together: Long, info: Long): Int
    @JvmStatic public external fun blk_together_mark_set(together: Long, has_mark: Int): Int
    @JvmStatic public external fun blk_together_message_kind(together: Long, message: Long, message_bytes: Long): Int
    @JvmStatic public external fun blk_together_send(together: Long, message: Long, message_max: Long, message_bytes: Long): Int
    @JvmStatic public external fun blk_together_receive(together: Long, message: Long, message_bytes: Long, tag: Int): Int
    @JvmStatic public external fun blk_together_step(together: Long, work: Int, answer: Long): Int
    @JvmStatic public external fun blk_together_forget_waiting(together: Long)
    @JvmStatic public external fun blk_together_seen(together: Long, message: Long, message_max: Long, message_bytes: Long): Int
    @JvmStatic public external fun blk_together_missing(together: Long, seen: Long, from: Long, message: Long, message_max: Long, message_bytes: Long): Int
    @JvmStatic public external fun blk_together_cursors_write(together: Long, cursors: Long, message: Long, message_max: Long, message_bytes: Long): Int
    @JvmStatic public external fun blk_together_present_get(together: Long, index: Int, present: Long): Int
    @JvmStatic public external fun blk_together_selections(together: Long, index: Int, selections: Long, selections_max: Int): Int
    @JvmStatic public external fun blk_together_gone(together: Long, person: Long): Int
    @JvmStatic public external fun blk_vim_create(options: Long, vim: Long): Int
    @JvmStatic public external fun blk_vim_destroy(vim: Long)
    @JvmStatic public external fun blk_vim_window_open(vim: Long, document: Long, editor: Long, view: Long, window_number: Long): Int
    @JvmStatic public external fun blk_vim_window_close(vim: Long, window_number: Int): Int
    @JvmStatic public external fun blk_vim_window_name(vim: Long, window_number: Int, name: Long): Int
    @JvmStatic public external fun blk_vim_window_follow(vim: Long, window_number: Int, is_jump: Int): Int
    @JvmStatic public external fun blk_vim_key(vim: Long, window_number: Int, key: Int, time_ms: Long, is_unused: Long): Int
    @JvmStatic public external fun blk_vim_text(vim: Long, window_number: Int, text: Long, time_ms: Long): Int
    @JvmStatic public external fun blk_vim_keys(vim: Long, window_number: Int, keys: Long, flags: Int, time_ms: Long): Int
    @JvmStatic public external fun blk_vim_wait_until(vim: Long): Long
    @JvmStatic public external fun blk_vim_wait_end(vim: Long, time_ms: Long): Int
    @JvmStatic public external fun blk_vim_escape(vim: Long, window_number: Int, time_ms: Long): Int
    @JvmStatic public external fun blk_vim_state_get(vim: Long, window_number: Int, state: Long): Int
    @JvmStatic public external fun blk_vim_matches(vim: Long, window_number: Int, start: Long, end: Long, matches: Long, matches_max: Int): Int
    @JvmStatic public external fun blk_vim_event_next(vim: Long, event: Long): Int
    @JvmStatic public external fun blk_vim_answer(vim: Long, request_number: Int, reply: Long, time_ms: Long): Int
    @JvmStatic public external fun blk_vim_command(vim: Long, window_number: Int, line: Long, time_ms: Long): Int
    @JvmStatic public external fun blk_vim_map(vim: Long, flags: Int, from: Long, to: Long): Int
    @JvmStatic public external fun blk_vim_unmap(vim: Long, flags: Int, from: Long): Int
    @JvmStatic public external fun blk_vim_action_define(vim: Long, name: Long, flags: Int, question: Long): Int
    @JvmStatic public external fun blk_vim_command_define(vim: Long, name: Long, name_bytes_min: Int, flags: Int): Int
    @JvmStatic public external fun blk_vim_register_get(vim: Long, name: Int, text: Long, text_kind: Long): Int
    @JvmStatic public external fun blk_vim_register_set(vim: Long, name: Int, text: Long, text_kind: Int): Int
    @JvmStatic public external fun blk_vim_option_get(vim: Long, window_number: Int, name: Long, value: Long): Int
}

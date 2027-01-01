// Written by `tools/bindings` from `include/`. Do not edit it.
@file:Suppress("ktlint", "ClassName")

package io.github.osmait.blinky

/** Where the fields of a `blk_allocator` are. */
public object blk_allocator : RawStruct(0) {
    /** `void *` */
    @JvmField public val context: Int = offset(0)
    /** `void (*)()` */
    @JvmField public val allocate: Int = offset(1)
    /** `void (*)()` */
    @JvmField public val release: Int = offset(2)
}

/** Where the fields of a `blk_document_options` are. */
public object blk_document_options : RawStruct(1, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(1)
    /** `blk_allocator` */
    @JvmField public val allocator: Int = offset(2)
    /** `uint8_t *` */
    @JvmField public val text: Int = offset(3)
    /** `uint64_t` */
    @JvmField public val text_bytes: Int = offset(4)
    /** `uint64_t` */
    @JvmField public val text_bytes_max: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val undo_steps_max: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val edits_max: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val anchors_max: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(9)
}

/** Where the fields of a `blk_document_info` are. */
public object blk_document_info : RawStruct(2, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val newline: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val version: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val content: Int = offset(3)
    /** `uint8_t` */
    @JvmField public val has_mark: Int = offset(4)
    /** `uint8_t` */
    @JvmField public val newline_mixed: Int = offset(5)
    /** `uint8_t` */
    @JvmField public val can_undo: Int = offset(6)
    /** `uint8_t` */
    @JvmField public val can_redo: Int = offset(7)
    /** `uint64_t` */
    @JvmField public val reserved_bytes: Int = offset(8)
}

/** Where the fields of a `blk_edit` are. */
public object blk_edit : RawStruct(3) {
    /** `uint64_t` */
    @JvmField public val start: Int = offset(0)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(1)
    /** `uint8_t *` */
    @JvmField public val text: Int = offset(2)
    /** `uint64_t` */
    @JvmField public val text_bytes: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(5)
}

/** Where the fields of a `blk_command` are. */
public object blk_command : RawStruct(4, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(1)
    /** `blk_edit *` */
    @JvmField public val edits: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val count: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val tag: Int = offset(4)
}

/** Where the fields of a `blk_answer` are. */
public object blk_answer : RawStruct(5, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val undo_forgotten: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val missing_bytes: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val tag: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val is_almost_full: Int = offset(4)
}

/** Where the fields of a `blk_place` are. */
public object blk_place : RawStruct(6) {
    /** `uint64_t` */
    @JvmField public val byte: Int = offset(0)
    /** `uint64_t` */
    @JvmField public val line: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val point: Int = offset(2)
    /** `uint64_t` */
    @JvmField public val unit: Int = offset(3)
}

/** Where the fields of a `blk_change` are. */
public object blk_change : RawStruct(7) {
    /** `blk_place` */
    @JvmField public val start: Int = offset(0)
    /** `blk_place` */
    @JvmField public val end_old: Int = offset(1)
    /** `blk_place` */
    @JvmField public val end_new: Int = offset(2)
}

/** Where the fields of a `blk_anchor` are. */
public object blk_anchor : RawStruct(8) {
    /** `uint32_t` */
    @JvmField public val index: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val age: Int = offset(1)
}

/** Where the fields of a `blk_position` are. */
public object blk_position : RawStruct(9) {
    /** `uint64_t` */
    @JvmField public val line: Int = offset(0)
    /** `uint64_t` */
    @JvmField public val column: Int = offset(1)
}

/** Where the fields of a `blk_save` are. */
public object blk_save : RawStruct(10, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val newline: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val stage: Int = offset(3)
    /** `uint64_t` */
    @JvmField public val byte: Int = offset(4)
}

/** Where the fields of a `blk_search_options` are. */
public object blk_search_options : RawStruct(11, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(1)
    /** `uint8_t *` */
    @JvmField public val pattern: Int = offset(2)
    /** `uint64_t` */
    @JvmField public val pattern_bytes: Int = offset(3)
    /** `uint8_t *` */
    @JvmField public val separators: Int = offset(4)
    /** `uint64_t` */
    @JvmField public val separators_bytes: Int = offset(5)
    /** `uint64_t` */
    @JvmField public val start: Int = offset(6)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(7)
}

/** Where the fields of a `blk_search` are. */
public object blk_search : RawStruct(12) {
    /** `uint64_t[32]` */
    @JvmField public val inside: Int = offset(0)
}

/** Where the fields of a `blk_match` are. */
public object blk_match : RawStruct(13) {
    /** `uint64_t` */
    @JvmField public val start: Int = offset(0)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(1)
}

/** Where the fields of a `blk_grammar` are. */
public object blk_grammar : RawStruct(14, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val numbers_count: Int = offset(1)
    /** `uint32_t *` */
    @JvmField public val numbers: Int = offset(2)
    /** `uint8_t *` */
    @JvmField public val text: Int = offset(3)
    /** `uint64_t` */
    @JvmField public val text_bytes: Int = offset(4)
}

/** Where the fields of a `blk_token` are. */
public object blk_token : RawStruct(15) {
    /** `uint32_t` */
    @JvmField public val start: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val type: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val language: Int = offset(2)
}

/** Where the fields of a `blk_line_colours` are. */
public object blk_line_colours : RawStruct(16, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val state: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val text_bytes: Int = offset(2)
    /** `uint8_t *` */
    @JvmField public val text: Int = offset(3)
    /** `blk_token *` */
    @JvmField public val tokens: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val tokens_max: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val tokens_count: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val outcome: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val is_cut: Int = offset(8)
}

/** Where the fields of a `blk_author` are. */
public object blk_author : RawStruct(17, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(1)
    /** `void *` */
    @JvmField public val context: Int = offset(2)
    /** `void (*)()` */
    @JvmField public val fits: Int = offset(3)
    /** `void (*)()` */
    @JvmField public val change: Int = offset(4)
    /** `void (*)()` */
    @JvmField public val undo: Int = offset(5)
}

/** Where the fields of a `blk_selection` are. */
public object blk_selection : RawStruct(18) {
    /** `uint64_t` */
    @JvmField public val anchor: Int = offset(0)
    /** `uint64_t` */
    @JvmField public val cursor: Int = offset(1)
}

/** Where the fields of a `blk_editor_settings` are. */
public object blk_editor_settings : RawStruct(19, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val tab_size: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val indent_size: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val cursors_limit: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val page_size: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val auto_indent: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val close_brackets: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val close_quotes: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val close_comments: Int = offset(9)
    /** `uint32_t` */
    @JvmField public val overtype_closed: Int = offset(10)
    /** `uint32_t` */
    @JvmField public val delete_closed: Int = offset(11)
    /** `uint32_t` */
    @JvmField public val surround: Int = offset(12)
    /** `uint32_t` */
    @JvmField public val multi_paste: Int = offset(13)
    /** `uint32_t` */
    @JvmField public val match_mode: Int = offset(14)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(15)
    /** `uint64_t` */
    @JvmField public val word_separators_bytes: Int = offset(16)
    /** `uint8_t *` */
    @JvmField public val word_separators: Int = offset(17)
    /** `blk_line_compare` */
    @JvmField public val compare: Int = offset(18)
    /** `void *` */
    @JvmField public val compare_context: Int = offset(19)
}

/** Where the fields of a `blk_editor_options` are. */
public object blk_editor_options : RawStruct(20, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val cursors_max: Int = offset(1)
    /** `blk_allocator` */
    @JvmField public val allocator: Int = offset(2)
    /** `blk_document *` */
    @JvmField public val document: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val edits_max: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val text_bytes_max: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val undo_groups_max: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val undo_selections_max: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val line_bytes_max: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val closed_max: Int = offset(9)
    /** `uint32_t` */
    @JvmField public val compose_bytes_max: Int = offset(10)
    /** `uint32_t` */
    @JvmField public val sort_lines_max: Int = offset(11)
    /** `uint32_t` */
    @JvmField public val cursor_undo_selections_max: Int = offset(12)
    /** `uint32_t` */
    @JvmField public val find_bytes_max: Int = offset(13)
    /** `uint32_t` */
    @JvmField public val snippet_markers_max: Int = offset(14)
    /** `uint32_t` */
    @JvmField public val snippet_bytes_max: Int = offset(15)
    /** `uint32_t` */
    @JvmField public val snippet_edits_max: Int = offset(16)
    /** `uint32_t` */
    @JvmField public val linked_ranges_max: Int = offset(17)
    /** `blk_editor_settings *` */
    @JvmField public val settings: Int = offset(18)
}

/** Where the fields of a `blk_find` are. */
public object blk_find : RawStruct(21, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val fields: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val text_bytes: Int = offset(2)
    /** `uint8_t *` */
    @JvmField public val text: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val is_revealed: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val is_regex: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val is_whole_word: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val is_matching_case: Int = offset(7)
}

/** Where the fields of a `blk_range` are. */
public object blk_range : RawStruct(22) {
    /** `uint64_t` */
    @JvmField public val start: Int = offset(0)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(1)
}

/** Where the fields of a `blk_line_range` are. */
public object blk_line_range : RawStruct(23) {
    /** `uint32_t` */
    @JvmField public val start: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val end: Int = offset(1)
}

/** Where the fields of a `blk_block_indent` are. */
public object blk_block_indent : RawStruct(24) {
    /** `uint32_t` */
    @JvmField public val inside: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val after: Int = offset(1)
}

/** Where the fields of a `blk_copied` are. */
public object blk_copied : RawStruct(25) {
    /** `uint64_t` */
    @JvmField public val start: Int = offset(0)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val is_line: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(3)
}

/** Where the fields of a `blk_editor_answer` are. */
public object blk_editor_answer : RawStruct(26, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val cursors_left_out: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val missing_bytes: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val undo_forgotten: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val is_almost_full: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val line_needed: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val is_open: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val is_showing_find_options: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val text_done: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val transforms_left_out: Int = offset(9)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(10)
    /** `uint32_t` */
    @JvmField public val is_edited: Int = offset(11)
    /** `uint32_t` */
    @JvmField public val limit_full: Int = offset(12)
}

/** Where the fields of a `blk_piece` are. */
public object blk_piece : RawStruct(27) {
    /** `uint8_t *` */
    @JvmField public val text: Int = offset(0)
    /** `uint64_t` */
    @JvmField public val text_bytes: Int = offset(1)
}

/** Where the fields of a `blk_editor_command` are. */
public object blk_editor_command : RawStruct(28, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val kind: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val count: Int = offset(3)
    /** `uint64_t` */
    @JvmField public val place: Int = offset(4)
    /** `uint64_t` */
    @JvmField public val from: Int = offset(5)
    /** `uint64_t` */
    @JvmField public val text_bytes: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val visible: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val way: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val texts_count: Int = offset(9)
    /** `uint32_t` */
    @JvmField public val units_before: Int = offset(10)
    /** `uint32_t` */
    @JvmField public val units_after: Int = offset(11)
    /** `int32_t` */
    @JvmField public val units_moved: Int = offset(12)
    /** `uint32_t` */
    @JvmField public val aside: Int = offset(13)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(14)
    /** `uint8_t *` */
    @JvmField public val text: Int = offset(15)
    /** `blk_piece *` */
    @JvmField public val texts: Int = offset(16)
}

/** Where the fields of a `blk_snippet_edit` are. */
public object blk_snippet_edit : RawStruct(29) {
    /** `uint64_t` */
    @JvmField public val start: Int = offset(0)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(1)
    /** `blk_piece` */
    @JvmField public val text: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val blanks: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(4)
}

/** Where the fields of a `blk_snippet` are. */
public object blk_snippet : RawStruct(30, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(1)
    /** `blk_piece` */
    @JvmField public val text: Int = offset(2)
    /** `blk_snippet_edit *` */
    @JvmField public val edits: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val edits_count: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val units_before: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val units_after: Int = offset(6)
    /** `int32_t` */
    @JvmField public val offset_minutes: Int = offset(7)
    /** `int64_t` */
    @JvmField public val time_ms: Int = offset(8)
    /** `uint64_t` */
    @JvmField public val random_first: Int = offset(9)
    /** `uint64_t` */
    @JvmField public val random_second: Int = offset(10)
    /** `blk_piece` */
    @JvmField public val path: Int = offset(11)
    /** `blk_piece` */
    @JvmField public val relative_path: Int = offset(12)
    /** `blk_piece` */
    @JvmField public val workspace_name: Int = offset(13)
    /** `blk_piece` */
    @JvmField public val workspace_folder: Int = offset(14)
    /** `blk_piece` */
    @JvmField public val clipboard: Int = offset(15)
    /** `blk_piece` */
    @JvmField public val timezone: Int = offset(16)
}

/** Where the fields of a `blk_snippet_state` are. */
public object blk_snippet_state : RawStruct(31, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val is_open: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val has_previous: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val has_next: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val options_count: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(5)
    /** `uint64_t` */
    @JvmField public val choice_start: Int = offset(6)
    /** `uint64_t` */
    @JvmField public val choice_end: Int = offset(7)
}

/** Where the fields of a `blk_document_colours_options` are. */
public object blk_document_colours_options : RawStruct(32, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val lines_max: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val command_lines: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val language: Int = offset(3)
    /** `blk_allocator` */
    @JvmField public val allocator: Int = offset(4)
    /** `blk_languages *` */
    @JvmField public val languages: Int = offset(5)
    /** `blk_document *` */
    @JvmField public val document: Int = offset(6)
}

/** Where the fields of a `blk_document_colours_info` are. */
public object blk_document_colours_info : RawStruct(33, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val lines_known: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val lines_max: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val is_full: Int = offset(3)
}

/** Where the fields of a `blk_document_brackets_options` are. */
public object blk_document_brackets_options : RawStruct(34, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val brackets_max: Int = offset(1)
    /** `blk_allocator` */
    @JvmField public val allocator: Int = offset(2)
    /** `blk_document_colours *` */
    @JvmField public val colours: Int = offset(3)
    /** `blk_languages *` */
    @JvmField public val languages: Int = offset(4)
    /** `blk_document *` */
    @JvmField public val document: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val language: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(7)
}

/** Where the fields of a `blk_document_brackets_info` are. */
public object blk_document_brackets_info : RawStruct(35, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val lines_known: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val version: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val is_full: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(4)
}

/** Where the fields of a `blk_bracket_pair` are. */
public object blk_bracket_pair : RawStruct(36) {
    /** `blk_range` */
    @JvmField public val open: Int = offset(0)
    /** `blk_range` */
    @JvmField public val close: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val level: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val level_same: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val is_closed: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(6)
}

/** Where the fields of a `blk_code_token` are. */
public object blk_code_token : RawStruct(37) {
    /** `uint32_t` */
    @JvmField public val start: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val language: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val kind: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val type: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val has_brackets: Int = offset(4)
}

/** Where the fields of a `blk_code_inserted` are. */
public object blk_code_inserted : RawStruct(38) {
    /** `uint32_t` */
    @JvmField public val line: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val column: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val letter: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val kind: Int = offset(3)
}

/** Where the fields of a `blk_code_tokens` are. */
public object blk_code_tokens : RawStruct(39, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val lines_count: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val version: Int = offset(2)
    /** `blk_code_token *` */
    @JvmField public val tokens: Int = offset(3)
    /** `uint32_t *` */
    @JvmField public val line_first: Int = offset(4)
    /** `blk_code_inserted *` */
    @JvmField public val inserted: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val tokens_count: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val inserted_count: Int = offset(7)
}

/** Where the fields of a `blk_code_need` are. */
public object blk_code_need : RawStruct(40, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val line: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val column: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val letter: Int = offset(3)
}

/** Where the fields of a `blk_mark` are. */
public object blk_mark : RawStruct(41) {
    /** `uint32_t` */
    @JvmField public val index: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val age: Int = offset(1)
}

/** Where the fields of a `blk_given_token` are. */
public object blk_given_token : RawStruct(42) {
    /** `uint32_t` */
    @JvmField public val start: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val end: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val value: Int = offset(2)
}

/** Where the fields of a `blk_given_answer` are. */
public object blk_given_answer : RawStruct(43, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val count: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val version: Int = offset(2)
    /** `uint64_t` */
    @JvmField public val start: Int = offset(3)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(4)
    /** `blk_given_token *` */
    @JvmField public val tokens: Int = offset(5)
}

/** Where the fields of a `blk_server_tokens` are. */
public object blk_server_tokens : RawStruct(44, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val encoding: Int = offset(1)
    /** `uint32_t *` */
    @JvmField public val numbers: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val count: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(4)
    /** `blk_server_value` */
    @JvmField public val value_of: Int = offset(5)
    /** `void *` */
    @JvmField public val context: Int = offset(6)
}

/** Where the fields of a `blk_server_edit` are. */
public object blk_server_edit : RawStruct(45) {
    /** `uint32_t` */
    @JvmField public val start: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val removed: Int = offset(1)
    /** `uint32_t *` */
    @JvmField public val numbers: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val count: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(4)
}

/** Where the fields of a `blk_server_change` are. */
public object blk_server_change : RawStruct(46, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val count: Int = offset(1)
    /** `uint32_t *` */
    @JvmField public val numbers: Int = offset(2)
    /** `blk_server_edit *` */
    @JvmField public val edits: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val edits_count: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(5)
}

/** Where the fields of a `blk_decoration` are. */
public object blk_decoration : RawStruct(47) {
    /** `uint32_t` */
    @JvmField public val look: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val owner: Int = offset(1)
    /** `int32_t` */
    @JvmField public val order: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val paint: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val lane: Int = offset(5)
}

/** Where the fields of a `blk_decoration_options` are. */
public object blk_decoration_options : RawStruct(48, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val marks: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val start: Int = offset(2)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(3)
    /** `blk_decoration` */
    @JvmField public val decoration: Int = offset(4)
}

/** Where the fields of a `blk_decoration_found` are. */
public object blk_decoration_found : RawStruct(49) {
    /** `blk_mark` */
    @JvmField public val mark: Int = offset(0)
    /** `uint64_t` */
    @JvmField public val start: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(2)
    /** `blk_decoration` */
    @JvmField public val decoration: Int = offset(3)
}

/** Where the fields of a `blk_view_settings` are. */
public object blk_view_settings : RawStruct(50, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val width: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val height: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val row_height: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val units: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val narrow: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val wide: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val control: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val wrap: Int = offset(9)
    /** `uint32_t` */
    @JvmField public val wrap_override_first: Int = offset(10)
    /** `uint32_t` */
    @JvmField public val wrap_override_last: Int = offset(11)
    /** `uint32_t` */
    @JvmField public val wrap_column: Int = offset(12)
    /** `uint32_t` */
    @JvmField public val wrap_indent: Int = offset(13)
    /** `uint32_t` */
    @JvmField public val space_top: Int = offset(14)
    /** `uint32_t` */
    @JvmField public val space_bottom: Int = offset(15)
    /** `uint32_t` */
    @JvmField public val bar_width: Int = offset(16)
    /** `uint32_t` */
    @JvmField public val bar_height: Int = offset(17)
    /** `uint32_t` */
    @JvmField public val columns_after: Int = offset(18)
    /** `uint32_t` */
    @JvmField public val rows_around: Int = offset(19)
    /** `uint32_t` */
    @JvmField public val reveal_left: Int = offset(20)
    /** `uint32_t` */
    @JvmField public val reveal_right: Int = offset(21)
    /** `uint32_t` */
    @JvmField public val whitespace: Int = offset(22)
    /** `uint32_t` */
    @JvmField public val row_bytes_max: Int = offset(23)
    /** `uint32_t` */
    @JvmField public val colour_lines: Int = offset(24)
    /** `uint32_t` */
    @JvmField public val owner: Int = offset(25)
    /** `blk_piece` */
    @JvmField public val break_before: Int = offset(26)
    /** `blk_piece` */
    @JvmField public val break_after: Int = offset(27)
    /** `uint32_t` */
    @JvmField public val direction: Int = offset(28)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(29)
}

/** Where the fields of a `blk_view_options` are. */
public object blk_view_options : RawStruct(51, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val spans_max: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val zones_max: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val tall_max: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val hints_max: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val hint_bytes_max: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val letters_max: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val rows_max: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val text_bytes_max: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val row_bytes_max: Int = offset(9)
    /** `uint32_t` */
    @JvmField public val pieces_max: Int = offset(10)
    /** `uint32_t` */
    @JvmField public val tokens_max: Int = offset(11)
    /** `uint32_t` */
    @JvmField public val decorations_max: Int = offset(12)
    /** `uint32_t` */
    @JvmField public val selections_max: Int = offset(13)
    /** `uint32_t` */
    @JvmField public val guides_max: Int = offset(14)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(15)
    /** `blk_allocator` */
    @JvmField public val allocator: Int = offset(16)
    /** `blk_editor *` */
    @JvmField public val editor: Int = offset(17)
    /** `blk_view_settings *` */
    @JvmField public val settings: Int = offset(18)
    /** `uint32_t` */
    @JvmField public val bidi_bytes_max: Int = offset(19)
    /** `uint32_t` */
    @JvmField public val reserved_more: Int = offset(20)
}

/** Where the fields of a `blk_bracket_looks` are. */
public object blk_bracket_looks : RawStruct(52, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val shows: Int = offset(1)
    /** `blk_decoration` */
    @JvmField public val match: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val look_first: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val looks_count: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val look_unexpected: Int = offset(5)
    /** `int32_t` */
    @JvmField public val order: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val is_by_kind: Int = offset(7)
}

/** Where the fields of a `blk_view_info` are. */
public object blk_view_info : RawStruct(53, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val rows_count: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val height: Int = offset(2)
    /** `uint64_t` */
    @JvmField public val scroll_top: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val width: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val scroll_left: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val columns_seen: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val wrap_column: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val is_wrapping_at_width: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val page_size: Int = offset(9)
    /** `uint32_t` */
    @JvmField public val zones_width: Int = offset(10)
    /** `uint32_t` */
    @JvmField public val rows_seen: Int = offset(11)
}

/** Where the fields of a `blk_guide` are. */
public object blk_guide : RawStruct(54) {
    /** `uint32_t` */
    @JvmField public val row: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val kind: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val level: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val is_active: Int = offset(3)
    /** `uint64_t` */
    @JvmField public val x: Int = offset(4)
    /** `uint64_t` */
    @JvmField public val width: Int = offset(5)
}

/** Where the fields of a `blk_guides` are. */
public object blk_guides : RawStruct(55, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val row_first: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val rows_count: Int = offset(3)
    /** `blk_guide *` */
    @JvmField public val guides: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val guides_max: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val guides_count: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val has_more: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val is_guess: Int = offset(8)
}

/** Where the fields of a `blk_letter_width` are. */
public object blk_letter_width : RawStruct(56) {
    /** `uint8_t[32]` */
    @JvmField public val text: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val text_bytes: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val font: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val width: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(4)
}

/** Where the fields of a `blk_hint` are. */
public object blk_hint : RawStruct(57, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val marks: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val start: Int = offset(2)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val is_after: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val stops: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val look: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val width: Int = offset(7)
    /** `blk_piece` */
    @JvmField public val text: Int = offset(8)
}

/** Where the fields of a `blk_zone` are. */
public object blk_zone : RawStruct(58, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val place: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val height: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val min_width: Int = offset(4)
    /** `int32_t` */
    @JvmField public val ordinal: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val look: Int = offset(6)
}

/** Where the fields of a `blk_view_hit` are. */
public object blk_view_hit : RawStruct(59, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val aside: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val place: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val visible: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val row: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val line: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val is_past_row: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val is_past_end: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val is_in_zone: Int = offset(8)
    /** `blk_mark` */
    @JvmField public val zone: Int = offset(9)
}

/** Where the fields of a `blk_view_box` are. */
public object blk_view_box : RawStruct(60, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val left: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val top: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val height: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val row: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(6)
}

/** Where the fields of a `blk_reader_page` are. */
public object blk_reader_page : RawStruct(61, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val rows_before: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val start: Int = offset(2)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(3)
    /** `blk_selection` */
    @JvmField public val selection: Int = offset(4)
    /** `uint64_t` */
    @JvmField public val skipped_start: Int = offset(5)
    /** `uint64_t` */
    @JvmField public val skipped_end: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val is_last_line_empty: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(8)
}

/** Where the fields of a `blk_row_range` are. */
public object blk_row_range : RawStruct(62) {
    /** `uint32_t` */
    @JvmField public val start: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val end: Int = offset(1)
}

/** Where the fields of a `blk_frame_row` are. */
public object blk_frame_row : RawStruct(63) {
    /** `uint64_t` */
    @JvmField public val stamp: Int = offset(0)
    /** `uint64_t` */
    @JvmField public val top: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val height: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val row: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val line: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val row_in_line: Int = offset(5)
    /** `uint64_t` */
    @JvmField public val start_width: Int = offset(6)
    /** `uint64_t` */
    @JvmField public val width_before: Int = offset(7)
    /** `uint64_t` */
    @JvmField public val width: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val text: Int = offset(9)
    /** `uint32_t` */
    @JvmField public val bytes: Int = offset(10)
    /** `uint32_t` */
    @JvmField public val pieces: Int = offset(11)
    /** `uint32_t` */
    @JvmField public val pieces_count: Int = offset(12)
    /** `uint32_t` */
    @JvmField public val decorations: Int = offset(13)
    /** `uint32_t` */
    @JvmField public val decorations_count: Int = offset(14)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(15)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(16)
}

/** Where the fields of a `blk_row_piece` are. */
public object blk_row_piece : RawStruct(64) {
    /** `blk_row_range` */
    @JvmField public val range: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val token: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val looks: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val looks_count: Int = offset(4)
    /** `uint32_t[2]` */
    @JvmField public val given: Int = offset(5)
}

/** Where the fields of a `blk_row_decoration` are. */
public object blk_row_decoration : RawStruct(65) {
    /** `blk_row_range` */
    @JvmField public val range: Int = offset(0)
    /** `blk_decoration` */
    @JvmField public val decoration: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val row_flags: Int = offset(2)
}

/** Where the fields of a `blk_frame_zone` are. */
public object blk_frame_zone : RawStruct(66) {
    /** `blk_mark` */
    @JvmField public val zone: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val look: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val height: Int = offset(2)
    /** `uint64_t` */
    @JvmField public val top: Int = offset(3)
}

/** Where the fields of a `blk_frame_selection` are. */
public object blk_frame_selection : RawStruct(67) {
    /** `uint32_t` */
    @JvmField public val selection: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val row: Int = offset(1)
    /** `blk_row_range` */
    @JvmField public val range: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val row_flags: Int = offset(3)
}

/** Where the fields of a `blk_frame_cursor` are. */
public object blk_frame_cursor : RawStruct(68) {
    /** `uint32_t` */
    @JvmField public val selection: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val row: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val at: Int = offset(2)
}

/** Where the fields of a `blk_frame` are. */
public object blk_frame : RawStruct(69, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val left_out: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val scroll_top: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val scroll_left: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val is_late: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val rows_count: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val text_bytes: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val pieces_count: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val looks_count: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val decorations_count: Int = offset(9)
    /** `uint32_t` */
    @JvmField public val zones_count: Int = offset(10)
    /** `uint32_t` */
    @JvmField public val selections_count: Int = offset(11)
    /** `uint32_t` */
    @JvmField public val cursors_count: Int = offset(12)
    /** `blk_frame_row *` */
    @JvmField public val rows: Int = offset(13)
    /** `uint8_t *` */
    @JvmField public val text: Int = offset(14)
    /** `blk_row_piece *` */
    @JvmField public val pieces: Int = offset(15)
    /** `uint32_t *` */
    @JvmField public val looks: Int = offset(16)
    /** `blk_row_decoration *` */
    @JvmField public val decorations: Int = offset(17)
    /** `blk_frame_zone *` */
    @JvmField public val zones: Int = offset(18)
    /** `blk_frame_selection *` */
    @JvmField public val selections: Int = offset(19)
    /** `blk_frame_cursor *` */
    @JvmField public val cursors: Int = offset(20)
    /** `uint32_t` */
    @JvmField public val widths_left_out: Int = offset(21)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(22)
}

/** Where the fields of a `blk_row_letter` are. */
public object blk_row_letter : RawStruct(70) {
    /** `blk_row_range` */
    @JvmField public val range: Int = offset(0)
    /** `uint64_t` */
    @JvmField public val left: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val right: Int = offset(2)
}

/** Where the fields of a `blk_row_run` are. */
public object blk_row_run : RawStruct(71) {
    /** `blk_row_range` */
    @JvmField public val range: Int = offset(0)
    /** `uint64_t` */
    @JvmField public val left: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val right: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val level: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(4)
}

/** Where the fields of a `blk_row_box` are. */
public object blk_row_box : RawStruct(72) {
    /** `uint64_t` */
    @JvmField public val left: Int = offset(0)
    /** `uint64_t` */
    @JvmField public val right: Int = offset(1)
}

/** Where the fields of a `blk_ruler_part` are. */
public object blk_ruler_part : RawStruct(73) {
    /** `uint32_t` */
    @JvmField public val from: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val to: Int = offset(1)
}

/** Where the fields of a `blk_ruler_mark` are. */
public object blk_ruler_mark : RawStruct(74) {
    /** `blk_ruler_part` */
    @JvmField public val part: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val look: Int = offset(1)
    /** `int32_t` */
    @JvmField public val order: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val lane: Int = offset(3)
}

/** Where the fields of a `blk_finding_looks` are. */
public object blk_finding_looks : RawStruct(75) {
    /** `blk_decoration` */
    @JvmField public val match: Int = offset(0)
    /** `blk_decoration` */
    @JvmField public val current: Int = offset(1)
    /** `blk_decoration` */
    @JvmField public val current_line: Int = offset(2)
    /** `blk_decoration` */
    @JvmField public val scope: Int = offset(3)
}

/** Where the fields of a `blk_finding_options` are. */
public object blk_finding_options : RawStruct(76, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val text_bytes_max: Int = offset(1)
    /** `blk_allocator` */
    @JvmField public val allocator: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val matches_max: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val shown_max: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val scopes_max: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val edits_max: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val written_bytes_max: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val selections_max: Int = offset(8)
    /** `blk_finding_looks` */
    @JvmField public val looks: Int = offset(9)
}

/** Where the fields of a `blk_finding_asked` are. */
public object blk_finding_asked : RawStruct(77, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(1)
    /** `blk_piece` */
    @JvmField public val text: Int = offset(2)
    /** `blk_piece` */
    @JvmField public val replacement: Int = offset(3)
}

/** Where the fields of a `blk_finding_state` are. */
public object blk_finding_state : RawStruct(78, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val count: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val at: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val pattern: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val lines_left: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val left_out: Int = offset(6)
    /** `blk_result` */
    @JvmField public val result: Int = offset(7)
    /** `uint64_t` */
    @JvmField public val missing_bytes: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val undo_forgotten: Int = offset(9)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(10)
}

/** Where the fields of a `blk_document_indents_options` are. */
public object blk_document_indents_options : RawStruct(79, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val lines_max: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val line_bytes_max: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val language: Int = offset(3)
    /** `blk_allocator` */
    @JvmField public val allocator: Int = offset(4)
    /** `blk_document *` */
    @JvmField public val document: Int = offset(5)
    /** `blk_languages *` */
    @JvmField public val languages: Int = offset(6)
    /** `uint64_t` */
    @JvmField public val reserved: Int = offset(7)
}

/** Where the fields of a `blk_document_indents_info` are. */
public object blk_document_indents_info : RawStruct(80, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val lines_known: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val lines_max: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val is_full: Int = offset(3)
}

/** Where the fields of a `blk_folds_options` are. */
public object blk_folds_options : RawStruct(81, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val limit: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val limit_max: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val kept_max: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(5)
    /** `blk_allocator` */
    @JvmField public val allocator: Int = offset(6)
    /** `blk_editor *` */
    @JvmField public val editor: Int = offset(7)
}

/** Where the fields of a `blk_fold_given` are. */
public object blk_fold_given : RawStruct(82) {
    /** `uint32_t` */
    @JvmField public val start_line: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val end_line: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val kind: Int = offset(3)
}

/** Where the fields of a `blk_folds_command` are. */
public object blk_folds_command : RawStruct(83, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val kind: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val levels: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val lines_count: Int = offset(3)
    /** `uint32_t *` */
    @JvmField public val lines: Int = offset(4)
}

/** Where the fields of a `blk_folds_press` are. */
public object blk_folds_press : RawStruct(84, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val line: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val where: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val is_around: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val is_recursive: Int = offset(4)
}

/** Where the fields of a `blk_folds_info` are. */
public object blk_folds_info : RawStruct(85, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val count: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val found: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val left_out: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val hidden_left_out: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val is_stale: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val has_folded_imports: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(7)
    /** `uint64_t` */
    @JvmField public val version: Int = offset(8)
}

/** Where the fields of a `blk_fold` are. */
public object blk_fold : RawStruct(86) {
    /** `uint32_t` */
    @JvmField public val start_line: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val end_line: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val kind: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val source: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val is_collapsed: Int = offset(4)
}

/** Where the fields of a `blk_fold_saved` are. */
public object blk_fold_saved : RawStruct(87) {
    /** `uint32_t` */
    @JvmField public val start_line: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val end_line: Int = offset(1)
    /** `int32_t` */
    @JvmField public val checksum: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val source: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val is_collapsed: Int = offset(4)
}

/** Where the fields of a `blk_unit_range` are. */
public object blk_unit_range : RawStruct(88) {
    /** `uint32_t` */
    @JvmField public val line: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val start: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val line_end: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val end: Int = offset(3)
}

/** Where the fields of a `blk_unit_edit` are. */
public object blk_unit_edit : RawStruct(89) {
    /** `blk_unit_range` */
    @JvmField public val range: Int = offset(0)
    /** `blk_piece` */
    @JvmField public val text: Int = offset(1)
}

/** Where the fields of a `blk_picks_options` are. */
public object blk_picks_options : RawStruct(90, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val picks_max: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val text_bytes_max: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val selection: Int = offset(3)
    /** `blk_allocator` */
    @JvmField public val allocator: Int = offset(4)
    /** `uint64_t` */
    @JvmField public val reserved: Int = offset(5)
}

/** Where the fields of a `blk_pick` are. */
public object blk_pick : RawStruct(91) {
    /** `blk_piece` */
    @JvmField public val key: Int = offset(0)
    /** `blk_piece` */
    @JvmField public val insert: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val kind: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(3)
}

/** Where the fields of a `blk_completion_settings` are. */
public object blk_completion_settings : RawStruct(92, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val quick_plain: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val quick_comments: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val quick_strings: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val snippets: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val focus: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val enter: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val hidden_kinds: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(9)
}

/** Where the fields of a `blk_completion_options` are. */
public object blk_completion_options : RawStruct(93, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val items_max: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val text_bytes_max: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val near_max: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val insert_bytes_max: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val edits_max: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val typed_bytes_max: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val letters_max: Int = offset(7)
    /** `blk_allocator` */
    @JvmField public val allocator: Int = offset(8)
    /** `blk_editor *` */
    @JvmField public val editor: Int = offset(9)
    /** `blk_picks *` */
    @JvmField public val picks: Int = offset(10)
    /** `blk_completion_settings *` */
    @JvmField public val settings: Int = offset(11)
}

/** Where the fields of a `blk_completion_state` are. */
public object blk_completion_state : RawStruct(94, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val seen: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val count: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val selected: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val is_quick: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val is_enter: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val task: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val best: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val left_out: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val others_are_ready: Int = offset(9)
    /** `uint32_t` */
    @JvmField public val request: Int = offset(10)
    /** `uint32_t` */
    @JvmField public val cause: Int = offset(11)
    /** `uint32_t` */
    @JvmField public val letter: Int = offset(12)
    /** `uint32_t` */
    @JvmField public val line: Int = offset(13)
    /** `uint32_t` */
    @JvmField public val unit: Int = offset(14)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(15)
    /** `uint64_t` */
    @JvmField public val sources: Int = offset(16)
}

/** Where the fields of a `blk_proposal` are. */
public object blk_proposal : RawStruct(95) {
    /** `blk_piece` */
    @JvmField public val label: Int = offset(0)
    /** `blk_piece` */
    @JvmField public val filter: Int = offset(1)
    /** `blk_piece` */
    @JvmField public val sort: Int = offset(2)
    /** `blk_piece` */
    @JvmField public val insert: Int = offset(3)
    /** `blk_unit_range` */
    @JvmField public val range_insert: Int = offset(4)
    /** `blk_unit_range` */
    @JvmField public val range_replace: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val kind: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val id: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(9)
}

/** Where the fields of a `blk_completion_list` are. */
public object blk_completion_list : RawStruct(96) {
    /** `uint32_t` */
    @JvmField public val source: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val is_incomplete: Int = offset(1)
    /** `blk_proposal *` */
    @JvmField public val proposals: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val count: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(4)
}

/** Where the fields of a `blk_completion_answer` are. */
public object blk_completion_answer : RawStruct(97, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val request: Int = offset(1)
    /** `blk_completion_list *` */
    @JvmField public val lists: Int = offset(2)
    /** `blk_range *` */
    @JvmField public val blocks: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val lists_count: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val blocks_count: Int = offset(5)
    /** `uint64_t` */
    @JvmField public val reserved: Int = offset(6)
}

/** Where the fields of a `blk_completion_item` are. */
public object blk_completion_item : RawStruct(98) {
    /** `blk_piece` */
    @JvmField public val label: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val id: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val source: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val kind: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(4)
}

/** Where the fields of a `blk_completion_accept` are. */
public object blk_completion_accept : RawStruct(99, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val at: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val edits_count: Int = offset(3)
    /** `blk_unit_edit *` */
    @JvmField public val edits: Int = offset(4)
    /** `blk_snippet *` */
    @JvmField public val values: Int = offset(5)
}

/** Where the fields of a `blk_completion_accepted` are. */
public object blk_completion_accepted : RawStruct(100, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val id: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val source: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val line_needed: Int = offset(3)
    /** `uint64_t` */
    @JvmField public val missing_bytes: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val undo_forgotten: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val is_almost_full: Int = offset(6)
}

/** Where the fields of a `blk_hint_place` are. */
public object blk_hint_place : RawStruct(101, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val is_after: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val start: Int = offset(2)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(3)
}

/** Where the fields of a `blk_hint_label` are. */
public object blk_hint_label : RawStruct(102) {
    /** `blk_piece` */
    @JvmField public val text: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val line: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val hint: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val room: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val shown: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val shown_bytes: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val shown_units: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val pad: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(8)
}

/** Where the fields of a `blk_formatting_options` are. */
public object blk_formatting_options : RawStruct(103, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(1)
    /** `blk_allocator` */
    @JvmField public val allocator: Int = offset(2)
    /** `blk_editor *` */
    @JvmField public val editor: Int = offset(3)
}

/** Where the fields of a `blk_formatting_state` are. */
public object blk_formatting_state : RawStruct(104, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val request: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val cause: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val letter: Int = offset(3)
    /** `uint64_t` */
    @JvmField public val start: Int = offset(4)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(5)
}

/** Where the fields of a `blk_signatures_options` are. */
public object blk_signatures_options : RawStruct(105, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(1)
    /** `blk_allocator` */
    @JvmField public val allocator: Int = offset(2)
    /** `blk_editor *` */
    @JvmField public val editor: Int = offset(3)
}

/** Where the fields of a `blk_signatures_state` are. */
public object blk_signatures_state : RawStruct(106, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val seen: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val count: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val active: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val is_waiting: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val turn: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val request: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val cause: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val letter: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val is_again: Int = offset(9)
    /** `uint32_t` */
    @JvmField public val line: Int = offset(10)
    /** `uint32_t` */
    @JvmField public val unit: Int = offset(11)
}

/** Where the fields of a `blk_suggestions_options` are. */
public object blk_suggestions_options : RawStruct(107, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val mode: Int = offset(1)
    /** `blk_allocator` */
    @JvmField public val allocator: Int = offset(2)
    /** `blk_editor *` */
    @JvmField public val editor: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val count_max: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val text_bytes_max: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val parts_max: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val edits_max: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val proposal_bytes_max: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(9)
}

/** Where the fields of a `blk_suggestion` are. */
public object blk_suggestion : RawStruct(108) {
    /** `uint64_t` */
    @JvmField public val start: Int = offset(0)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(1)
    /** `blk_piece` */
    @JvmField public val text: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val id: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(4)
}

/** Where the fields of a `blk_ghost_part` are. */
public object blk_ghost_part : RawStruct(109) {
    /** `uint64_t` */
    @JvmField public val place: Int = offset(0)
    /** `blk_piece` */
    @JvmField public val text: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val is_further: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(3)
}

/** Where the fields of a `blk_suggestions_state` are. */
public object blk_suggestions_state : RawStruct(110, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val count: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val index: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val id: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val parts_count: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(5)
    /** `blk_ghost_part *` */
    @JvmField public val parts: Int = offset(6)
}

/** Where the fields of a `blk_next_edit_options` are. */
public object blk_next_edit_options : RawStruct(111, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(1)
    /** `blk_allocator` */
    @JvmField public val allocator: Int = offset(2)
    /** `blk_editor *` */
    @JvmField public val editor: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val pieces_max: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val text_bytes_max: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val lines_max: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val reserved_more: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val boxes_max: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val lines_bytes_max: Int = offset(9)
}

/** Where the fields of a `blk_next_edit_state` are. */
public object blk_next_edit_state : RawStruct(112, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val pieces_count: Int = offset(1)
    /** `blk_edit *` */
    @JvmField public val pieces: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val is_near: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val is_typed: Int = offset(4)
}

/** Where the fields of a `blk_offer` are. */
public object blk_offer : RawStruct(113, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(1)
    /** `blk_suggestion` */
    @JvmField public val edit: Int = offset(2)
    /** `uint64_t` */
    @JvmField public val label: Int = offset(3)
}

/** Where the fields of a `blk_next_edit_box` are. */
public object blk_next_edit_box : RawStruct(114) {
    /** `uint64_t` */
    @JvmField public val top: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val left: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val width: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val height: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val kind: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val text: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val text_bytes: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val colours_first: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val colours_count: Int = offset(8)
}

/** Where the fields of a `blk_next_edit_colour` are. */
public object blk_next_edit_colour : RawStruct(115) {
    /** `uint32_t` */
    @JvmField public val end: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val type: Int = offset(1)
}

/** Where the fields of a `blk_next_edit_shown` are. */
public object blk_next_edit_shown : RawStruct(116, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val way: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val room_place: Int = offset(2)
    /** `blk_next_edit_box *` */
    @JvmField public val boxes: Int = offset(3)
    /** `uint8_t *` */
    @JvmField public val text: Int = offset(4)
    /** `blk_next_edit_colour *` */
    @JvmField public val colours: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val boxes_count: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val left_out: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val room_line: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val room_height: Int = offset(9)
    /** `uint32_t` */
    @JvmField public val room_width: Int = offset(10)
    /** `uint32_t` */
    @JvmField public val line: Int = offset(11)
    /** `uint32_t` */
    @JvmField public val side: Int = offset(12)
    /** `uint32_t` */
    @JvmField public val is_first: Int = offset(13)
}

/** Where the fields of a `blk_next_edit_end` are. */
public object blk_next_edit_end : RawStruct(117, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val id: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val ending: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val way: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val is_typed_over: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val next: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val lost: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(7)
}

/** Where the fields of a `blk_rename_guess` are. */
public object blk_rename_guess : RawStruct(118, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val names_count: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val place: Int = offset(2)
    /** `blk_piece` */
    @JvmField public val name_old: Int = offset(3)
    /** `blk_piece` */
    @JvmField public val name_new: Int = offset(4)
    /** `blk_edit *` */
    @JvmField public val names: Int = offset(5)
    /** `blk_edit *` */
    @JvmField public val others: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val others_count: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(8)
}

/** Where the fields of a `blk_echoes_options` are. */
public object blk_echoes_options : RawStruct(119, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val text_bytes_max: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val matches_max: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(3)
    /** `blk_allocator` */
    @JvmField public val allocator: Int = offset(4)
    /** `blk_decoration[3]` */
    @JvmField public val looks: Int = offset(5)
}

/** Where the fields of a `blk_echo` are. */
public object blk_echo : RawStruct(120) {
    /** `blk_range` */
    @JvmField public val range: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val kind: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(2)
}

/** Where the fields of a `blk_diff_options` are. */
public object blk_diff_options : RawStruct(121, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val lines_max: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val text_bytes_max: Int = offset(2)
    /** `blk_allocator` */
    @JvmField public val allocator: Int = offset(3)
}

/** Where the fields of a `blk_diff_question` are. */
public object blk_diff_question : RawStruct(122, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(1)
    /** `blk_text *` */
    @JvmField public val original: Int = offset(2)
    /** `blk_text *` */
    @JvmField public val modified: Int = offset(3)
    /** `uint64_t` */
    @JvmField public val steps_max: Int = offset(4)
}

/** Where the fields of a `blk_diff_info` are. */
public object blk_diff_info : RawStruct(123, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val changes_count: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val moves_count: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val is_late: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val is_coarse: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val lacks_moves: Int = offset(5)
}

/** Where the fields of a `blk_diff_lines` are. */
public object blk_diff_lines : RawStruct(124) {
    /** `blk_line_range` */
    @JvmField public val original: Int = offset(0)
    /** `blk_line_range` */
    @JvmField public val modified: Int = offset(1)
}

/** Where the fields of a `blk_diff_change` are. */
public object blk_diff_change : RawStruct(125) {
    /** `blk_diff_lines` */
    @JvmField public val lines: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val parts_first: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val parts_count: Int = offset(2)
}

/** Where the fields of a `blk_diff_part` are. */
public object blk_diff_part : RawStruct(126) {
    /** `blk_range` */
    @JvmField public val original: Int = offset(0)
    /** `blk_range` */
    @JvmField public val modified: Int = offset(1)
}

/** Where the fields of a `blk_diff_move` are. */
public object blk_diff_move : RawStruct(127) {
    /** `blk_diff_lines` */
    @JvmField public val lines: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val changes_first: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val changes_count: Int = offset(2)
}

/** Where the fields of a `blk_smaller_options` are. */
public object blk_smaller_options : RawStruct(128, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val letters_max: Int = offset(1)
    /** `blk_allocator` */
    @JvmField public val allocator: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val edits_max: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val text_bytes_max: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val rounds_max: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(6)
}

/** Where the fields of a `blk_smaller_question` are. */
public object blk_smaller_question : RawStruct(129, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(1)
    /** `blk_edit *` */
    @JvmField public val edits: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val count: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(4)
    /** `uint64_t` */
    @JvmField public val steps_max: Int = offset(5)
}

/** Where the fields of a `blk_smaller_answer` are. */
public object blk_smaller_answer : RawStruct(130, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val count: Int = offset(1)
    /** `blk_edit *` */
    @JvmField public val edits: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val is_coarse: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(4)
}

/** Where the fields of a `blk_symbol` are. */
public object blk_symbol : RawStruct(131) {
    /** `uint64_t` */
    @JvmField public val start: Int = offset(0)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val depth: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val parent: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val marks: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val severity: Int = offset(5)
}

/** Where the fields of a `blk_outline_mark` are. */
public object blk_outline_mark : RawStruct(132) {
    /** `uint64_t` */
    @JvmField public val start: Int = offset(0)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val reach: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val severity: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val symbol: Int = offset(4)
}

/** Where the fields of a `blk_problem` are. */
public object blk_problem : RawStruct(133) {
    /** `uint64_t` */
    @JvmField public val start: Int = offset(0)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val file: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val severity: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val id: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(5)
}

/** Where the fields of a `blk_problems_question` are. */
public object blk_problems_question : RawStruct(134) {
    /** `uint64_t` */
    @JvmField public val place: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val file: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val current: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val is_next: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(4)
}

/** Where the fields of a `blk_reference` are. */
public object blk_reference : RawStruct(135) {
    /** `blk_piece` */
    @JvmField public val file: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val line: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val unit: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val line_end: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val unit_end: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val id: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(6)
}

/** Where the fields of a `blk_action` are. */
public object blk_action : RawStruct(136) {
    /** `blk_piece` */
    @JvmField public val kind: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val id: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(2)
}

/** Where the fields of a `blk_actions_filter` are. */
public object blk_actions_filter : RawStruct(137, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(1)
    /** `blk_piece` */
    @JvmField public val include: Int = offset(2)
    /** `blk_piece *` */
    @JvmField public val excludes: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val excludes_count: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(5)
}

/** Where the fields of a `blk_actions_info` are. */
public object blk_actions_info : RawStruct(138) {
    /** `uint32_t` */
    @JvmField public val count: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val good: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val has_fix: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val has_ai: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val is_all_ai: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(5)
}

/** Where the fields of a `blk_headings_options` are. */
public object blk_headings_options : RawStruct(139, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(1)
    /** `blk_allocator` */
    @JvmField public val allocator: Int = offset(2)
    /** `blk_piece` */
    @JvmField public val pattern: Int = offset(3)
}

/** Where the fields of a `blk_heading` are. */
public object blk_heading : RawStruct(140) {
    /** `blk_range` */
    @JvmField public val range: Int = offset(0)
    /** `blk_range` */
    @JvmField public val label: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val has_line: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val is_mark: Int = offset(3)
}

/** Where the fields of a `blk_lookalike_options` are. */
public object blk_lookalike_options : RawStruct(141, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val kinds: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val languages: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val allowed_count: Int = offset(3)
    /** `uint32_t *` */
    @JvmField public val allowed: Int = offset(4)
}

/** Where the fields of a `blk_tint` are. */
public object blk_tint : RawStruct(142) {
    /** `uint8_t` */
    @JvmField public val red: Int = offset(0)
    /** `uint8_t` */
    @JvmField public val green: Int = offset(1)
    /** `uint8_t` */
    @JvmField public val blue: Int = offset(2)
    /** `uint8_t` */
    @JvmField public val reserved: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val alpha: Int = offset(4)
}

/** Where the fields of a `blk_scan` are. */
public object blk_scan : RawStruct(143, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val what: Int = offset(1)
    /** `uint32_t[8]` */
    @JvmField public val inside: Int = offset(2)
}

/** Where the fields of a `blk_scan_found` are. */
public object blk_scan_found : RawStruct(144) {
    /** `blk_range` */
    @JvmField public val range: Int = offset(0)
    /** `blk_tint` */
    @JvmField public val tint: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val lookalike: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val looks_like: Int = offset(3)
}

/** Where the fields of a `blk_sticky_options` are. */
public object blk_sticky_options : RawStruct(145, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val lines_max: Int = offset(1)
    /** `blk_allocator` */
    @JvmField public val allocator: Int = offset(2)
    /** `blk_view *` */
    @JvmField public val view: Int = offset(3)
}

/** Where the fields of a `blk_pattern_before` are. */
public object blk_pattern_before : RawStruct(146) {
    /** `blk_piece` */
    @JvmField public val text: Int = offset(0)
    /** `uint64_t` */
    @JvmField public val start: Int = offset(1)
}

/** Where the fields of a `blk_large_options` are. */
public object blk_large_options : RawStruct(147, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val window_bytes: Int = offset(1)
    /** `blk_allocator` */
    @JvmField public val allocator: Int = offset(2)
    /** `blk_large_read` */
    @JvmField public val read: Int = offset(3)
    /** `void *` */
    @JvmField public val read_context: Int = offset(4)
    /** `uint64_t` */
    @JvmField public val file_bytes: Int = offset(5)
    /** `uint64_t` */
    @JvmField public val file_bytes_max: Int = offset(6)
    /** `uint64_t` */
    @JvmField public val edited_bytes_max: Int = offset(7)
    /** `uint64_t` */
    @JvmField public val undo_bytes_max: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val anchors_max: Int = offset(9)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(10)
}

/** Where the fields of a `blk_large_info` are. */
public object blk_large_info : RawStruct(148, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val newline: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val bytes: Int = offset(2)
    /** `uint64_t` */
    @JvmField public val lines: Int = offset(3)
    /** `uint64_t` */
    @JvmField public val counted_bytes: Int = offset(4)
    /** `uint64_t` */
    @JvmField public val window_start: Int = offset(5)
    /** `uint64_t` */
    @JvmField public val window_end: Int = offset(6)
    /** `uint64_t` */
    @JvmField public val reserved_bytes: Int = offset(7)
    /** `uint64_t` */
    @JvmField public val edits: Int = offset(8)
    /** `uint64_t` */
    @JvmField public val edited_bytes_left: Int = offset(9)
    /** `uint8_t` */
    @JvmField public val has_mark: Int = offset(10)
    /** `uint8_t` */
    @JvmField public val has_invalid: Int = offset(11)
    /** `uint8_t` */
    @JvmField public val can_undo: Int = offset(12)
    /** `uint8_t` */
    @JvmField public val can_redo: Int = offset(13)
    /** `uint8_t` */
    @JvmField public val newline_mixed: Int = offset(14)
    /** `uint8_t[3]` */
    @JvmField public val reserved: Int = offset(15)
}

/** Where the fields of a `blk_large_place_info` are. */
public object blk_large_place_info : RawStruct(149, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val is_line_known: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val byte: Int = offset(2)
    /** `uint64_t` */
    @JvmField public val line: Int = offset(3)
}

/** Where the fields of a `blk_large_undone` are. */
public object blk_large_undone : RawStruct(150, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val is_more: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val start: Int = offset(2)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(3)
}

/** Where the fields of a `blk_large_erased` are. */
public object blk_large_erased : RawStruct(151, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val has_changed: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val start: Int = offset(2)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(3)
    /** `uint64_t` */
    @JvmField public val reserved: Int = offset(4)
}

/** Where the fields of a `blk_large_find_options` are. */
public object blk_large_find_options : RawStruct(152, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(1)
    /** `uint8_t *` */
    @JvmField public val pattern: Int = offset(2)
    /** `uint64_t` */
    @JvmField public val pattern_bytes: Int = offset(3)
    /** `uint8_t *` */
    @JvmField public val separators: Int = offset(4)
    /** `uint64_t` */
    @JvmField public val separators_bytes: Int = offset(5)
    /** `uint64_t` */
    @JvmField public val from: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val pages: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(8)
}

/** Where the fields of a `blk_large_found` are. */
public object blk_large_found : RawStruct(153, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val text_bytes: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val start: Int = offset(2)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(3)
    /** `uint64_t` */
    @JvmField public val next: Int = offset(4)
    /** `uint64_t` */
    @JvmField public val reserved: Int = offset(5)
}

/** Where the fields of a `blk_large_replaced` are. */
public object blk_large_replaced : RawStruct(154, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val has_changed: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val next: Int = offset(2)
    /** `uint64_t` */
    @JvmField public val count: Int = offset(3)
    /** `uint64_t` */
    @JvmField public val skipped: Int = offset(4)
    /** `uint64_t` */
    @JvmField public val reserved: Int = offset(5)
}

/** Where the fields of a `blk_large_page` are. */
public object blk_large_page : RawStruct(155, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val number: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val age: Int = offset(3)
    /** `uint64_t` */
    @JvmField public val from: Int = offset(4)
    /** `uint64_t` */
    @JvmField public val to: Int = offset(5)
    /** `uint64_t` */
    @JvmField public val read_from: Int = offset(6)
    /** `uint64_t` */
    @JvmField public val read_to: Int = offset(7)
    /** `uint64_t` */
    @JvmField public val next: Int = offset(8)
}

/** Where the fields of a `blk_large_counts` are. */
public object blk_large_counts : RawStruct(156, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val lines: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val sum: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val number: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val age: Int = offset(5)
    /** `uint64_t` */
    @JvmField public val from: Int = offset(6)
    /** `uint64_t` */
    @JvmField public val to: Int = offset(7)
}

/** Where the fields of a `blk_lsp_options` are. */
public object blk_lsp_options : RawStruct(157, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val message_bytes_max: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val values_max: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val out_bytes_max: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val requests_max: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val registrations_max: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val documents_max: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val notebooks_max: Int = offset(7)
    /** `blk_allocator` */
    @JvmField public val allocator: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(9)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(10)
}

/** Where the fields of a `blk_lsp_event` are. */
public object blk_lsp_event : RawStruct(158, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val kind: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val method: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val request: Int = offset(3)
    /** `uint64_t` */
    @JvmField public val tag: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val value: Int = offset(5)
    /** `int32_t` */
    @JvmField public val code: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val document: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val version: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val is_old: Int = offset(9)
    /** `uint32_t` */
    @JvmField public val is_own_code: Int = offset(10)
    /** `blk_piece` */
    @JvmField public val message: Int = offset(11)
}

/** Where the fields of a `blk_lsp_start` are. */
public object blk_lsp_start : RawStruct(159, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(1)
    /** `int64_t` */
    @JvmField public val process: Int = offset(2)
    /** `blk_piece` */
    @JvmField public val name: Int = offset(3)
    /** `blk_piece` */
    @JvmField public val version: Int = offset(4)
    /** `blk_piece` */
    @JvmField public val folder: Int = offset(5)
    /** `blk_piece` */
    @JvmField public val folder_name: Int = offset(6)
    /** `blk_piece` */
    @JvmField public val options_json: Int = offset(7)
    /** `blk_piece` */
    @JvmField public val locale: Int = offset(8)
    /** `blk_piece` */
    @JvmField public val experimental_json: Int = offset(9)
}

/** Where the fields of a `blk_lsp_cell` are. */
public object blk_lsp_cell : RawStruct(160) {
    /** `blk_document *` */
    @JvmField public val document: Int = offset(0)
    /** `blk_piece` */
    @JvmField public val address: Int = offset(1)
    /** `blk_piece` */
    @JvmField public val language: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val kind: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val number: Int = offset(4)
}

/** Where the fields of a `blk_lsp_notebook` are. */
public object blk_lsp_notebook : RawStruct(161, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val cells_count: Int = offset(1)
    /** `blk_lsp_cell *` */
    @JvmField public val cells: Int = offset(2)
    /** `blk_piece` */
    @JvmField public val address: Int = offset(3)
    /** `blk_piece` */
    @JvmField public val type: Int = offset(4)
}

/** Where the fields of a `blk_lsp_cells_change` are. */
public object blk_lsp_cells_change : RawStruct(162, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val notebook: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val first: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val removed: Int = offset(3)
    /** `blk_lsp_cell *` */
    @JvmField public val cells: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val cells_count: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(6)
}

/** Where the fields of a `blk_lsp_question` are. */
public object blk_lsp_question : RawStruct(163, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val method: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val document: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val tab_size: Int = offset(3)
    /** `uint64_t` */
    @JvmField public val start: Int = offset(4)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(5)
    /** `blk_range *` */
    @JvmField public val ranges: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val ranges_count: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val uses_tabs: Int = offset(8)
    /** `blk_piece` */
    @JvmField public val text: Int = offset(9)
    /** `blk_piece` */
    @JvmField public val json: Int = offset(10)
    /** `uint64_t` */
    @JvmField public val tag: Int = offset(11)
}

/** Where the fields of a `blk_lsp_value` are. */
public object blk_lsp_value : RawStruct(164, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val kind: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val count: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val first: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val next: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(5)
    /** `blk_piece` */
    @JvmField public val text: Int = offset(6)
}

/** Where the fields of a `blk_lsp_answer` are. */
public object blk_lsp_answer : RawStruct(165) {
    /** `blk_lsp *` */
    @JvmField public val lsp: Int = offset(0)
    /** `blk_text *` */
    @JvmField public val text: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val place: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val value: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(4)
}

/** Where the fields of a `blk_lsp_item` are. */
public object blk_lsp_item : RawStruct(166) {
    /** `uint64_t` */
    @JvmField public val start: Int = offset(0)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val value: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val kind: Int = offset(3)
}

/** Where the fields of a `blk_lsp_file_edit` are. */
public object blk_lsp_file_edit : RawStruct(167) {
    /** `blk_piece` */
    @JvmField public val address: Int = offset(0)
    /** `blk_piece` */
    @JvmField public val address_new: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val kind: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val document: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val is_old: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val edits: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(7)
}

/** Where the fields of a `blk_lsp_signatures` are. */
public object blk_lsp_signatures : RawStruct(168, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val count: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val active: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val signature: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val parameter: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(5)
}

/** Where the fields of a `blk_together_limits` are. */
public object blk_together_limits : RawStruct(169, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val runs_max: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val edits_max: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val kept_bytes_max: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val inbox_bytes_max: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val messages_max: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val writes_max: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val people_max: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val present_max: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val selections_max: Int = offset(9)
}

/** Where the fields of a `blk_together_options` are. */
public object blk_together_options : RawStruct(170, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(1)
    /** `blk_allocator` */
    @JvmField public val allocator: Int = offset(2)
    /** `blk_document *` */
    @JvmField public val document: Int = offset(3)
    /** `blk_together_limits *` */
    @JvmField public val limits: Int = offset(4)
    /** `uint64_t` */
    @JvmField public val session: Int = offset(5)
    /** `uint64_t` */
    @JvmField public val person: Int = offset(6)
}

/** Where the fields of a `blk_together_info` are. */
public object blk_together_info : RawStruct(171, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val full: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val runs: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val runs_max: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val edits: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val edits_max: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val kept_bytes: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val kept_bytes_max: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val inbox_bytes: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val inbox_bytes_max: Int = offset(9)
    /** `uint32_t` */
    @JvmField public val messages: Int = offset(10)
    /** `uint32_t` */
    @JvmField public val messages_max: Int = offset(11)
    /** `uint32_t` */
    @JvmField public val people: Int = offset(12)
    /** `uint32_t` */
    @JvmField public val people_max: Int = offset(13)
    /** `uint32_t` */
    @JvmField public val present: Int = offset(14)
    /** `uint32_t` */
    @JvmField public val present_max: Int = offset(15)
    /** `uint32_t` */
    @JvmField public val has_unsent: Int = offset(16)
    /** `uint32_t` */
    @JvmField public val has_unseen: Int = offset(17)
    /** `uint64_t` */
    @JvmField public val reserved_bytes: Int = offset(18)
    /** `uint32_t` */
    @JvmField public val newline: Int = offset(19)
    /** `uint32_t` */
    @JvmField public val has_mark: Int = offset(20)
    /** `uint32_t` */
    @JvmField public val writes_max: Int = offset(21)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(22)
}

/** Where the fields of a `blk_together_answer` are. */
public object blk_together_answer : RawStruct(172, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val is_more: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val waiting: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val full: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val tag: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val changed: Int = offset(5)
    /** `uint64_t` */
    @JvmField public val missing_bytes: Int = offset(6)
}

/** Where the fields of a `blk_together_cursors` are. */
public object blk_together_cursors : RawStruct(173, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val count: Int = offset(1)
    /** `blk_selection *` */
    @JvmField public val selections: Int = offset(2)
    /** `uint8_t *` */
    @JvmField public val name: Int = offset(3)
    /** `uint64_t` */
    @JvmField public val name_bytes: Int = offset(4)
}

/** Where the fields of a `blk_together_present` are. */
public object blk_together_present : RawStruct(174, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val name_bytes: Int = offset(1)
    /** `uint64_t` */
    @JvmField public val person: Int = offset(2)
    /** `uint8_t *` */
    @JvmField public val name: Int = offset(3)
    /** `uint64_t` */
    @JvmField public val selections: Int = offset(4)
}

/** Where the fields of a `blk_vim_options` are. */
public object blk_vim_options : RawStruct(175, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val work_bytes_max: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val text_bytes_max: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val keys_max: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val repeat_keys_max: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val mappings_max: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val mapping_keys_max: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val insert_bytes_max: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val block_rows_max: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val windows_max: Int = offset(9)
    /** `uint32_t` */
    @JvmField public val events_max: Int = offset(10)
    /** `uint32_t` */
    @JvmField public val event_bytes_max: Int = offset(11)
    /** `uint32_t` */
    @JvmField public val actions_max: Int = offset(12)
    /** `uint32_t` */
    @JvmField public val commands_max: Int = offset(13)
    /** `uint32_t` */
    @JvmField public val history_bytes_max: Int = offset(14)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(15)
    /** `blk_allocator` */
    @JvmField public val allocator: Int = offset(16)
}

/** Where the fields of a `blk_vim_state` are. */
public object blk_vim_state : RawStruct(176, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val mode: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val cursor_shape: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(3)
    /** `uint64_t` */
    @JvmField public val cursor: Int = offset(4)
    /** `uint64_t` */
    @JvmField public val anchor: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val recording: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val find_letter: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val line_kind: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val line_cursor: Int = offset(9)
    /** `blk_piece` */
    @JvmField public val line: Int = offset(10)
    /** `blk_piece` */
    @JvmField public val question: Int = offset(11)
    /** `blk_piece` */
    @JvmField public val keys: Int = offset(12)
    /** `blk_piece` */
    @JvmField public val message: Int = offset(13)
    /** `uint32_t` */
    @JvmField public val message_level: Int = offset(14)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(15)
    /** `uint64_t` */
    @JvmField public val missing_bytes: Int = offset(16)
}

/** Where the fields of a `blk_vim_match` are. */
public object blk_vim_match : RawStruct(177) {
    /** `uint64_t` */
    @JvmField public val start: Int = offset(0)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val is_current: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(3)
}

/** Where the fields of a `blk_vim_event` are. */
public object blk_vim_event : RawStruct(178, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val kind: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val window_number: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val request: Int = offset(3)
    /** `uint32_t` */
    @JvmField public val request_number: Int = offset(4)
    /** `uint32_t` */
    @JvmField public val flags: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val count: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val reg: Int = offset(7)
    /** `uint32_t` */
    @JvmField public val letter: Int = offset(8)
    /** `uint32_t` */
    @JvmField public val level: Int = offset(9)
    /** `uint32_t` */
    @JvmField public val text_kind: Int = offset(10)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(11)
    /** `uint64_t` */
    @JvmField public val start: Int = offset(12)
    /** `uint64_t` */
    @JvmField public val end: Int = offset(13)
    /** `uint64_t` */
    @JvmField public val line_first: Int = offset(14)
    /** `uint64_t` */
    @JvmField public val line_last: Int = offset(15)
    /** `blk_piece` */
    @JvmField public val name: Int = offset(16)
    /** `blk_piece` */
    @JvmField public val text: Int = offset(17)
    /** `uint64_t` */
    @JvmField public val missing_bytes: Int = offset(18)
    /** `uint64_t` */
    @JvmField public val column: Int = offset(19)
}

/** Where the fields of a `blk_vim_reply` are. */
public object blk_vim_reply : RawStruct(179, hasSize = true) {
    /** `uint32_t` */
    @JvmField public val size: Int = offset(0)
    /** `uint32_t` */
    @JvmField public val is_failed: Int = offset(1)
    /** `uint32_t` */
    @JvmField public val text_kind: Int = offset(2)
    /** `uint32_t` */
    @JvmField public val reserved: Int = offset(3)
    /** `blk_piece` */
    @JvmField public val text: Int = offset(4)
    /** `blk_piece` */
    @JvmField public val message: Int = offset(5)
    /** `uint32_t` */
    @JvmField public val window_number: Int = offset(6)
    /** `uint32_t` */
    @JvmField public val reserved_more: Int = offset(7)
}

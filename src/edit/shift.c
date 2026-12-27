#include "edit/shift.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/columns.h"
#include "edit/counted.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/executor.h"
#include "edit/indent.h"
#include "edit/moves.h"
#include "edit/tokens.h"
#include "edit/typing.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "text/anchors.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/letters.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// What the last line needed. The cursors of one line all write the same indentation, and only the
// edit of one of them stays.
typedef struct shift_last {
    const uint8_t *text; // The indentation that was written last, or NULL for none.
    uint32_t size;
    uint32_t shown; // Where the text of its line was.
    // The last answer of `shift_extra`. No line is the first one, which has nothing above.
    uint32_t line;
    uint32_t before;
    uint32_t extra;
    uint32_t next; // The first line that no selection has shifted yet.
} shift_last;

// One `ShiftCommand`.
typedef struct shift {
    bk_editor *editor;
    const bk_moves *moves;
    shift_last *last;
    bk_selection selection;
    bk_spot first;
    bool is_less;       // `isUnshift`.
    bool indents_empty; // `shouldIndentEmptyLines`: the selection is on one line.
    bool start_stays;   // `_selectionStartColumnStaysPut`.
    bool is_shifted;    // Another selection that has this line shifts it.
    uint32_t end;       // Where the indentation that changes in the last line ends.
} shift;

// `ShiftCommand.shiftIndent` and `unshiftIndent`: the indentation that puts the text at the next
// stop, or at the one before, as spaces or as tabs. Writes it to `to` if it is not NULL.
static uint32_t shift_text(
    const bk_editor_settings *settings, uint32_t shown, bool is_less, uint8_t *to) {
    BK_ASSERT(settings->tab_size > 0);
    BK_ASSERT(settings->indent_size > 0);
    const bool is_spaces = settings->is_inserting_spaces;
    const uint32_t size = is_spaces ? settings->indent_size : settings->tab_size;
    const uint32_t stop = is_less ? bk_columns_tab_before(shown, size)
                                  : bk_columns_tab_after(shown, size);
    const uint32_t count = is_spaces ? stop : stop / size;
    if (to != NULL) {
        for (uint32_t at = 0; at < count; at += 1) to[at] = is_spaces ? ' ' : '\t';
    }
    return count;
}

static uint32_t shift_line_start(const bk_moves *moves, bk_line line) {
    BK_ASSERT(line.at < bk_line_count(moves->reader));
    const uint64_t start = bk_moves_base(moves, line);
    BK_ASSERT(start <= UINT32_MAX);
    return (uint32_t)start;
}

// `/^\s*$/` of the line.
static bool shift_is_blank(const bk_moves *moves, bk_line line) {
    // The cursors of the line remember where the spaces and the tabs end.
    const uint32_t first = bk_moves_first_text(moves, line);
    if (first == UINT32_MAX) return true;
    const uint32_t end = shift_line_start(moves, line) + bk_moves_line_bytes(moves, line);
    bk_letters letters = bk_moves_letters(moves, (bk_spot){line, first});
    while (letters.place.at < end) {
        uint32_t point = 0;
        const bool has_point = bk_letters_next(&letters, &point);
        BK_ASSERT(has_point);
        if (!bk_indent_is_space(point)) return false;
    }
    BK_ASSERT(letters.place.at == end);
    return true;
}

// `lineText.startsWith(text)`.
static bool shift_starts_with(const bk_moves *moves, bk_line line, bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    const uint32_t start = shift_line_start(moves, line);
    if (text.size > bk_moves_line_bytes(moves, line)) return false;
    bk_letters letters = bk_letters_open(moves->reader, (bk_byte){start});
    uint32_t at = 0;
    while (at < text.size) {
        const uint32_t bytes = bk_utf8_letter_bytes(&text.text[at], text.size - at);
        uint32_t point = 0;
        if (bytes == 0 || !bk_letters_next(&letters, &point)) return false;
        if (point != bk_utf8_point(&text.text[at])) return false;
        at += bytes;
    }
    BK_ASSERT(at == text.size);
    return true;
}

// The byte at a column of the indentation of a line, which is a space or a tab.
static uint32_t shift_blank_at(const bk_moves *moves, bk_line line, uint32_t column) {
    BK_ASSERT(column < bk_moves_line_bytes(moves, line));
    bk_letters letters = bk_moves_letters(moves, (bk_spot){line, column});
    uint32_t point = 0;
    const bool has_point = bk_letters_next(&letters, &point);
    BK_ASSERT(has_point);
    return point;
}

// The spaces that Enter after the line above writes, which are not part of the indentation of a
// line that is off its stops: a rule that continues a comment, say. `before` is what the line
// before this one had.
static uint32_t shift_extra_find(const shift *self, bk_line line, uint32_t blank, uint32_t before) {
    BK_ASSERT(line.at > 0);
    const bk_editor_settings *settings = &self->editor->settings;
    const uint32_t shown = bk_moves_visible(self->moves, (bk_spot){line, blank});
    if (shown % settings->indent_size == 0) return 0;
    // `isCheapToTokenize` of the line above, which Monaco would not colour.
    if (!bk_tokens_ask_ready(&self->editor->ask, line.at - 1U)) return 0;
    bk_enter enter;
    if (!bk_indent_enter_after(self->editor, self->moves, (bk_line){line.at - 1U}, &enter)) {
        return 0;
    }
    uint32_t extra = before;
    const bk_name append = bk_names_at(&self->editor->languages->names, enter.append);
    // `getEnterAction` writes a tab first for these, and a tab is no space.
    const bool has_tab = enter.action == BK_INDENT_MORE ||
                         (append.size == 0 && enter.action == BK_INDENT_BLOCK);
    for (uint32_t at = 0; !has_tab && at < append.size && extra < settings->indent_size; at += 1) {
        if (append.text[at] != ' ') break;
        extra += 1;
    }
    extra = enter.remove < extra ? extra - enter.remove : 0;
    BK_ASSERT(extra <= before + settings->indent_size);
    return extra;
}

// The same, asked once for all the cursors of a line: the answer reads the line above.
static uint32_t shift_extra(shift *self, bk_line line, uint32_t blank, uint32_t before) {
    shift_last *last = self->last;
    BK_ASSERT(line.at > 0);
    BK_ASSERT(last != NULL);
    if (last->line == line.at && last->before == before) return last->extra;
    last->line = line.at;
    last->before = before;
    last->extra = shift_extra_find(self, line, blank, before);
    return last->extra;
}

static void shift_add(
    shift *self, bk_line line, uint32_t end, const uint8_t *text, uint32_t bytes) {
    BK_ASSERT(text != NULL || bytes == 0);
    BK_ASSERT(end <= bk_moves_line_bytes(self->moves, line));
    const bk_spot start = {line, 0};
    const bk_selection range = {.anchor = start, .place = {line, end}};
    bk_executor_add(&self->editor->executor, self->moves->reader, range, text, bytes, false);
}

// The indentation of a line whose text is at the column `shown`, and its bytes. NULL for none, or
// if there is no room.
static const uint8_t *shift_write(shift *self, uint32_t shown, uint32_t *size) {
    const bk_editor_settings *settings = &self->editor->settings;
    shift_last *last = self->last;
    BK_ASSERT(last->text != NULL || last->size == 0);
    *size = shift_text(settings, shown, self->is_less, NULL);
    if (*size == 0) return NULL;
    // The commands of one executor all go to the same side.
    if (last->text != NULL && last->shown == shown) {
        BK_ASSERT(last->size == *size);
        return last->text;
    }
    uint8_t *written = bk_executor_text(&self->editor->executor, *size);
    if (written == NULL) return NULL;
    (void)shift_text(settings, shown, self->is_less, written);
    last->text = written;
    last->size = *size;
    last->shown = shown;
    return written;
}

// A line with stops for the indentation: it goes to the next stop, or to the one before. Answers
// the spaces that it left out of its indentation.
static uint32_t shift_line_stops(shift *self, bk_line line, uint32_t before) {
    const uint32_t bytes = bk_moves_line_bytes(self->moves, line);
    const uint32_t text = bk_moves_first_text(self->moves, line);
    BK_ASSERT(text == UINT32_MAX || text < bytes);
    BK_ASSERT(line.at >= self->first.line.at);
    if (self->is_less && (bytes == 0 || text == 0)) return 0;
    if (!self->indents_empty && !self->is_less && bytes == 0) return 0;
    uint32_t blank = text == UINT32_MAX ? bytes : text;
    uint32_t extra = 0;
    if (line.at > 0) {
        extra = shift_extra(self, line, blank, before);
        for (uint32_t taken = 0; taken < extra; taken += 1) {
            if (blank == 0 || shift_blank_at(self->moves, line, blank - 1U) != ' ') break;
            blank -= 1;
        }
    }
    if (self->is_less && blank == 0) return extra;
    self->end = blank;
    if (!self->is_shifted) {
        const uint32_t shown = bk_moves_visible(self->moves, (bk_spot){line, blank});
        uint32_t size = 0;
        const uint8_t *written = shift_write(self, shown, &size);
        if (size > 0 && written == NULL) return extra;
        shift_add(self, line, blank, written, size);
    }
    if (line.at == self->first.line.at && !bk_selection_is_empty(&self->selection)) {
        self->start_stays = self->first.column <= blank;
    }
    return extra;
}

// A line without stops: one indentation more at its start, or one less, or a tab less.
static void shift_line_plain(shift *self, bk_line line) {
    static const uint8_t tab[] = "\t";
    self->end = 0;
    const uint32_t bytes = bk_moves_line_bytes(self->moves, line);
    const uint32_t text = bk_moves_first_text(self->moves, line);
    BK_ASSERT(text == UINT32_MAX || text < bytes);
    BK_ASSERT(!self->editor->settings.is_using_tab_stops);
    if (self->is_less && (bytes == 0 || text == 0)) return;
    if (!self->indents_empty && !self->is_less && bytes == 0) return;
    const bk_editor_settings *settings = &self->editor->settings;
    if (self->is_less) {
        const uint32_t blank = text == UINT32_MAX ? bytes : text;
        uint32_t end = blank < settings->indent_size ? blank : settings->indent_size;
        for (uint32_t at = 0; at < end; at += 1) {
            if (shift_blank_at(self->moves, line, at) != '\t') continue;
            end = at + 1U;
            break;
        }
        if (!self->is_shifted) shift_add(self, line, end, NULL, 0);
        return;
    }
    const uint32_t size = settings->is_inserting_spaces ? settings->indent_size : 1U;
    const uint8_t *written = tab;
    if (settings->is_inserting_spaces && !self->is_shifted) {
        uint8_t *spaces = bk_executor_text(&self->editor->executor, size);
        if (spaces == NULL) return;
        for (uint32_t at = 0; at < size; at += 1) spaces[at] = ' ';
        written = spaces;
    }
    if (!self->is_shifted) shift_add(self, line, 0, written, size);
    if (line.at == self->first.line.at && !bk_selection_is_empty(&self->selection)) {
        self->start_stays = self->first.column == 0;
    }
}

// `ShiftCommand`: each line of the selection, with the selection kept as the text moves. On a
// blank line, the cursor goes after the new indentation. A line that several selections have is
// shifted once, by the first one, and the others go with it. Monaco does it for each one, or takes
// cursors away.
static void shift_lines(bk_editor *editor, const bk_moves *moves, shift_last *shared,
    bk_selection selection, bool is_less) {
    BK_ASSERT(editor->executor.commands_count < editor->cursors.count);
    const bk_spot first = bk_selection_first(&selection);
    const bk_spot last = bk_selection_last(&selection);
    uint32_t end = last.line.at;
    if (last.column == 0 && first.line.at != end) end -= 1U;
    BK_ASSERT(first.line.at <= end);
    shift self = {.editor = editor,
        .moves = moves,
        .last = shared,
        .selection = selection,
        .first = first,
        .is_less = is_less,
        .indents_empty = first.line.at == end,
        .end = first.column};
    const bool is_empty = bk_selection_is_empty(&selection);
    const bool uses_stops = editor->settings.is_using_tab_stops;
    const bool ends_after = uses_stops ? is_empty && shift_is_blank(moves, first.line)
                                       : !is_less && is_empty &&
                                             bk_moves_line_bytes(moves, first.line) == 0;
    const bool is_shared = first.line.at < shared->next;
    bk_executor_command(
        &editor->executor, selection, ends_after && !is_shared ? BK_AFTER_LAST : BK_AFTER_TRACKED);
    uint32_t before = 0;
    for (uint32_t line = first.line.at; line <= end; line += 1) {
        self.is_shifted = line < shared->next;
        if (uses_stops) {
            before = shift_line_stops(&self, (bk_line){line}, before);
        } else {
            shift_line_plain(&self, (bk_line){line});
        }
    }
    if (end >= shared->next) shared->next = end + 1U;
    if (self.start_stays) bk_executor_keep_start(&editor->executor);
    if (!is_shared) return;
    bk_executor_follow(&editor->executor);
    if (!ends_after) return;
    const bk_spot after = {first.line, self.end};
    bk_executor_track(&editor->executor, (bk_selection){.anchor = after, .place = after});
    bk_executor_track_side(&editor->executor, BK_SIDE_AFTER);
}

// `_replaceJumpToNextIndent`: spaces to the next stop from the start of the selection, or a tab.
static void shift_jump(
    bk_editor *editor, const bk_moves *moves, bk_selection selection, bool is_auto) {
    static const uint8_t tab[] = "\t";
    BK_ASSERT(editor->settings.indent_size > 0);
    bk_executor_command(&editor->executor, selection, BK_AFTER_END);
    const uint8_t *text = tab;
    uint32_t size = 1;
    if (editor->settings.is_inserting_spaces) {
        const bk_spot start = bk_selection_first(&selection);
        const uint32_t shown = bk_moves_visible(moves, start);
        size = editor->settings.indent_size - shown % editor->settings.indent_size;
        uint8_t *spaces = bk_executor_text(&editor->executor, size);
        if (spaces == NULL) return;
        for (uint32_t at = 0; at < size; at += 1) spaces[at] = ' ';
        text = spaces;
    }
    BK_ASSERT(size >= 1U);
    BK_ASSERT(size <= editor->settings.indent_size);
    bk_executor_add(&editor->executor, moves->reader, selection, text, size, is_auto);
}

// Tab on a blank line: the indentation that the rules give it, if the line does not start with it.
// False if it does.
static bool shift_tab_blank(bk_editor *editor, const bk_moves *moves, bk_selection selection) {
    const bk_line line = selection.place.line;
    BK_ASSERT(shift_is_blank(moves, line));
    uint32_t width = 0;
    bk_name rest = {.text = NULL, .size = 0};
    if (!bk_indent_good(editor, moves, line, &width, &rest)) width = editor->settings.indent_size;
    BK_ASSERT(rest.text != NULL || rest.size == 0);
    const uint32_t indent = bk_indent_text(&editor->settings, width, NULL);
    const uint32_t size = indent + rest.size;
    uint8_t *text = bk_executor_text(&editor->executor, size);
    if (text == NULL) return false;
    (void)bk_indent_text(&editor->settings, width, text);
    for (uint32_t at = 0; at < rest.size; at += 1) text[indent + at] = rest.text[at];
    if (shift_starts_with(moves, line, (bk_name){.text = text, .size = size})) return false;
    bk_executor_command(&editor->executor, selection, BK_AFTER_END);
    const bk_spot start = {line, 0};
    const bk_selection range = {.anchor = start, .place = {line, bk_moves_line_bytes(moves, line)}};
    bk_executor_add(&editor->executor, moves->reader, range, text, size, true);
    return true;
}

// `TabOperation`: a blank line gets its indentation, a cursor or a part of a line goes to the next
// stop, and whole lines shift.
static void shift_tab(
    bk_editor *editor, const bk_moves *moves, shift_last *shared, bk_selection selection) {
    const bk_spot first = bk_selection_first(&selection);
    const bk_spot last = bk_selection_last(&selection);
    BK_ASSERT(first.line.at <= last.line.at);
    BK_ASSERT(editor->executor.commands_count < editor->cursors.count);
    if (bk_selection_is_empty(&selection)) {
        // `isCheapToTokenize`: a line that Monaco would not colour goes to the next stop.
        const bool is_blank = shift_is_blank(moves, first.line);
        const bool is_ready = is_blank && bk_tokens_ask_ready(&editor->ask, first.line.at);
        if (is_ready && shift_tab_blank(editor, moves, selection)) return;
        shift_jump(editor, moves, selection, true);
        return;
    }
    const bool is_whole = first.column == 0 && last.column == bk_moves_line_bytes(moves, last.line);
    if (first.line.at == last.line.at && !is_whole) {
        shift_jump(editor, moves, selection, false);
        return;
    }
    shift_lines(editor, moves, shared, selection, false);
}

bk_done bk_shift_do(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(command->kind == BK_DO_TAB || command->kind == BK_DO_OUTDENT ||
              command->kind == BK_DO_INDENT);
    BK_ASSERT(editor->cursors.count > 0);
    const bk_reader reader = bk_document_reader(editor->document);
    bk_reader_seen seen = {.has_line = false};
    bk_counted_lines counted = {.last = {0}};
    bk_moves_climbs climbs = {.of = {{.from = 0}}};
    const bk_moves moves = {.reader = &reader,
        .tab_size = editor->settings.tab_size,
        .seen = &seen,
        .counted = &counted,
        .climbs = &climbs};
    shift_last shared = {.text = NULL};
    bk_executor_start(&editor->executor);
    const uint32_t *turns = bk_executor_turns(&editor->executor, &editor->cursors);
    for (uint32_t at = 0; at < editor->cursors.count; at += 1) {
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[turns[at]]);
        if (command->kind == BK_DO_TAB) {
            shift_tab(editor, &moves, &shared, selection);
        } else {
            shift_lines(editor, &moves, &shared, selection, command->kind == BK_DO_OUTDENT);
        }
    }
    // Tokens that are not ready stop it before anything changes, the group of undo too.
    if (editor->ask.has_need) return (bk_done){.result = BK_NEEDS_TOKENS};
    bk_document_group_close(editor->document);
    const bk_done done = bk_typing_run(editor, BK_EDIT_OTHER);
    bk_document_group_close(editor->document);
    return done;
}

// `:s` and the ones that do it again, and the question of its flag `c`.
#define BLK_UNSTABLE
#include "base/assert.h"

#include "vim/behind.h"
#include "vim/edits.h"
#include "vim/events.h"
#include "vim/ex.h"
#include "vim/ex_parts.h"
#include "vim/jumps.h"
#include "vim/kept.h"
#include "vim/key.h"
#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/matches.h"
#include "vim/operators.h"
#include "vim/patterns.h"
#include "vim/room.h"
#include "vim/scratch.h"
#include "vim/search.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// `:s/pattern/replacement/flags count`.
typedef struct substitute_parts {
    bk_vim_text pattern;
    bk_vim_text written; // The replacement with its `~`.
    bk_vim_text replacement;
    bk_vim_text flags;
    bk_vim_text count;
    bool is_again; // The pattern is one of before, so `n` still looks for its own.
    bool is_join;  // `\n` and nothing for it, both as they were written.
} substitute_parts;

typedef struct substitute_how {
    bool is_global; // All the ones of a line, and not only the first one.
    bool only_counts;
    bool may_fail;
    bool asks;
    bool keeps_end; // The last line break of the text stays.
    bk_vim_case letters;
} substitute_how;

static bool substitute_none_before(bk_vim_window *window) {
    BK_ASSERT(window->buffer != NULL);
    BK_ASSERT(window->vim != NULL);
    bk_vim_fail(window, BK_VIM_TEXT("E35: No previous regular expression"), (bk_vim_text){0});
    return false;
}

/// The flags, and the count after them. A `&` first is the flags of the last time.
static void substitute_flags(bk_vim_window *window, bk_vim_text rest, substitute_parts *parts) {
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    uint32_t at = 0;
    BK_ASSERT(rest.bytes != NULL || rest.size == 0);
    if (rest.size > 0 && rest.bytes[0] == '&') {
        bk_vim_build_add(&build, bk_vim_kept_text(&window->vim->search.sub_flags));
        at = 1;
    }
    const uint32_t first = at;
    while (at < rest.size && (bk_vim_is_alpha(rest.bytes[at]) || rest.bytes[at] == '#')) at += 1;
    bk_vim_build_add(&build, bk_vim_text_part(rest, first, at));
    parts->flags = bk_vim_build_text(&build);
    parts->count = bk_vim_text_trim(bk_vim_text_part(rest, at, rest.size));
    BK_ASSERT(parts->count.size <= rest.size);
}

/// A `\=`: what is written is the value of what follows.
static bool substitute_is_value(const struct blk_vim *vim, bk_vim_text replacement) {
    BK_ASSERT(vim != NULL);
    BK_ASSERT(replacement.bytes != NULL || replacement.size == 0);
    return !vim->options.is_javascript && bk_vim_text_starts(replacement, BK_VIM_TEXT("\\="));
}

/// The replacement as it is kept: the sign without its backslash, but for the ones that mean
/// something in it. An expression stays as it is.
static bk_vim_text substitute_text(bk_vim_window *window, bk_vim_text written, uint8_t sign) {
    const struct blk_vim *vim = window->vim;
    const bool is_letter = !vim->options.is_javascript && (sign == '&' || sign == '~');
    BK_ASSERT(sign != 0);
    BK_ASSERT(written.bytes != NULL || written.size == 0);
    if (is_letter || substitute_is_value(vim, written)) return written;
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    for (uint32_t at = 0; at < written.size; at += 1) {
        if (written.bytes[at] == '\\' && at + 1U < written.size) {
            if (written.bytes[at + 1U] != sign) bk_vim_build_fill(&build, '\\', 1);
            at += 1;
        }
        bk_vim_build_fill(&build, written.bytes[at], 1);
    }
    return bk_vim_build_text(&build);
}

/// What it stands for now: a `~` is the last one that was a text.
static bk_vim_text substitute_tildes(bk_vim_window *window, bk_vim_text written) {
    const struct blk_vim *vim = window->vim;
    const bk_vim_text last = bk_vim_kept_text(&vim->search.sub_text);
    BK_ASSERT(written.bytes != NULL || written.size == 0);
    if (vim->options.is_javascript || substitute_is_value(vim, written)) return written;
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    uint32_t at = 0;
    while (at < written.size) {
        const bool is_escaped = written.bytes[at] == '\\' && at + 1U < written.size;
        const uint8_t byte = written.bytes[is_escaped ? at + 1U : at];
        if (byte == '~' && is_escaped != vim->options.magic) {
            bk_vim_build_add(&build, last);
        } else {
            if (is_escaped) bk_vim_build_fill(&build, '\\', 1);
            bk_vim_build_fill(&build, byte, 1);
        }
        at += is_escaped ? 2U : 1U;
    }
    BK_ASSERT(at == written.size);
    return bk_vim_build_text(&build);
}

/// Whether `:s` has no pattern, so it is the last one again. The `&` of `:s&a&b&` is a sign.
static bool substitute_is_same(bk_vim_text argument) {
    const uint8_t sign = argument.size > 0 ? argument.bytes[0] : 0;
    BK_ASSERT(argument.bytes != NULL || argument.size == 0);
    BK_ASSERT(argument.size > 0 || sign == 0);
    return sign == 0 || bk_vim_is_alpha(sign) || bk_vim_is_digit(sign) || sign == '"' ||
           sign == '|';
}

/// One with a pattern, or with the sign of one: `:s/a/b/` and `:s\\/b/`.
static bool substitute_read_new(
    bk_vim_window *window, const bk_vim_ex_command *command, substitute_parts *parts) {
    const bk_vim_text argument = command->argument;
    uint8_t sign = argument.bytes[0];
    uint32_t at = 0;
    BK_ASSERT(argument.size > 0);
    if (sign >= 0x80U) { // The first byte of a letter is not one.
        bk_vim_fail(window, BK_VIM_TEXT("E146: Regular expressions can't be delimited by letters"),
            (bk_vim_text){0});
        return false;
    }
    if (sign == '\\') {
        sign = argument.size > 1U ? argument.bytes[1] : 0;
        if (!bk_vim_ex_pattern_last(window, sign, &parts->pattern)) return false;
        parts->is_again = sign == '&';
        at = 2;
    } else {
        const bk_vim_text pattern = bk_vim_ex_pattern(window, argument, &at);
        parts->pattern = pattern.size == 0 ? bk_vim_kept_text(&window->vim->search.pattern)
                                           : bk_vim_pattern_between(&window->vim->scratch, pattern,
                                                 sign, window->vim->options.magic);
        parts->is_join = !command->has_rest && bk_vim_text_is(pattern, BK_VIM_TEXT("\\n"));
    }
    if (at < argument.size) {
        at -= 1; // The sign in the middle is of both.
        const bk_vim_text written = bk_vim_ex_between(argument, &at);
        const bool is_as_before = at < argument.size && argument.bytes[at] == '&';
        parts->is_join = parts->is_join && written.size == 0 && !is_as_before;
        parts->written = substitute_text(window, written, sign);
        parts->replacement = substitute_tildes(window, parts->written);
    }
    substitute_flags(window, bk_vim_text_part(argument, at, argument.size), parts);
    return parts->pattern.size > 0 || substitute_none_before(window);
}

static bool substitute_read(
    bk_vim_window *window, const bk_vim_ex_command *command, substitute_parts *parts) {
    const bk_vim_search *search = &window->vim->search;
    const bk_vim_text argument = command->argument;
    BK_ASSERT(command->id <= BK_VIM_EX_SAME_TEXT);
    BK_ASSERT(parts != NULL);
    const bool is_same = command->id != BK_VIM_EX_SUBSTITUTE || substitute_is_same(argument);
    if (!is_same && command->has_skipped) { // After two ranges Vim does not see that it is `:s`.
        bk_vim_fail(window, BK_VIM_TEXT("E488: Trailing characters: "), argument);
        return false;
    }
    if (!is_same) return substitute_read_new(window, command, parts);
    if (!search->has_sub) return substitute_none_before(window);
    // `:~` and the flag `r` say that it is the last one that was looked for.
    const bool is_last = command->id == BK_VIM_EX_SAME_TEXT ||
                         bk_vim_text_find(argument, 0, 'r') < argument.size;
    parts->is_again = true;
    parts->pattern = bk_vim_kept_text(is_last ? &search->pattern : &search->sub_pattern);
    parts->written = bk_vim_kept_text(&search->sub_replacement);
    parts->replacement = substitute_tildes(window, parts->written);
    bk_vim_text rest = bk_vim_text_trim(argument);
    if (command->id == BK_VIM_EX_SAME_FLAGS) {
        bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
        bk_vim_build_fill(&build, '&', 1);
        bk_vim_build_add(&build, rest);
        rest = bk_vim_build_text(&build);
    }
    substitute_flags(window, rest, parts);
    return parts->pattern.size > 0 || substitute_none_before(window);
}

static bool substitute_mean(bk_vim_window *window, bk_vim_text flags, substitute_how *how) {
    *how = (substitute_how){
        .is_global = window->vim->options.global_default, .letters = BK_VIM_CASE_USUAL};
    BK_ASSERT(flags.bytes != NULL || flags.size == 0);
    for (uint32_t at = 0; at < flags.size; at += 1) {
        const uint8_t flag = flags.bytes[at];
        if (flag == 'g') how->is_global = !how->is_global;
        if (flag == 'n') how->only_counts = true;
        if (flag == 'e') how->may_fail = true;
        if (flag == 'c') how->asks = true;
        if (flag == 'i') how->letters = BK_VIM_CASE_ANY;
        if (flag == 'I') how->letters = BK_VIM_CASE_SAME;
        const bk_vim_text known = BK_VIM_TEXT("gneciIrp#l&");
        if (bk_vim_text_find(known, 0, flag) == known.size) {
            bk_vim_fail(window, BK_VIM_TEXT("E488: Trailing characters: "), flags);
            return false;
        }
    }
    BK_ASSERT(how->letters != BK_VIM_CASE_STAR);
    return true;
}

/// Where it goes through the matches of some lines.
typedef struct substitute_walk {
    uint32_t from;
    uint32_t limit; // The end of the last line.
    uint32_t end;   // Of the match before, or BK_VIM_NOWHERE. An empty one there does not count.
    uint32_t last;  // The end of the last one, or BK_VIM_NOWHERE.
    uint32_t ahead; // Where the first one after the limit starts, if it was seen. Zero if not.
    uint32_t next; // Where the line after the one of the match starts, or past the end of the text.
    bool is_new;   // The match is in another line than the one before.
    bool is_slow;  // The pattern took too long, so there may be more.
    bool is_global;
    bool only_looks; // Nothing is written, so no line is joined with the next one.
    bool has_breaks; // The pattern may take the end of a line.
    // What there will be before a place, as Vim has it when it looks there: with all that was
    // written up to the last line that was joined, and in the lines above.
    bk_vim_behind *behind;       // NULL if it is the same for the pattern.
    const bk_vim_before *before; // The one of now, or NULL if it is the document.
    bool looks_behind;           // It sees more of it than a letter.
    bool is_joined;              // `from` is where the rest of a joined line starts.
    bool has_written;            // Something of this line will be written, and `before` has it not.
} substitute_walk;

/// Whether what goes after a `\_` makes it a place, as `\_^` and `\_$`, which takes nothing.
static bool substitute_is_place(bk_vim_text pattern, uint32_t at) {
    BK_ASSERT(pattern.bytes != NULL);
    BK_ASSERT(at <= pattern.size);
    return at < pattern.size && (pattern.bytes[at] == '^' || pattern.bytes[at] == '$');
}

/// Whether a pattern may take a line break.
static bool substitute_may_break(bk_vim_text pattern) {
    BK_ASSERT(pattern.bytes != NULL);
    BK_ASSERT(pattern.size > 0);
    for (uint32_t at = 0; at + 1U < pattern.size; at += 1) {
        if (pattern.bytes[at] != '\\') continue;
        at += 1;
        if (pattern.bytes[at] == 'n') return true;
        if (pattern.bytes[at] == '_' && !substitute_is_place(pattern, at + 1U)) return true;
    }
    return false;
}

/// Whether what goes before a place says if the pattern is there.
static bool substitute_has_behind(bk_vim_text pattern) {
    BK_ASSERT(pattern.bytes != NULL);
    BK_ASSERT(pattern.size > 0);
    return bk_vim_text_find(pattern, 0, '^') < pattern.size ||
           bk_vim_text_find(pattern, 0, '<') < pattern.size ||
           bk_vim_text_find(pattern, 0, '>') < pattern.size;
}

/// Keeps what is written while it goes through the matches, if the pattern needs it.
static void substitute_open_behind(bk_vim_window *window, substitute_walk *walk,
    bk_vim_behind *behind, const bk_vim_edits *edits, bk_vim_text pattern) {
    BK_ASSERT(walk->behind == NULL);
    BK_ASSERT(edits->count == 0);
    const bool may_break = substitute_may_break(pattern) ||
                           bk_vim_text_find(pattern, 0, '\n') < pattern.size ||
                           bk_vim_text_find(pattern, 0, '~') < pattern.size;
    if (walk->only_looks || window->vim->options.is_javascript) return;
    if (!may_break || !substitute_has_behind(pattern)) return;
    *behind = bk_vim_behind_open(window, edits);
    walk->behind = behind;
    walk->looks_behind = bk_vim_text_find(pattern, 0, '@') < pattern.size;
}

/// Where the `]` of a `[` is, or the same place if it has none.
static uint32_t substitute_class_end(bk_vim_text pattern, uint32_t start) {
    BK_ASSERT(start < pattern.size);
    BK_ASSERT(pattern.bytes[start] == '[');
    uint32_t at = start + 1U;
    if (at < pattern.size && pattern.bytes[at] == '^') at += 1;
    if (at < pattern.size && pattern.bytes[at] == ']') at += 1;
    while (at < pattern.size && pattern.bytes[at] != ']') {
        at += pattern.bytes[at] == '\\' ? 2U : 1U;
    }
    return at < pattern.size ? at : start;
}

/// Whether Vim looks for the pattern at the end of a line that had a match. It does not count the
/// line break of `[a\n]` and of `\_[ab]`.
static bool substitute_has_breaks(bk_vim_text pattern) {
    BK_ASSERT(pattern.bytes != NULL);
    BK_ASSERT(pattern.size > 0);
    for (uint32_t at = 0; at + 1U < pattern.size; at += 1) {
        if (pattern.bytes[at] == '[') at = substitute_class_end(pattern, at);
        if (pattern.bytes[at] != '\\' || at + 1U == pattern.size) continue;
        at += 1;
        if (pattern.bytes[at] == 'n') return true;
        if (pattern.bytes[at] != '_' || substitute_is_place(pattern, at + 1U)) continue;
        if (at + 1U == pattern.size || pattern.bytes[at + 1U] != '[') return true;
    }
    return false;
}

/// Whether an empty match does not count: it is where the one before ended, or Vim does not look
/// for it, because only the end of a line that had another one is left. A last line without letters
/// has its own end, which is not empty in Vim.
static bool substitute_is_again(
    const bk_vim_window *window, const substitute_walk *walk, uint32_t start) {
    const bk_vim_place at = bk_vim_place_of(window, start);
    BK_ASSERT(start <= bk_vim_size(window));
    BK_ASSERT(walk->last == BK_VIM_NOWHERE || walk->last <= start);
    const uint32_t size = bk_vim_size(window);
    if (start == size && window->vim->search.compiled_groups.takes_some) return false;
    if (start == walk->end) return at.column > 0 || start < size;
    if (at.column == 0) return false;
    if (walk->has_breaks || walk->last == BK_VIM_NOWHERE) return false;
    const bool is_end = at.column == bk_vim_line_size(window, at.row);
    return is_end && start == walk->from && walk->last >= start - at.column;
}

/// Which line the match is in. Nobody looks for its number: that would be a search in the document
/// for each match.
static void substitute_in_line(
    const bk_vim_window *window, substitute_walk *walk, uint32_t start, uint32_t size) {
    BK_ASSERT(start <= size);
    BK_ASSERT(walk->next <= size + 1U);
    walk->is_new = start >= walk->next;
    if (!walk->is_new) return;
    walk->next = bk_vim_break_after(window, start) + 1U;
    BK_ASSERT(walk->next > start);
}

/// Whether a match that ends with the text took the end of the last line too.
static bool substitute_has_end(const bk_vim_window *window) {
    const bk_vim_pattern_groups *groups = &window->vim->search.compiled_groups;
    BK_ASSERT(window->vim->search.is_compiled);
    BK_ASSERT(bk_vim_size(window) > 0);
    if (groups->has_ends) return true;
    return groups->has_breaks && bk_vim_line_size(window, bk_vim_row_last(window)) == 0;
}

/// Where the one after a match that counts is looked for. `next` is the line after its start.
static void substitute_after(
    const bk_vim_window *window, substitute_walk *walk, const bk_vim_match *match) {
    const uint32_t size = bk_vim_size(window);
    BK_ASSERT(match->start < walk->next);
    BK_ASSERT(match->end <= size);
    walk->end = BK_VIM_NOWHERE;
    // The end of the last line is one more line break, and `\n\+` took it too.
    if (match->end == size && match->start < size && substitute_has_end(window)) {
        walk->from = size + 1U;
        return;
    }
    const bool is_long = match->end >= walk->next; // It takes the end of its line.
    if (is_long && !walk->only_looks) {
        // The line where it ends is now the one where it starts, and the rest of it is looked at.
        walk->next = bk_vim_break_after(window, match->end) + 1U;
        walk->is_joined = true;
    } else if (is_long || !walk->is_global ||
               (!walk->has_breaks && match->end + 1U == walk->next)) {
        const uint32_t next = walk->next < size ? walk->next : size;
        if (is_long) walk->last = BK_VIM_NOWHERE; // It may end after the next one starts.
        const bool is_last = walk->next > size;   // The end of the last line is not another one.
        const bool is_end = is_last || next > walk->limit || next == match->start;
        walk->from = is_end ? size + 1U : next;
        return;
    }
    if (match->start == match->end) {
        // With a `\zs` only what counts of it is empty, and the next one may start right there. One
        // that is empty again is not another one.
        const bool has_cut = window->vim->search.compiled_groups.starts != 0;
        const uint32_t next = match->end == size ? size + 1U : match->end;
        walk->from = has_cut || next > size ? next : bk_vim_match_step(window, match->end);
        if (has_cut) walk->end = match->end;
        return;
    }
    walk->from = match->end;
    walk->end = match->end;
}

/// Makes ready what there is before the place where it looks. Who has a match writes it before it
/// asks for the next one.
static void substitute_look_behind(const bk_vim_window *window, substitute_walk *walk) {
    if (walk->behind == NULL) return;
    BK_ASSERT(walk->from <= bk_vim_size(window));
    const bool is_after = walk->looks_behind && walk->has_written && walk->from >= walk->next;
    if (!walk->is_joined && !is_after) return;
    walk->before = bk_vim_behind_at(window, walk->behind, walk->from);
    walk->is_joined = false;
    walk->has_written = false;
    BK_ASSERT(walk->before->start == walk->from);
}

/// Whether what was found is after the line of now, and that one changes: then the next line may
/// have another one before it, which sees what is written.
static bool substitute_goes_down(
    substitute_walk *walk, bk_vim_found found, const bk_vim_match *match) {
    BK_ASSERT(!walk->is_joined || walk->behind == NULL);
    if (walk->behind == NULL || !walk->looks_behind || !walk->has_written) return false;
    if (found == BK_VIM_FOUND_SLOW || walk->next > walk->limit) return false;
    if (found == BK_VIM_FOUND_ONE && match->start < walk->next) return false;
    BK_ASSERT(walk->from < walk->next);
    walk->from = walk->next;
    return true;
}

/// The next match that counts. False if there are no more, or if nobody knows: `is_slow`.
static bool substitute_next(bk_vim_window *window, substitute_walk *walk, bk_vim_match *match) {
    const uint32_t size = bk_vim_size(window);
    BK_ASSERT(walk->limit <= size);
    while (walk->from <= size) {
        substitute_look_behind(window, walk);
        if (window->vim->scratch.is_full) break;
        const bk_vim_found found = bk_vim_match_next_after(window, walk->before, walk->from, match);
        if (substitute_goes_down(walk, found, match)) continue;
        const bool is_ahead = found == BK_VIM_FOUND_ONE && match->start > walk->limit;
        walk->is_slow = found == BK_VIM_FOUND_SLOW;
        if (found == BK_VIM_FOUND_NONE) walk->ahead = BK_VIM_NOWHERE;
        if (is_ahead) walk->ahead = match->start;
        if (found != BK_VIM_FOUND_ONE || is_ahead) break;
        const bool is_empty = match->start == match->end;
        if (is_empty && substitute_is_again(window, walk, match->start)) {
            walk->end = BK_VIM_NOWHERE;
            walk->from = match->start < size ? bk_vim_match_step(window, match->start) : size + 1U;
            continue;
        }
        walk->last = match->end;
        substitute_in_line(window, walk, match->start, size);
        if (walk->is_new && !walk->looks_behind) walk->before = NULL; // The line has its own start.
        walk->has_written = true;
        substitute_after(window, walk, match);
        return true;
    }
    BK_ASSERT(walk->from > 0 || size == 0 || walk->limit <= size);
    walk->from = size + 1U;
    return false;
}

static void substitute_say(
    bk_vim_window *window, uint32_t count, uint32_t lines, bool only_counts) {
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    const bk_vim_text one = only_counts ? BK_VIM_TEXT(" match") : BK_VIM_TEXT(" substitution");
    const bk_vim_text many = only_counts ? BK_VIM_TEXT("es") : BK_VIM_TEXT("s");
    BK_ASSERT(count > 0);
    BK_ASSERT(lines <= count);
    bk_vim_build_number(&build, count, 10);
    bk_vim_build_add(&build, one);
    if (count > 1) bk_vim_build_add(&build, many);
    if (lines > 0) {
        bk_vim_build_add(&build, BK_VIM_TEXT(" on "));
        bk_vim_build_number(&build, lines, 10);
        bk_vim_build_add(&build, lines > 1 ? BK_VIM_TEXT(" lines") : BK_VIM_TEXT(" line"));
    }
    bk_vim_say(window, BK_VIM_SAYS, bk_vim_build_text(&build));
}

/// Where the last replacement ends: its line is the one of the cursor.
static uint32_t substitute_last(const bk_vim_edits *edits) {
    BK_ASSERT(edits->count > 0);
    const blk_edit *last = &edits->all[edits->count - 1U];
    uint32_t place = bk_vim_edits_move(edits, (uint32_t)last->start, false);
    for (uint32_t at = (uint32_t)last->text_bytes; at > 0; at -= 1) {
        if (last->text[at - 1U] == '\n') return place + at;
    }
    BK_ASSERT(place <= BK_VIM_NOWHERE);
    return place;
}

/// `. goes to the start of the line of an edit, as it is after all of them.
static uint32_t substitute_changed(
    const bk_vim_window *window, const bk_vim_edits *edits, uint32_t index) {
    BK_ASSERT(index < edits->count);
    const uint32_t start = (uint32_t)edits->all[index].start;
    const uint32_t line = bk_vim_line_start(window, bk_vim_place_of(window, start).row);
    BK_ASSERT(line <= start);
    return bk_vim_edits_move(edits, line, false);
}

/// `'[` and `']`: the first line and the last one of where it looked, as they are now.
static void substitute_marks(const bk_vim_window *window, uint32_t first, uint32_t after) {
    const uint32_t size = bk_vim_size(window);
    BK_ASSERT(first <= size);
    const uint32_t end = after < size - first ? size - after : first;
    BK_ASSERT(end <= size);
    bk_vim_change_marks(window, bk_vim_line_start(window, bk_vim_place_of(window, first).row),
        bk_vim_line_start(window, bk_vim_place_of(window, end).row));
}

/// Where the edit of a match ends. The last line break of the text may be of the match and stay.
static uint32_t substitute_until(const bk_vim_window *window, uint32_t end, bool keeps_end) {
    const uint32_t size = bk_vim_size(window);
    BK_ASSERT(end <= size);
    BK_ASSERT(!keeps_end || size > 0);
    return keeps_end && end == size ? size - 1U : end;
}

/// Adds the edit of a match. False if the replacement makes no sense.
static bool substitute_add(bk_vim_window *window, bk_vim_edits *edits, const bk_vim_match *match,
    bk_vim_text replacement, bool keeps_end) {
    bk_vim_text text = {0};
    BK_ASSERT(match->start <= match->end);
    if (!bk_vim_match_expand(window, match, replacement, &text)) return false;
    const uint32_t end = substitute_until(window, match->end, keeps_end);
    BK_ASSERT(match->start <= end);
    bk_vim_edits_add(edits, match->start, end, text);
    return true;
}

/// Changes, or only counts, all the matches.
static bool substitute_all(bk_vim_window *window, const substitute_walk *start,
    const substitute_how *how, bk_vim_text replacement) {
    substitute_walk walk = *start; // It goes through the edits of here.
    const uint32_t used = window->vim->scratch.used;
    const uint32_t first = walk.from;
    const uint32_t after = bk_vim_size(window) - walk.limit;
    bk_vim_edits edits = bk_vim_edits_open(window);
    edits.are_replaced = true;
    edits.line = BK_VIM_EDITS_OF_FIRST;
    bk_vim_match match = {0};
    bk_vim_behind behind = {0};
    substitute_open_behind(
        window, &walk, &behind, &edits, bk_vim_kept_text(&window->vim->search.sub_pattern));
    uint32_t count = 0;
    uint32_t lines = 0;
    while (!window->vim->scratch.is_full && substitute_next(window, &walk, &match)) {
        count += 1;
        if (walk.is_new) lines += 1;
        if (how->only_counts) continue;
        if (!substitute_add(window, &edits, &match, replacement, how->keeps_end)) return false;
    }
    BK_ASSERT(lines <= count);
    if (window->vim->scratch.is_full) return false;
    // In a `:g`, a line in doubt does not stop the others: it has the ones that were found.
    if (walk.is_slow && !bk_vim_match_slow(window) && !bk_vim_ex_in_global(window)) return false;
    if (count == 0) {
        // One line of a `:g` without it is no reason to stop.
        if (how->may_fail || bk_vim_ex_in_global(window)) return true;
        bk_vim_fail(window, BK_VIM_TEXT("E486: Pattern not found: "),
            bk_vim_kept_text(&window->vim->search.sub_pattern));
        return false;
    }
    if (how->only_counts) {
        substitute_marks(window, first, after);
        const uint32_t row = bk_vim_place_of(window, window->cursor).row;
        if (!bk_vim_ex_in_global(window)) bk_vim_ex_go(window, row);
        substitute_say(window, count, lines, true);
        return true;
    }
    const uint32_t last = substitute_last(&edits);
    bk_vim_jump_add(window, window->cursor);
    bk_vim_change_at(window, substitute_changed(window, &edits, 0));
    if (!bk_vim_edits_apply(window, &edits)) return false;
    substitute_marks(window, first, after);
    bk_vim_ex_global_replaced(window);
    // The places may have filled it, and the message needs some.
    bk_vim_scratch_return(&window->vim->scratch, used);
    const uint32_t row = bk_vim_place_of(window, last).row;
    bk_vim_ex_go(window, row);
    // The first letter of the line is for the end of the `:g`, and not for what comes after a `|`.
    if (bk_vim_ex_in_global(window)) window->cursor = bk_vim_line_start(window, row);
    if (count > window->vim->options.report) substitute_say(window, count, lines, false);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

// The question -----------------------------------------------------------------------------------

/// Opens the question for the match that is next.
static void substitute_ask(bk_vim_window *window) {
    bk_vim_confirm *confirm = &window->confirm;
    bk_vim_command_line *line = &window->line;
    bk_vim_build build = bk_vim_build_open(&window->vim->scratch);
    BK_ASSERT(confirm->match.start <= bk_vim_size(window));
    BK_ASSERT(window->change_depth > 0);
    window->cursor = confirm->match.start;
    bk_vim_build_add(&build, BK_VIM_TEXT("replace with "));
    bk_vim_build_add(&build, bk_vim_kept_text(&confirm->replacement));
    bk_vim_build_add(&build, BK_VIM_TEXT(" (y/n/a/q/l/^E/^Y)?"));
    if (!bk_vim_kept_set(&line->text, bk_vim_build_text(&build))) {
        (void)bk_vim_kept_set(&line->text, BK_VIM_TEXT("replace (y/n/a/q/l/^E/^Y)?"));
    }
    line->kind = ':';
    line->cursor = 0;
    line->is_literal = false;
    line->paste = BK_VIM_PASTE_NONE;
    line->is_confirm = true;
    window->line_mode = BK_VIM_NORMAL;
    window->mode = BK_VIM_COMMAND_LINE;
}

/// The matches after the one of the question. `puts` is that it is replaced.
static substitute_walk substitute_rest(const bk_vim_window *window, bool puts) {
    const bk_vim_confirm *confirm = &window->confirm;
    const uint32_t size = bk_vim_size(window);
    const bk_vim_match *match = &confirm->match;
    BK_ASSERT(confirm->after <= size);
    BK_ASSERT(match->end <= size);
    substitute_walk walk = {.limit = size - confirm->after,
        .last = match->end,
        .next = bk_vim_break_after(window, match->start) + 1U,
        .is_global = confirm->is_global,
        .only_looks = !puts,
        .has_written = puts,
        .has_breaks = substitute_has_breaks(bk_vim_kept_text(&confirm->pattern))};
    substitute_after(window, &walk, match);
    walk.only_looks = false;
    return walk;
}

static bool substitute_ready(bk_vim_window *window) {
    const bk_vim_confirm *confirm = &window->confirm;
    BK_ASSERT(window->line.is_confirm);
    BK_ASSERT(confirm->pattern.size > 0);
    const bk_vim_text pattern = bk_vim_kept_text(&confirm->pattern);
    return bk_vim_match_set_range(
        window, pattern, (bk_vim_case)confirm->match_case, confirm->keeps_end);
}

/// Puts the replacement in the match of the question, and in all the ones after it with `is_all`.
static bool substitute_put(bk_vim_window *window, bool is_all) {
    bk_vim_confirm *confirm = &window->confirm;
    const bk_vim_text replacement = bk_vim_kept_text(&confirm->replacement);
    substitute_walk walk = substitute_rest(window, true);
    bk_vim_edits edits = bk_vim_edits_open(window);
    edits.are_replaced = true;
    edits.line = confirm->done == 0 ? BK_VIM_EDITS_OF_FIRST : BK_VIM_EDITS_OF_NONE;
    bk_vim_match match = confirm->match;
    bk_vim_behind behind = {0};
    if (is_all) {
        substitute_open_behind(window, &walk, &behind, &edits, bk_vim_kept_text(&confirm->pattern));
    }
    bool goes_on = true;
    BK_ASSERT(confirm->match.end <= bk_vim_size(window));
    if (is_all && !substitute_ready(window)) return false;
    while (goes_on) {
        if (!substitute_add(window, &edits, &match, replacement, confirm->keeps_end)) return false;
        if (window->vim->scratch.is_full) return false;
        goes_on = is_all && substitute_next(window, &walk, &match);
    }
    if (walk.is_slow) return bk_vim_match_slow(window); // The question stays.
    BK_ASSERT(edits.count > 0);
    const uint32_t last = substitute_last(&edits);
    bk_vim_change_at(window, substitute_changed(window, &edits, 0));
    if (!bk_vim_edits_apply(window, &edits)) return false;
    if (!is_all) { // What goes in may have line breaks, and it is in the last one of its lines.
        window->change_mark = bk_vim_line_start(window, bk_vim_place_of(window, last).row);
    }
    confirm->last = last;
    confirm->done += edits.count;
    return true;
}

/// A match of before an edit that ends before it. What was behind it is in the document now.
static void substitute_shift(bk_vim_match *match, int64_t moved) {
    BK_ASSERT((int64_t)match->start + moved >= 0);
    BK_ASSERT(match->start <= match->end);
    match->start = (uint32_t)((int64_t)match->start + moved);
    match->end = (uint32_t)((int64_t)match->end + moved);
    for (uint32_t index = 0; index < 10U; index += 1) {
        if (match->starts[index] == BK_VIM_NOWHERE) continue;
        const int64_t start = (int64_t)match->starts[index] + moved;
        const int64_t end = (int64_t)match->ends[index] + moved;
        BK_ASSERT(start >= match->behind_starts[index]);
        BK_ASSERT(end >= match->behind_ends[index]);
        match->starts[index] = (uint32_t)(start - match->behind_starts[index]);
        match->ends[index] = (uint32_t)(end - match->behind_ends[index]);
        match->behind_starts[index] = 0;
        match->behind_ends[index] = 0;
    }
    match->behind = (bk_vim_text){0};
}

/// Goes to the match after this one, which is changed or not. The next one is looked for before the
/// change, so that `^` is not true again after it. After a join it is, if nothing goes before.
static bool substitute_go_on(bk_vim_window *window, bool puts) {
    bk_vim_confirm *confirm = &window->confirm;
    substitute_walk walk = substitute_rest(window, puts);
    bk_vim_match next = {0};
    if (!substitute_ready(window)) return false;
    bk_vim_edits edits = bk_vim_edits_open(window);
    bk_vim_behind behind = {0};
    if (puts) {
        substitute_open_behind(window, &walk, &behind, &edits, bk_vim_kept_text(&confirm->pattern));
    }
    const bk_vim_text replacement = bk_vim_kept_text(&confirm->replacement);
    if (walk.behind != NULL &&
        !substitute_add(window, &edits, &confirm->match, replacement, confirm->keeps_end)) {
        return false;
    }
    const bool has_next = substitute_next(window, &walk, &next);
    const int64_t size = bk_vim_size(window);
    // One that stays may have another one inside, from its second line on.
    BK_ASSERT(!has_next || next.start >= (puts ? confirm->match.end : confirm->match.start));
    if (puts && !substitute_put(window, false)) return false;
    if (!has_next) {
        bk_vim_confirm_end(window);
        return !walk.is_slow || bk_vim_match_slow(window);
    }
    substitute_shift(&next, (int64_t)bk_vim_size(window) - size);
    confirm->match = next;
    substitute_ask(window);
    BK_ASSERT(window->mode == BK_VIM_COMMAND_LINE);
    return true;
}

void bk_vim_confirm_end(bk_vim_window *window) {
    const bk_vim_confirm *confirm = &window->confirm;
    const uint32_t size = bk_vim_size(window);
    BK_ASSERT(window->line.is_confirm);
    BK_ASSERT(window->mode == BK_VIM_COMMAND_LINE);
    window->line.is_confirm = false;
    window->line.text.size = 0;
    window->mode = BK_VIM_NORMAL;
    window->cursor = confirm->origin < size ? confirm->origin : size;
    if (confirm->done > 0) {
        bk_vim_ex_global_replaced(window);
        const uint32_t last = confirm->last < size ? confirm->last : size;
        window->cursor = bk_vim_line_start(window, bk_vim_place_of(window, last).row);
        substitute_marks(window, confirm->first, confirm->after);
    }
    bk_vim_change_end(window);
    window->wants_again = false; // `j` goes to the column of before the command, as in Vim.
    if (confirm->done > window->vim->options.report) {
        substitute_say(window, confirm->done, 0, false);
    }
}

/// The question ended at a match that stays as it was, and the cursor is there, so that a person
/// can change it by hand. It may be the end of a line.
static void confirm_stay(bk_vim_window *window, uint32_t asked) {
    BK_ASSERT(!window->line.is_confirm);
    BK_ASSERT(asked <= bk_vim_size(window));
    window->cursor = bk_vim_byte_on_letter(window, bk_vim_place_of(window, asked));
}

bool bk_vim_confirm_key(bk_vim_window *window, uint32_t key) {
    const uint32_t asked = window->confirm.match.start;
    BK_ASSERT(window->line.is_confirm);
    BK_ASSERT(asked <= bk_vim_size(window));
    if (key == 'y') return substitute_go_on(window, true);
    if (key == 'n') {
        const bool is_done = substitute_go_on(window, false);
        if (!window->line.is_confirm) confirm_stay(window, asked); // It was the last one.
        return is_done;
    }
    if (key == 'a' || key == 'l') {
        if (!substitute_put(window, key == 'a')) return false;
        bk_vim_confirm_end(window);
        // From an `a` on it does not ask, so it ends as one that never did.
        if (key == 'a' && !bk_vim_ex_in_global(window)) {
            bk_vim_ex_go(window, bk_vim_place_of(window, window->cursor).row);
        }
        return true;
    }
    const bool is_end = key == 'q' || key == BK_VIM_KEY_ESCAPE || key == BK_VIM_CTRL('c') ||
                        key == BK_VIM_CTRL('[');
    if (!is_end) return true; // The question stays.
    bk_vim_confirm_end(window);
    confirm_stay(window, asked);
    return true;
}

/// Starts to ask, from the first match on.
static bool substitute_open(bk_vim_window *window, substitute_walk *walk, const substitute_how *how,
    const substitute_parts *parts) {
    bk_vim_confirm *confirm = &window->confirm;
    bk_vim_match match = {0};
    const uint32_t first = walk->from;
    BK_ASSERT(how->asks);
    if (!substitute_next(window, walk, &match)) {
        if (walk->is_slow) return bk_vim_match_slow(window) || bk_vim_ex_in_global(window);
        if (how->may_fail || bk_vim_ex_in_global(window)) return true;
        bk_vim_fail(window, BK_VIM_TEXT("E486: Pattern not found: "), parts->pattern);
        return false;
    }
    if (!bk_vim_kept_set(&confirm->pattern, parts->pattern) ||
        !bk_vim_kept_set(&confirm->replacement, parts->replacement)) {
        window->vim->scratch.is_full = true;
        return false;
    }
    confirm->match = match;
    confirm->after = bk_vim_size(window) - walk->limit;
    confirm->done = 0;
    confirm->last = match.start;
    confirm->origin = window->cursor;
    (void)bk_vim_want(window); // Before the cursor goes to the match.
    confirm->first = first;
    bk_vim_jump_add(window, window->cursor);
    confirm->match_case = how->letters;
    confirm->is_global = how->is_global;
    confirm->keeps_end = how->keeps_end;
    bk_vim_change_begin(window);
    substitute_ask(window);
    BK_ASSERT(window->line.is_confirm);
    return true;
}

/// Remembers it for the next ones. `n` looks for it, and goes on as the last search did. False if
/// there is no room.
static bool substitute_keep(bk_vim_window *window, const substitute_parts *parts) {
    bk_vim_search *search = &window->vim->search;
    BK_ASSERT(parts->pattern.size > 0);
    BK_ASSERT(window->buffer != NULL);
    const bool is_kept = bk_vim_kept_set(&search->sub_pattern, parts->pattern) &&
                         bk_vim_kept_set(&search->sub_replacement, parts->written) &&
                         bk_vim_kept_set(&search->sub_flags, parts->flags) &&
                         (parts->is_again ||
                             bk_vim_search_keep_sub(window, parts->pattern, search->is_forward)) &&
                         (substitute_is_value(window->vim, parts->written) ||
                             bk_vim_kept_set(&search->sub_text, parts->replacement));
    if (!is_kept) window->vim->scratch.is_full = true;
    if (is_kept) search->has_sub = true;
    return is_kept;
}

/// `:s/\\n//` joins the lines, as Vim does it: the cursor stays where the last one goes. Vim looks
/// at what was typed: not `:s` nor `&` after it, nor a `~` that is empty, nor one with a
/// comment or a `|` after it.
static bool substitute_joins(const substitute_parts *parts) {
    const bk_vim_text flags = parts->flags;
    BK_ASSERT(flags.bytes != NULL || flags.size == 0);
    BK_ASSERT(parts->pattern.size > 0);
    if (!parts->is_join || parts->is_again) return false;
    if (parts->count.size > 0 || flags.size > 1) return false;
    return flags.size == 0 || bk_vim_text_find(BK_VIM_TEXT("glp#"), 0, flags.bytes[0]) < 4U;
}

/// Whether a pattern means the same for each line of a `:g`, and takes nothing of the next one. `~`
/// is the text of the time before, and `\%#` or `\%23l` are a place of now.
static bool substitute_is_of_line(bk_vim_text pattern) {
    BK_ASSERT(pattern.bytes != NULL);
    BK_ASSERT(pattern.size > 0);
    if (bk_vim_text_find(pattern, 0, '~') < pattern.size) return false;
    if (bk_vim_text_find(pattern, 0, '%') < pattern.size) return false;
    if (bk_vim_text_find(pattern, 0, '\n') < pattern.size) return false;
    return !substitute_may_break(pattern);
}

bool bk_vim_ex_substitute_is_apart(const bk_vim_window *window, bk_vim_text argument) {
    BK_ASSERT(argument.bytes != NULL || argument.size == 0);
    if (window->vim->options.is_javascript || substitute_is_same(argument)) return false;
    if (argument.bytes[0] == '\\') return false; // The pattern is another one.
    if (!substitute_is_of_line(argument)) return false;
    const uint8_t sign = argument.bytes[0];
    uint32_t at = 0;
    if (bk_vim_ex_pattern(window, argument, &at).size == 0) { // The one of the `:g` again.
        const bk_vim_text kept = bk_vim_kept_text(&window->vim->search.pattern);
        if (kept.size == 0 || !substitute_is_of_line(kept)) return false;
    }
    if (at < argument.size) {
        at -= 1; // As in `substitute_read`.
        BK_ASSERT(argument.bytes[at] == sign);
        (void)bk_vim_ex_between(argument, &at);
    }
    // The others ask, or only count, or need the flags of the time before.
    for (; at < argument.size; at += 1) {
        const bk_vim_text known = BK_VIM_TEXT("geiI");
        if (bk_vim_text_find(known, 0, argument.bytes[at]) == known.size) return false;
    }
    return true;
}

/// The edits of a line. How many they are, or BK_VIM_NOWHERE if there is no room for them. `ahead`
/// is the one of the walks: up to there no line has a match, and a line without one would look for
/// it in all the text that is left.
static uint32_t substitute_line(bk_vim_window *window, uint32_t start, const substitute_how *how,
    bk_vim_text replacement, bk_vim_edits *edits, uint32_t *ahead) {
    const uint32_t row = bk_vim_place_of(window, start).row;
    BK_ASSERT(bk_vim_line_start(window, row) == start);
    substitute_walk walk = {.from = start,
        .limit = bk_vim_line_end(window, row),
        .end = BK_VIM_NOWHERE,
        .last = BK_VIM_NOWHERE,
        .is_global = how->is_global};
    if (*ahead > walk.limit) return 0;
    const uint32_t before = edits->count;
    bk_vim_match match = {0};
    while (substitute_next(window, &walk, &match)) {
        bk_vim_text text = {0};
        BK_ASSERT(match.end <= walk.limit);
        if (!bk_vim_match_expand(window, &match, replacement, &text)) break;
        bk_vim_edits_add(edits, match.start, match.end, text);
        if (window->vim->scratch.is_full) break;
    }
    if (walk.is_slow) (void)bk_vim_match_slow(window); // As in `substitute_all`.
    *ahead = walk.ahead;
    if (window->vim->scratch.is_full) {
        edits->count = before;
        return BK_VIM_NOWHERE;
    }
    BK_ASSERT(edits->count >= before);
    return edits->count - before;
}

/// How many line breaks the edits write, from one on.
static uint32_t substitute_breaks(const bk_vim_edits *edits, uint32_t index) {
    uint32_t breaks = 0;
    BK_ASSERT(index < edits->count);
    for (; index < edits->count; index += 1) {
        const blk_edit *edit = &edits->all[index];
        const bk_vim_text text = {.bytes = edit->text, .size = (uint32_t)edit->text_bytes};
        uint32_t at = bk_vim_text_find(text, 0, '\n');
        for (; at < text.size; at = bk_vim_text_find(text, at + 1U, '\n')) breaks += 1;
    }
    BK_ASSERT(breaks < BK_VIM_NOWHERE);
    return breaks;
}

/// The next lines of a `:g`.
static bool substitute_each(bk_vim_window *window, bk_vim_frame *frame, const substitute_how *how,
    bk_vim_text replacement) {
    const uint32_t most = frame->line_at + bk_vim_ex_lines_at_once(window, frame);
    const uint32_t used = window->vim->scratch.used;
    bk_vim_edits edits = bk_vim_edits_open(window);
    edits.are_replaced = true;
    edits.line = BK_VIM_EDITS_OF_LAST;
    uint32_t said = 0;
    uint32_t count = 0;
    uint32_t ahead = 0;
    uint32_t next = frame->line_at;
    for (; next < most; next += 1) {
        const uint32_t start = bk_vim_ex_global_line(frame, next);
        const uint32_t more = substitute_line(window, start, how, replacement, &edits, &ahead);
        if (more == BK_VIM_NOWHERE) {
            if (next == frame->line_at) return false;
            window->vim->scratch.is_full = false; // This one starts the next time.
            break;
        }
        count = more;
        if (count > window->vim->options.report) said = count;
    }
    BK_ASSERT(next > frame->line_at);
    const uint32_t line = bk_vim_ex_global_line(frame, next - 1U);
    const uint32_t last = count > 0 ? substitute_last(&edits)
                                    : bk_vim_edits_move(&edits, line, false);
    frame->line_at = next; // The edits move the lines that are left.
    if (edits.count > 0) {
        bk_vim_change_at(window, substitute_changed(window, &edits, edits.count - 1U));
    }
    if (!bk_vim_edits_apply(window, &edits)) return false;
    if (edits.count > 0) frame->has_replaced = true;
    if (count > 0) {
        const uint32_t row = bk_vim_place_of(window, last).row;
        const uint32_t breaks = substitute_breaks(&edits, edits.count - count);
        const uint32_t start = bk_vim_line_start(window, row > breaks ? row - breaks : 0U);
        bk_vim_change_marks(window, start, bk_vim_line_start(window, row));
    }
    bk_vim_scratch_return(&window->vim->scratch, used); // For the message.
    window->cursor = last;
    if (count > 0) bk_vim_ex_go(window, bk_vim_place_of(window, last).row);
    if (said > 0) substitute_say(window, said, 1, false);
    BK_ASSERT(window->cursor <= bk_vim_size(window));
    return true;
}

static bool substitute_do(bk_vim_window *window, const bk_vim_ex_range *range,
    const substitute_parts *parts, const substitute_how *how) {
    const uint32_t last = bk_vim_ex_row_last(window, range->last);
    BK_ASSERT(range->first <= range->last);
    if (substitute_joins(parts) && !window->vim->options.is_javascript) {
        const uint32_t rows = range->last - range->first + 1U;
        const uint32_t joined = range->last < last ? rows + 1U : rows;
        if (joined >= 2) return bk_vim_join(window, range->first, joined, false);
        bk_vim_ex_go_same(window, range->first);
        return true;
    }
    substitute_walk walk = {.from = bk_vim_line_start(window, range->first),
        .limit = bk_vim_line_end(window, range->last),
        .end = BK_VIM_NOWHERE,
        .last = BK_VIM_NOWHERE,
        .is_global = how->is_global,
        .only_looks = how->only_counts,
        .has_breaks = substitute_has_breaks(parts->pattern)};
    BK_ASSERT(walk.from <= walk.limit);
    if (how->asks && !how->only_counts) {
        return substitute_open(window, &walk, how, parts);
    }
    return substitute_all(window, &walk, how, parts->replacement);
}

bool bk_vim_ex_substitute(bk_vim_window *window, const bk_vim_ex_command *command) {
    bk_vim_scratch *scratch = &window->vim->scratch;
    substitute_parts parts = {0};
    substitute_how how = {0};
    bk_vim_ex_range range = command->range;
    BK_ASSERT(range.last <= bk_vim_row_last(window));
    if (!substitute_read(window, command, &parts)) return false;
    // They may be the ones that are kept, which are written now.
    parts.pattern = bk_vim_text_keep(scratch, parts.pattern);
    parts.written = bk_vim_text_keep(scratch, parts.written);
    parts.replacement = bk_vim_text_keep(scratch, parts.replacement);
    if (scratch->is_full) return false;
    if (!bk_vim_ex_count(window, &range, parts.count)) return false;
    if (!substitute_mean(window, parts.flags, &how)) return false;
    // Before it looks for anything, or asks: the pattern is still the one of before.
    if (!how.only_counts && !bk_vim_room_may_write(window)) return false;
    how.keeps_end = bk_vim_ex_leaves_end(window, &range);
    // Both may be made of the ones before, so who starts again needs those.
    bk_vim_search *search = &window->vim->search;
    const bk_vim_text old = bk_vim_text_keep(scratch, bk_vim_kept_text(&search->sub_replacement));
    const bk_vim_text old_text = bk_vim_text_keep(scratch, bk_vim_kept_text(&search->sub_text));
    const bk_vim_text old_pattern = bk_vim_text_keep(
        scratch, bk_vim_kept_text(&search->sub_pattern));
    const bk_vim_text old_flags = bk_vim_text_keep(scratch, bk_vim_kept_text(&search->sub_flags));
    // Before the new text is kept: a `~` in the pattern is the one of before.
    if (!bk_vim_match_set_range(window, parts.pattern, how.letters, how.keeps_end)) {
        // Vim remembers a pattern that makes no sense and its flags, but not what was to be
        // written.
        parts.written = old;
        parts.replacement = old_text;
        if (!scratch->is_full) (void)substitute_keep(window, &parts);
        return false;
    }
    if (!substitute_keep(window, &parts)) return false;
    const bool is_done = command->global != NULL
                             ? substitute_each(window, command->global, &how, parts.replacement)
                             : substitute_do(window, &range, &parts, &how);
    if (window->vim->room.is_lacking) {
        (void)bk_vim_kept_set(&search->sub_pattern, old_pattern);
        (void)bk_vim_kept_set(&search->sub_replacement, old);
        (void)bk_vim_kept_set(&search->sub_text, old_text);
        (void)bk_vim_kept_set(&search->sub_flags, old_flags);
    }
    return is_done;
}

#define BLK_UNSTABLE
#include "vim/patterns.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/utf8.h"

#include "vim/letters.h"
#include "vim/lines.h"
#include "vim/patterns_read.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The last line has a line break too, although the text ends there. It is only one: nothing that
// takes letters comes after it. The three are as long, so that one is written over another.
#define BREAK_OR_END BK_VIM_TEXT("(?:\\n|(?![^]))")
#define BREAK_ONLY BK_VIM_TEXT("(?:\\n|(?!)[^])")
#define BREAK_LOOKED_AT                                                                            \
    BK_VIM_TEXT("(?:(?![^])|\\n)") // As the first one, in what is only looked at.

#define BAD_SEARCH BK_VIM_TEXT("E383: Invalid search string: ")

bool bk_vim_reading_fail(bk_vim_reading *read, bk_vim_text error) {
    BK_ASSERT(error.size > 0);
    BK_ASSERT(read->at <= read->source.size);
    if (read->error.size == 0) read->error = error;
    return false;
}

bool bk_vim_pattern_folds(bk_vim_text source, bool ignores_case, bool is_smart) {
    bool has_capital = false;
    BK_ASSERT(source.bytes != NULL || source.size == 0);
    for (uint32_t at = 0; at < source.size; at = bk_vim_step_after(source, at)) {
        if (source.bytes[at] == '\\' && at + 1U < source.size) {
            at += 1;
            if (source.bytes[at] == 'c') return true;
            if (source.bytes[at] == 'C') return false;
            if (source.bytes[at] == '_' && at + 1U < source.size) at += 1; // `\_S` has two.
            if (source.bytes[at] != '%' || at + 1U >= source.size) continue;
            // The number of a letter has no case.
            const uint8_t kind = source.bytes[at + 1U];
            if (bk_vim_text_find(BK_VIM_TEXT("xuUod"), 0, kind) == 5U) continue;
            at += 1;
            while (at + 1U < source.size && bk_vim_is_hex(source.bytes[at + 1U])) at += 1;
            continue;
        }
        const uint32_t letter = bk_vim_letter_in(source, at);
        if (bk_vim_lower(letter) != letter) has_capital = true;
    }
    BK_ASSERT(!has_capital || source.size > 0);
    return ignores_case && !(is_smart && has_capital);
}

/// The `]` of a `[...]`, or the end of the text: `skip_anyof` of Vim. `at` is after the `[`.
static uint32_t patterns_collection_end(bk_vim_text text, uint32_t at) {
    const bk_vim_text escaped = BK_VIM_TEXT("]^-\\nrtebdoxuU");
    uint32_t end = at;
    BK_ASSERT(at <= text.size);
    if (end < text.size && text.bytes[end] == '^') end += 1;
    if (end < text.size && (text.bytes[end] == ']' || text.bytes[end] == '-')) end += 1;
    while (end < text.size && text.bytes[end] != ']') {
        const uint8_t byte = text.bytes[end];
        const uint8_t next = end + 1U < text.size ? text.bytes[end + 1U] : 0;
        end += 1;
        if (byte == '\\') {
            if (bk_vim_text_find(escaped, 0, next) < escaped.size) end += 1;
        } else if (byte == '-') { // What a range ends with.
            if (next != 0 && next != ']') end += 1;
        } else if (byte == '[') { // Its `]` is of the name, if it is one.
            const uint32_t name = bk_vim_reading_named(bk_vim_text_part(text, end - 1U, text.size));
            if (name > 0) end += name - 1U;
        }
    }
    BK_ASSERT(end <= text.size);
    return end;
}

/// Where the letter of a pattern that starts at a byte ends. One with a backslash is one, and so is
/// all of a `[...]`. `has_brackets` is whether a `[` opens it, and if not, it is `\[`.
static uint32_t patterns_letter_end(bk_vim_text text, uint32_t at, bool *has_brackets) {
    const uint8_t next = at + 1U < text.size ? text.bytes[at + 1U] : 0;
    BK_ASSERT(at < text.size);
    const bool is_escaped = text.bytes[at] == '\\';
    if (is_escaped ? next == '[' && !*has_brackets : text.bytes[at] == '[' && *has_brackets) {
        const uint32_t end = patterns_collection_end(text, at + (is_escaped ? 2U : 1U));
        return end < text.size ? end + 1U : end;
    }
    // Vim does not look at `\m` nor at `\M` here.
    if (is_escaped && next == 'v') *has_brackets = true;
    if (is_escaped && next == 'V') *has_brackets = false;
    return at + (is_escaped && at + 1U < text.size ? 2U : 1U);
}

uint32_t bk_vim_pattern_end(bk_vim_text text, uint32_t first, uint8_t sign, bool is_magic) {
    bool has_brackets = is_magic;
    uint32_t at = first;
    BK_ASSERT(first <= text.size);
    while (at < text.size && text.bytes[at] != sign)
        at = patterns_letter_end(text, at, &has_brackets);
    BK_ASSERT(at <= text.size);
    return at;
}

bk_vim_text bk_vim_pattern_between(
    bk_vim_scratch *scratch, bk_vim_text written, uint8_t sign, bool is_magic) {
    bool has_brackets = is_magic;
    BK_ASSERT(sign != 0);
    BK_ASSERT(written.bytes != NULL || written.size == 0);
    if (sign != '?' || written.size == 0) return written;
    bk_vim_build build = bk_vim_build_open(scratch);
    for (uint32_t at = 0; at < written.size;) {
        const uint32_t end = patterns_letter_end(written, at, &has_brackets);
        const bool is_sign = end == at + 2U && written.bytes[at] == '\\' &&
                             written.bytes[at + 1U] == '?';
        bk_vim_build_add(&build, bk_vim_text_part(written, is_sign ? at + 1U : at, end));
        at = end;
    }
    return bk_vim_build_text(&build);
}

static bool patterns_is_sign(uint32_t letter) {
    BK_ASSERT(letter <= 0x10FFFFU);
    BK_ASSERT('!' == 0x21);
    return letter > ' ' && letter < 0x7FU && letter != '_' && !bk_vim_is_alpha(letter) &&
           !bk_vim_is_digit(letter);
}

/// Whether a sign is special without a backslash.
static bool patterns_is_magic(const bk_vim_reading *read, uint32_t sign) {
    BK_ASSERT(patterns_is_sign(sign));
    const uint32_t magic = read->magic;
    BK_ASSERT(magic == 'v' || magic == 'm' || magic == 'M' || magic == 'V');
    if (magic == 'v') return true;
    if (magic == 'V') return false;
    if (sign == '^' || sign == '$') return true;
    return magic == 'm' && (sign == '.' || sign == '*' || sign == '[' || sign == '~');
}

static bk_vim_token patterns_next(bk_vim_reading *read) {
    const bk_vim_text source = read->source;
    while (read->at < source.size) {
        const uint32_t start = read->at;
        const uint32_t letter = bk_vim_letter_in(source, start);
        read->at = bk_vim_step_after(source, start);
        const bool is_escaped = letter == '\\' && read->at < source.size;
        if (!is_escaped) {
            const bool is_magic = patterns_is_sign(letter) && patterns_is_magic(read, letter) &&
                                  letter != '\\';
            return (bk_vim_token){.kind = is_magic ? BK_VIM_TOKEN_MAGIC : BK_VIM_TOKEN_LETTER,
                .letter = letter,
                .written = bk_vim_text_part(source, start, read->at)};
        }
        const uint32_t escaped = read->at;
        const uint32_t next = bk_vim_letter_in(source, escaped);
        read->at = bk_vim_step_after(source, escaped);
        BK_ASSERT(read->at <= source.size);
        if (next == 'v' || next == 'm' || next == 'M' || next == 'V') {
            read->magic = next;
            continue;
        }
        const bool is_name = bk_vim_is_alpha(next) || bk_vim_is_digit(next) || next == '_';
        if (is_name) return (bk_vim_token){.kind = BK_VIM_TOKEN_ESCAPE, .letter = next};
        // A backslash turns the meaning of a sign over.
        const bool is_magic = patterns_is_sign(next) && next != '\\' &&
                              !patterns_is_magic(read, next);
        return (bk_vim_token){.kind = is_magic ? BK_VIM_TOKEN_MAGIC : BK_VIM_TOKEN_LETTER,
            .letter = next,
            .written = bk_vim_text_part(source, escaped, read->at)};
    }
    BK_ASSERT(read->at == source.size);
    return (bk_vim_token){.kind = BK_VIM_TOKEN_END};
}

/// Whether a branch ends here, where `$` is the end of a line.
static bool patterns_ends(bk_vim_reading *read) {
    const uint32_t at = read->at;
    const uint32_t magic = read->magic;
    BK_ASSERT(at <= read->source.size);
    bk_vim_token next = patterns_next(read);
    // These say something of the whole pattern, and may be anywhere.
    while (next.kind == BK_VIM_TOKEN_ESCAPE && (next.letter == 'c' || next.letter == 'C')) {
        next = patterns_next(read);
    }
    read->at = at;
    read->magic = magic;
    BK_ASSERT(read->error.size == 0);
    if (next.kind == BK_VIM_TOKEN_END) return true;
    if (next.kind == BK_VIM_TOKEN_ESCAPE) return next.letter == 'n';
    return next.kind == BK_VIM_TOKEN_MAGIC &&
           (next.letter == '|' || next.letter == ')' || next.letter == '&');
}

/// Puts something before what is written from a place on.
static void patterns_insert(bk_vim_reading *read, uint32_t at, bk_vim_text text) {
    const uint32_t size = read->out.size;
    BK_ASSERT(at <= size);
    BK_ASSERT(text.size > 0);
    bk_vim_build_add(&read->out, text);
    if (read->out.size == size) return; // There is no room, and somebody will say it.
    bk_memory_move(read->out.bytes + at + text.size, read->out.bytes + at, size - at);
    bk_memory_copy(read->out.bytes + at, text.bytes, text.size);
}

/// Writes over each line break that may be the end of the text, from a place to another one.
static void patterns_breaks(bk_vim_reading *read, uint32_t first, uint32_t last, bk_vim_text as) {
    const bk_vim_text from = BREAK_OR_END;
    BK_ASSERT(as.size == from.size);
    BK_ASSERT(last <= read->out.size || read->out.scratch->is_full);
    if (read->out.scratch->is_full) return;
    const bk_vim_text written = bk_vim_build_text(&read->out);
    for (uint32_t at = first; at + from.size <= last;) {
        if (bk_vim_text_starts(bk_vim_text_part(written, at, last), from)) {
            bk_memory_copy(read->out.bytes + at, as.bytes, as.size);
            at += as.size;
        } else {
            at += 1;
        }
    }
}

/// The last atom is whole, for what comes now is no `*` nor the ones like it. If it takes letters,
/// the line breaks before it are not the end of the text.
static void patterns_settle(bk_vim_reading *read) {
    bk_vim_level *level = &read->levels[read->depth];
    const bool is_place = read->atom <= BK_VIM_ATOM_PLACE;
    BK_ASSERT(level->part <= read->out.size || read->out.scratch->is_full);
    if (is_place || read->atom_may_be_none) return;
    BK_ASSERT(read->atom_first >= level->part);
    patterns_breaks(read, level->part, read->atom_first, BREAK_ONLY);
    level->takes_some = true;
}

/// Nothing comes after the last atom. If it is one as `\_s`, the end of the text is one of its line
/// breaks. Inside of a group it is not, for there may be something after it.
static void patterns_end(bk_vim_reading *read) {
    const uint32_t first = read->atom_first;
    const bool is_repeated = read->atom == BK_VIM_ATOM_REPEATED;
    BK_ASSERT(read->depth == 0);
    BK_ASSERT(first <= read->out.size || read->out.scratch->is_full);
    if (read->break_last != first + 1U || read->at_break) return;
    if (read->how->ends_with_break) return;
    if (is_repeated && read->atom_has_all) read->found.has_ends = true;
    if (read->atom != BK_VIM_ATOM_LETTERS && !(is_repeated && read->atom_least == 1)) return;
    patterns_insert(read, first, BK_VIM_TEXT("(?:"));
    if (read->groups + 1U >= BLK_PATTERN_GROUPS_MAX) { // Nobody will know which of both it was.
        bk_vim_build_add(&read->out, BK_VIM_TEXT("|(?![^]))"));
        return;
    }
    read->groups += 1;
    read->found.end_group = (uint8_t)read->groups;
    bk_vim_build_add(&read->out, BK_VIM_TEXT("|()(?![^]))"));
}

/// How many `\n` are at the end of what is written. A cut between them is of no letter.
static uint32_t patterns_breaks_last(bk_vim_text written) {
    const bk_vim_text all[] = {BREAK_OR_END, BREAK_ONLY, BK_VIM_TEXT("()")};
    uint32_t count = 0;
    uint32_t size = written.size;
    bool goes_on = true;
    while (goes_on) {
        goes_on = false;
        for (uint32_t index = 0; index < 3 && !goes_on; index += 1) {
            const uint32_t bytes = all[index].size;
            goes_on = size >= bytes &&
                      bk_vim_text_is(bk_vim_text_part(written, size - bytes, size), all[index]);
            if (goes_on) size -= bytes;
            if (goes_on && index < 2) count += 1;
        }
    }
    BK_ASSERT(size <= written.size);
    BK_ASSERT(count <= written.size);
    return count;
}

/// Whether a match that ends with the text may have the end of the last line. After the cut of an
/// end, only if the line break was before it.
static void patterns_text_end(bk_vim_reading *read) {
    const bk_vim_text written = bk_vim_build_text(&read->out);
    const bk_vim_text from = BREAK_OR_END;
    const bool has_cut = read->found.ends != 0;
    BK_ASSERT(read->depth == 0);
    if (read->out.scratch->is_full) return;
    if (read->how->ends_with_break) return; // It is a letter of the text then.
    if (!has_cut && (read->found.has_ends || read->found.end_group > 0)) {
        read->found.takes_end = true;
        return;
    }
    read->found.end_group = 0;
    for (uint32_t at = 0; at + from.size <= written.size; at += 1) {
        if (!bk_vim_text_starts(bk_vim_text_part(written, at, written.size), from)) continue;
        const bk_vim_text after = bk_vim_text_part(written, at + from.size, written.size);
        if (!has_cut || bk_vim_text_starts(after, BK_VIM_TEXT("()"))) read->found.takes_end = true;
    }
    const uint32_t breaks = patterns_breaks_last(written);
    read->found.end_breaks = breaks > 0 ? breaks : 1U;
    BK_ASSERT(read->found.end_breaks > 0);
}

/// Something that is an atom by itself.
static bool patterns_atom(bk_vim_reading *read, bk_vim_text text, bk_vim_atom atom) {
    BK_ASSERT(text.size > 0);
    BK_ASSERT(atom != BK_VIM_ATOM_NONE);
    read->atom_first = read->out.size;
    bk_vim_build_add(&read->out, text);
    read->atom = atom;
    read->at_start = false;
    read->at_break = false;
    return true;
}

/// A letter that was written with its marks.
static bool patterns_marked(bk_vim_reading *read, uint32_t letter, bk_vim_text written) {
    const uint32_t first = read->out.size;
    const uint32_t bytes = bk_utf8_point_bytes(letter);
    BK_ASSERT(written.size > bytes);
    bk_vim_build_add(&read->out, BK_VIM_TEXT("(?:"));
    bk_vim_reading_letter(&read->out, letter);
    bk_vim_build_add(&read->out, bk_vim_text_part(written, bytes, written.size));
    (void)patterns_atom(read, BK_VIM_TEXT(")"), BK_VIM_ATOM_LETTERS);
    read->atom_first = first;
    BK_ASSERT(first <= read->out.size);
    return true;
}

static bool patterns_letter(bk_vim_reading *read, uint32_t letter) {
    BK_ASSERT(letter <= 0x10FFFFU);
    read->atom_first = read->out.size;
    bk_vim_reading_letter(&read->out, letter);
    read->atom = BK_VIM_ATOM_LETTERS;
    read->at_start = false;
    read->at_break = false;
    BK_ASSERT(read->atom_first <= read->out.size);
    return true;
}

static bool patterns_open(bk_vim_reading *read, bool is_group) {
    BK_ASSERT(read->depth < BK_VIM_PATTERN_DEPTH);
    if (read->depth + 1U == BK_VIM_PATTERN_DEPTH) {
        return bk_vim_reading_fail(read, BK_VIM_TEXT("E363: Pattern uses too much memory: "));
    }
    read->depth += 1;
    bk_vim_level *level = &read->levels[read->depth];
    *level = (bk_vim_level){.group = read->out.size, .groups_before = read->groups};
    if (is_group) {
        read->groups += 1;
        read->groups_vim += 1;
        if (read->groups_vim > 9U)
            return bk_vim_reading_fail(read, BK_VIM_TEXT("E51: Too many \\("));
        read->found.all[read->groups_vim] = (uint8_t)read->groups;
        level->number = read->groups_vim;
    }
    bk_vim_build_add(&read->out, is_group ? BK_VIM_TEXT("(") : BK_VIM_TEXT("(?:"));
    level->part = read->out.size;
    level->groups_part = read->groups;
    read->atom = BK_VIM_ATOM_NONE;
    read->at_start = true;
    read->at_break = false;
    return true;
}

static bool patterns_close(bk_vim_reading *read) {
    BK_ASSERT(read->depth < BK_VIM_PATTERN_DEPTH);
    if (read->depth == 0) return bk_vim_reading_fail(read, BK_VIM_TEXT("E55: Unmatched \\)"));
    const bk_vim_level *level = &read->levels[read->depth];
    const uint32_t first = level->group;
    read->depth -= 1;
    read->atom_may_be_none = level->may_take_none || !level->takes_some;
    read->atom_groups = read->groups - level->groups_before;
    if (read->atom_may_be_none) read->groups_none |= 1U << level->number;
    bk_vim_build_add(&read->out, BK_VIM_TEXT(")"));
    read->atom_first = first;
    read->atom = BK_VIM_ATOM_LETTERS;
    read->at_start = false;
    read->at_break = false;
    BK_ASSERT(first <= read->out.size);
    return true;
}

/// What is only looked at cuts nothing: a cut before the match would give the same match for ever.
/// The two engines of Vim do not agree there, and the one that it takes does this.
static void patterns_forget_cuts(bk_vim_reading *read, uint32_t groups_before) {
    BK_ASSERT(groups_before <= read->groups);
    BK_ASSERT((read->found.starts & read->found.ends) == 0);
    // The bit of a group is its number, and the zero is the whole match.
    const uint32_t kept = groups_before < 31U ? (2U << groups_before) - 1U : UINT32_MAX;
    read->found.starts &= kept;
    read->found.ends &= kept;
}

/// `\|` and `\&`.
static bool patterns_branch(bk_vim_reading *read, bool is_and) {
    bk_vim_level *level = &read->levels[read->depth];
    BK_ASSERT(level->part <= read->out.size);
    if (is_and) {
        // What comes after starts in the same place.
        patterns_forget_cuts(read, level->groups_part);
        patterns_insert(read, level->part, BK_VIM_TEXT("(?="));
        bk_vim_build_add(&read->out, BK_VIM_TEXT(")"));
    } else {
        if (read->depth == 0) patterns_end(read);
        bk_vim_build_add(&read->out, BK_VIM_TEXT("|"));
        level->may_take_none = level->may_take_none || !level->takes_some;
    }
    level->takes_some = false;
    level->part = read->out.size;
    level->groups_part = read->groups;
    read->atom = BK_VIM_ATOM_NONE;
    read->at_start = true;
    read->at_break = false;
    BK_ASSERT(level->group <= level->part);
    return true;
}

typedef struct patterns_times {
    uint32_t least;
    uint32_t most; // BK_VIM_NOWHERE is all.
    bool is_lazy;
} patterns_times;

/// The `n,m}` of `\{n,m}`.
static bool patterns_brace(bk_vim_reading *read, patterns_times *times) {
    const bk_vim_text source = read->source;
    BK_ASSERT(times->most == BK_VIM_NOWHERE);
    if (read->at < source.size && source.bytes[read->at] == '-') {
        times->is_lazy = true;
        read->at += 1;
    }
    const uint32_t least = bk_vim_number_read(source, &read->at);
    const bool has_comma = read->at < source.size && source.bytes[read->at] == ',';
    uint32_t most = has_comma ? BK_VIM_NOWHERE : least;
    if (has_comma) {
        read->at += 1;
        most = bk_vim_number_read(source, &read->at);
    }
    if (read->at < source.size && source.bytes[read->at] == '\\') read->at += 1;
    if (read->at >= source.size || source.bytes[read->at] != '}') return false;
    read->at += 1;
    times->least = least == BK_VIM_NOWHERE ? 0U : least;
    times->most = most;
    if (times->most < times->least) { // Vim takes them in any order.
        const uint32_t swapped = times->least;
        times->least = times->most;
        times->most = swapped;
    }
    BK_ASSERT(times->least <= times->most);
    return true; // Who reads what this writes says which ones are too many.
}

/// How long an atom may be to be written twice. Each group around it does it again.
#define TWICE_BYTES_MAX 256U

/// Only the last turn of an atom may take the end of the text as a line break. The ones that have
/// to be before it are written apart: `\n\{3,}` is two line breaks, and then one or more. An atom
/// with groups inside is not written twice, so in it the end of the text counts for nothing.
static void patterns_repeat_breaks(bk_vim_reading *read, patterns_times *times) {
    bk_vim_build *out = &read->out;
    const uint32_t first = read->atom_first;
    BK_ASSERT(times->least > 1);
    BK_ASSERT(first <= out->size || out->scratch->is_full);
    if (out->scratch->is_full) return;
    const bk_vim_text atom = bk_vim_text_part(bk_vim_build_text(out), first, out->size);
    uint32_t at = 0;
    while (at < atom.size &&
           !bk_vim_text_starts(bk_vim_text_part(atom, at, atom.size), BREAK_OR_END)) {
        at += 1;
    }
    if (at == atom.size) return; // It has none.
    const bool is_group = atom.size > 1U && atom.bytes[0] == '(' && atom.bytes[1] != '?';
    if (atom.size > TWICE_BYTES_MAX || read->atom_groups > (is_group ? 1U : 0U)) {
        patterns_breaks(read, first, out->size, BREAK_ONLY);
        return;
    }
    bk_vim_build before = bk_vim_build_open(out->scratch);
    if (is_group) bk_vim_build_add(&before, BK_VIM_TEXT("(?:"));
    bk_vim_build_add(&before, bk_vim_text_part(atom, is_group ? 1U : 0U, atom.size));
    bk_vim_build_letter(&before, '{');
    bk_vim_build_number(&before, times->least - 1U, 10);
    bk_vim_build_letter(&before, '}');
    if (out->scratch->is_full) return;
    patterns_insert(read, first, bk_vim_build_text(&before));
    patterns_breaks(read, first, first + before.size, BREAK_ONLY);
    if (times->most != BK_VIM_NOWHERE) times->most -= times->least - 1U;
    times->least = 1;
}

/// `*` and the others, after an atom.
static bool patterns_repeat(bk_vim_reading *read, uint32_t sign) {
    patterns_times times = {.most = BK_VIM_NOWHERE};
    BK_ASSERT(sign != 0);
    const bool is_place = read->atom == BK_VIM_ATOM_PLACE;
    if (read->atom != BK_VIM_ATOM_LETTERS && !is_place) {
        return bk_vim_reading_fail(read, read->atom == BK_VIM_ATOM_REPEATED
                                             ? BK_VIM_TEXT("E61: Nested ")
                                             : BK_VIM_TEXT("E64: Nothing to repeat: "));
    }
    read->atom = BK_VIM_ATOM_REPEATED;
    if (sign == '{' && !patterns_brace(read, &times)) {
        return bk_vim_reading_fail(read, BK_VIM_TEXT("E554: Syntax error in \\{...}"));
    }
    if (is_place) { // `\_^*`: what looks at the letters around it cannot be repeated by itself.
        patterns_insert(read, read->atom_first, BK_VIM_TEXT("(?:"));
        bk_vim_build_letter(&read->out, ')');
        read->atom_may_be_none = true;
    }
    if (sign == '+') times.least = 1;
    if (sign == '=' || sign == '?') times.most = 1;
    if (times.least > 1 && !read->atom_may_be_none) patterns_repeat_breaks(read, &times);
    read->atom_least = times.least;
    if (times.least == 0) read->atom_may_be_none = true;
    read->atom_has_all = times.most == BK_VIM_NOWHERE && !times.is_lazy;
    if (read->atom_has_all && read->break_last > read->atom_first) read->found.has_breaks = true;
    bk_vim_build *out = &read->out;
    bk_vim_build_letter(out, '{');
    bk_vim_build_number(out, times.least, 10);
    bk_vim_build_letter(out, ',');
    if (times.most != BK_VIM_NOWHERE) bk_vim_build_number(out, times.most, 10);
    bk_vim_build_letter(out, '}');
    if (times.is_lazy) bk_vim_build_letter(out, '?');
    BK_ASSERT(read->atom_first <= out->size);
    return true;
}

/// `\@=` and the others: what is before it is only looked at.
static bool patterns_look(bk_vim_reading *read) {
    const uint32_t digits = read->at;
    (void)bk_vim_number_read(read->source, &read->at);
    const bk_vim_text limit = bk_vim_text_part(read->source, digits, read->at);
    const bk_vim_text rest = bk_vim_text_part(read->source, read->at, read->source.size);
    static const struct {
        bk_vim_text sign;
        bk_vim_text start;
    } looks[] = {{{(const uint8_t *)"=", 1, false}, {(const uint8_t *)"(?=", 3, false}},
        {{(const uint8_t *)"!", 1, false}, {(const uint8_t *)"(?!", 3, false}},
        {{(const uint8_t *)"<=", 2, false}, {(const uint8_t *)"(?<=", 4, false}},
        {{(const uint8_t *)"<!", 2, false}, {(const uint8_t *)"(?<!", 4, false}}};
    BK_ASSERT(read->at <= read->source.size);
    if (read->atom == BK_VIM_ATOM_NONE) {
        return bk_vim_reading_fail(read, BK_VIM_TEXT("E64: Nothing to repeat: "));
    }
    for (uint32_t index = 0; index < sizeof(looks) / sizeof(looks[0]); index += 1) {
        if (!bk_vim_text_starts(rest, looks[index].sign)) continue;
        read->at += looks[index].sign.size;
        patterns_forget_cuts(read, read->groups - read->atom_groups);
        patterns_breaks(read, read->atom_first, read->out.size, BREAK_LOOKED_AT);
        // `\@3<=` looks only so far back. As in Vim, the number of a `\@3=` says nothing.
        const bool is_back = looks[index].sign.size == 2;
        const uint32_t sign = looks[index].start.size - 1U;
        if (is_back) {
            patterns_insert(
                read, read->atom_first, bk_vim_text_part(looks[index].start, sign, sign + 1U));
            if (limit.size > 0) patterns_insert(read, read->atom_first, limit);
            patterns_insert(read, read->atom_first, bk_vim_text_part(looks[index].start, 0, sign));
        } else {
            patterns_insert(read, read->atom_first, looks[index].start);
        }
        bk_vim_build_letter(&read->out, ')');
        read->atom = BK_VIM_ATOM_ONCE;
        BK_ASSERT(read->at <= read->source.size);
        return true;
    }
    return bk_vim_reading_fail(read, BAD_SEARCH);
}

/// After `\%`.
static bool patterns_percent(bk_vim_reading *read) {
    const bk_vim_text source = read->source;
    if (read->at >= source.size) return bk_vim_reading_fail(read, BAD_SEARCH);
    const uint32_t kind = source.bytes[read->at];
    BK_ASSERT(read->error.size == 0);
    read->at += 1;
    if (kind == '(') return patterns_open(read, false);
    if (kind == '^') return patterns_atom(read, BK_VIM_TEXT("(?<![^])"), BK_VIM_ATOM_PLACE);
    if (kind == '$') {
        return patterns_atom(read,
            read->how->ends_with_break ? BK_VIM_TEXT("(?!\\n[^]|[^\\n])") : BK_VIM_TEXT("(?![^])"),
            BK_VIM_ATOM_PLACE);
    }
    const bool is_code = kind == 'd' || kind == 'x' || kind == 'u' || kind == 'U' || kind == 'o';
    const uint32_t letter = is_code ? bk_vim_reading_code(read, kind) : BK_VIM_NOWHERE;
    if (letter == BK_VIM_NOWHERE) return bk_vim_reading_fail(read, BAD_SEARCH);
    BK_ASSERT(letter <= 0x10FFFFU);
    // Vim keeps a zero byte of a line as the letter 10, so by its number that one is no line break.
    return patterns_letter(read, letter == '\n' ? 0U : letter);
}

/// `~`: the text of the last `:s`, letter by letter.
static bool patterns_last(bk_vim_reading *read) {
    const bk_vim_text last = read->how->last;
    BK_ASSERT(last.bytes != NULL || last.size == 0);
    if (last.size == 0) {
        return bk_vim_reading_fail(
            read, BK_VIM_TEXT("E33: No previous substitute regular expression"));
    }
    const uint32_t first = read->out.size;
    bk_vim_build_add(&read->out, BK_VIM_TEXT("(?:"));
    for (uint32_t at = 0; at < last.size; at = bk_vim_step_after(last, at)) {
        bk_vim_reading_letter(&read->out, bk_vim_letter_in(last, at));
    }
    (void)patterns_atom(read, BK_VIM_TEXT(")"), BK_VIM_ATOM_LETTERS);
    read->atom_first = first;
    BK_ASSERT(first <= read->out.size);
    return true;
}

static bool patterns_sign(bk_vim_reading *read, uint32_t sign) {
    BK_ASSERT(patterns_is_sign(sign));
    BK_ASSERT(read->depth < BK_VIM_PATTERN_DEPTH);
    switch (sign) {
    case '^': {
        if (!read->at_start && !read->at_break) return patterns_letter(read, '^');
        const bool at_start = read->at_start;
        (void)patterns_atom(read, BK_VIM_TEXT("(?<![^\\n])"), BK_VIM_ATOM_PLACE);
        read->at_start = at_start; // A `*` after it is a letter.
        return true;
    }
    case '$':
        if (read->magic != 'v' && !patterns_ends(read)) return patterns_letter(read, '$');
        return patterns_atom(read, BK_VIM_TEXT("(?![^\\n])"), BK_VIM_ATOM_PLACE);
    case '.':
        return patterns_atom(read, BK_VIM_TEXT("[^\\n]"), BK_VIM_ATOM_LETTERS);
    case '*':
        if (!read->at_start || read->atom == BK_VIM_ATOM_ONCE) return patterns_repeat(read, sign);
        return patterns_letter(read, '*');
    case '+':
    case '=':
    case '?':
    case '{':
        return patterns_repeat(read, sign);
    case '[':
        return bk_vim_reading_collection(read, false);
    case '~':
        return patterns_last(read);
    case '(':
        return patterns_open(read, true);
    case ')':
        return patterns_close(read);
    case '|':
    case '&':
        return patterns_branch(read, sign == '&');
    case '%':
        return patterns_percent(read);
    case '@':
        return patterns_look(read);
    case '<':
    case '>':
        bk_vim_reading_word(read, sign == '<');
        return true;
    default:
        return patterns_letter(read, sign);
    }
}

/// `zs` and `ze` after a backslash: an empty group, whose place is what the match has.
static bool patterns_cut(bk_vim_reading *read) {
    const uint32_t kind = read->at < read->source.size ? read->source.bytes[read->at] : 0U;
    BK_ASSERT(read->at <= read->source.size);
    if (kind != 's' && kind != 'e') return bk_vim_reading_fail(read, BAD_SEARCH);
    read->at += 1;
    read->groups += 1;
    // One with more groups than fit is refused by who reads what this writes.
    const uint32_t bit = read->groups < 32U ? 1U << read->groups : 0U;
    if (kind == 's') read->found.starts |= bit;
    if (kind == 'e') read->found.ends |= bit;
    const bool at_start = read->at_start;
    (void)patterns_atom(read, BK_VIM_TEXT("()"), BK_VIM_ATOM_ONCE);
    read->atom_groups = 1;
    read->at_start = at_start;
    BK_ASSERT(read->groups > 0);
    return true;
}

/// A backslash and `1`. A digit after it is another letter.
static bool patterns_reference(bk_vim_reading *read, uint32_t digit) {
    BK_ASSERT(digit >= '1');
    BK_ASSERT(digit <= '9');
    const uint32_t group = digit - '0';
    if (group > read->groups_vim) {
        return bk_vim_reading_fail(read, BK_VIM_TEXT("E65: Illegal back reference"));
    }
    const uint32_t first = read->out.size;
    bk_vim_build_add(&read->out, BK_VIM_TEXT("(?:\\"));
    bk_vim_build_number(&read->out, read->found.all[group], 10);
    (void)patterns_atom(read, BK_VIM_TEXT(")"), BK_VIM_ATOM_LETTERS);
    read->atom_first = first;
    read->atom_may_be_none = (read->groups_none & (1U << group)) != 0;
    return true;
}

/// After `\_`.
static bool patterns_under(bk_vim_reading *read) {
    if (read->at >= read->source.size) return bk_vim_reading_fail(read, BAD_SEARCH);
    const uint32_t kind = read->source.bytes[read->at];
    BK_ASSERT(read->error.size == 0);
    read->at += 1;
    if (kind == '^') {
        return patterns_atom(read, BK_VIM_TEXT("(?<![^\\n])"), BK_VIM_ATOM_PLACE);
    }
    if (kind == '$') return patterns_atom(read, BK_VIM_TEXT("(?![^\\n])"), BK_VIM_ATOM_PLACE);
    read->break_last = read->out.size + 1U;
    if (kind == '.') return patterns_atom(read, BK_VIM_TEXT("[^]"), BK_VIM_ATOM_LETTERS);
    if (kind == '[') return bk_vim_reading_collection(read, true);
    BK_ASSERT(read->at <= read->source.size);
    return bk_vim_reading_class(read, kind, true) || bk_vim_reading_fail(read, BAD_SEARCH);
}

static bool patterns_escape(bk_vim_reading *read, uint32_t letter) {
    BK_ASSERT(letter < 0x80U);
    BK_ASSERT(read->error.size == 0);
    if (bk_vim_reading_class(read, letter, false)) return true;
    switch (letter) {
    case 'n':
        (void)patterns_atom(
            read, read->how->ends_with_break ? BREAK_ONLY : BREAK_OR_END, BK_VIM_ATOM_LETTERS);
        read->break_last = read->atom_first + 1U;
        read->at_break = true;
        return true;
    case 't':
        return patterns_letter(read, '\t');
    case 'e':
        return patterns_letter(read, 0x1B);
    case 'r':
        return patterns_letter(read, '\r');
    case 'b':
        return patterns_letter(read, 0x08);
    case 'z':
        return patterns_cut(read);
    case '_':
        return patterns_under(read);
    default:
        break;
    }
    if (letter >= '1' && letter <= '9') return patterns_reference(read, letter);
    // `\Z` is not here. Any other one means nothing, and is a letter as if it had no backslash.
    return letter == 'Z' ? bk_vim_reading_fail(read, BAD_SEARCH) : patterns_letter(read, letter);
}

/// Whether a token goes on with the atom before it.
static bool patterns_goes_on(bk_vim_token token) {
    const bk_vim_text repeats = BK_VIM_TEXT("*+=?{@");
    BK_ASSERT(token.letter <= 0x10FFFFU);
    if (token.kind != BK_VIM_TOKEN_MAGIC) return false;
    BK_ASSERT(token.letter < 0x80U);
    return bk_vim_text_find(repeats, 0, (uint8_t)token.letter) < repeats.size;
}

/// Reads one token. False at the end, or with an error.
static bool patterns_step(bk_vim_reading *read) {
    const bk_vim_token token = patterns_next(read);
    BK_ASSERT(read->error.size == 0);
    BK_ASSERT(read->at <= read->source.size);
    const bool is_case = token.kind == BK_VIM_TOKEN_ESCAPE &&
                         (token.letter == 'c' || token.letter == 'C');
    if (is_case) return true; // It is already known, for the whole pattern.
    if (token.kind == BK_VIM_TOKEN_MAGIC && token.letter == '%' && read->at < read->source.size &&
        read->source.bytes[read->at] == 'C') {
        read->at += 1; // `\%C` is about marks, and here they are always of their letter.
        return true;
    }
    if (!patterns_goes_on(token)) {
        patterns_settle(read);
        read->atom_may_be_none = false;
        read->atom_groups = 0;
    }
    if (token.kind == BK_VIM_TOKEN_LETTER) {
        const bool has_marks = token.written.size > bk_utf8_point_bytes(token.letter);
        return has_marks ? patterns_marked(read, token.letter, token.written)
                         : patterns_letter(read, token.letter);
    }
    if (token.kind == BK_VIM_TOKEN_MAGIC) return patterns_sign(read, token.letter);
    if (token.kind == BK_VIM_TOKEN_ESCAPE) return patterns_escape(read, token.letter);
    if (read->depth > 0) return bk_vim_reading_fail(read, BK_VIM_TEXT("E54: Unmatched \\("));
    return false;
}

bk_vim_pattern bk_vim_pattern_read(
    bk_vim_scratch *scratch, bk_vim_text source, const bk_vim_pattern_how *how) {
    BK_ASSERT(source.bytes != NULL || source.size == 0);
    BK_ASSERT(how->keywords != NULL);
    bk_vim_reading read = {.how = how,
        .source = source,
        .magic = how->is_magic ? 'm' : 'M',
        .out = bk_vim_build_open(scratch),
        .folds = bk_vim_pattern_folds(source, how->ignores_case, how->is_smart),
        .at_start = true};
    // `\%#=1` chooses one of the engines of Vim, and here there is only one.
    const bool has_engine = source.size > 4U && source.bytes[4] >= '0' && source.bytes[4] <= '2';
    if (has_engine && bk_vim_text_starts(source, BK_VIM_TEXT("\\%#="))) read.at = 5;
    bool goes_on = true;
    while (goes_on) goes_on = patterns_step(&read);
    // Only `\v` or `\c`: it is found everywhere.
    if (source.size > 0 && read.out.size == 0) bk_vim_build_add(&read.out, BK_VIM_TEXT("(?:)"));
    if (read.error.size == 0) patterns_end(&read);
    if (read.error.size == 0) patterns_text_end(&read);
    read.found.takes_some = read.levels[0].takes_some && !read.levels[0].may_take_none;
    return (bk_vim_pattern){.source = bk_vim_build_text(&read.out),
        .groups = read.found,
        .ignores_case = read.folds,
        .error = read.error};
}

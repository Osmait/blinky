#include "edit/snippet_variables.h"

#include "base/assert.h"
#include "base/divide.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/comments.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/moves.h"
#include "edit/path_name.h"
#include "edit/snippet.h"
#include "edit/snippet_change.h"
#include "edit/snippet_parse.h"
#include "edit/spots.h"
#include "edit/word_at.h"
#include "rules/language.h"
#include "rules/names.h"
#include "rules/pattern_set.h"
#include "text/document.h"
#include "text/reader.h"
#include "text/source.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MS_OF_DAY 86400000
#define DAYS_OF_ERA 146097      // 400 years.
#define DAYS_BEFORE_1970 719468 // From the first of March of the year 0.
#define DIGITS_MAX 20U

typedef enum variable_kind {
    VARIABLE_PATH,
    VARIABLE_FILE,
    VARIABLE_FILE_BASE,
    VARIABLE_FOLDER,
    VARIABLE_FOLDER_BASE,
    VARIABLE_RELATIVE_PATH,
    VARIABLE_CLIPBOARD,
    VARIABLE_SELECTION,
    VARIABLE_SELECTED_TEXT,
    VARIABLE_LINE,
    VARIABLE_WORD,
    VARIABLE_LINE_INDEX,
    VARIABLE_LINE_NUMBER,
    VARIABLE_CURSOR_INDEX,
    VARIABLE_CURSOR_NUMBER,
    VARIABLE_COMMENT_LINE,
    VARIABLE_COMMENT_START,
    VARIABLE_COMMENT_END,
    VARIABLE_YEAR,
    VARIABLE_YEAR_SHORT,
    VARIABLE_MONTH,
    VARIABLE_DATE,
    VARIABLE_HOUR,
    VARIABLE_MINUTE,
    VARIABLE_SECOND,
    VARIABLE_MILLISECOND,
    VARIABLE_DAY_NAME,
    VARIABLE_DAY_SHORT,
    VARIABLE_MONTH_NAME,
    VARIABLE_MONTH_SHORT,
    VARIABLE_SECONDS_UNIX,
    VARIABLE_MILLISECONDS_UNIX,
    VARIABLE_ZONE_OFFSET,
    VARIABLE_ZONE_NAME,
    VARIABLE_WORKSPACE_NAME,
    VARIABLE_WORKSPACE_FOLDER,
    VARIABLE_RANDOM,
    VARIABLE_RANDOM_HEX,
    VARIABLE_UUID,
    VARIABLE_NONE, // Nobody knows it.
} variable_kind;

static const char variable_names[VARIABLE_NONE][28] = {
    [VARIABLE_PATH] = "TM_FILEPATH",
    [VARIABLE_FILE] = "TM_FILENAME",
    [VARIABLE_FILE_BASE] = "TM_FILENAME_BASE",
    [VARIABLE_FOLDER] = "TM_DIRECTORY",
    [VARIABLE_FOLDER_BASE] = "TM_DIRECTORY_BASE",
    [VARIABLE_RELATIVE_PATH] = "RELATIVE_FILEPATH",
    [VARIABLE_CLIPBOARD] = "CLIPBOARD",
    [VARIABLE_SELECTION] = "SELECTION",
    [VARIABLE_SELECTED_TEXT] = "TM_SELECTED_TEXT",
    [VARIABLE_LINE] = "TM_CURRENT_LINE",
    [VARIABLE_WORD] = "TM_CURRENT_WORD",
    [VARIABLE_LINE_INDEX] = "TM_LINE_INDEX",
    [VARIABLE_LINE_NUMBER] = "TM_LINE_NUMBER",
    [VARIABLE_CURSOR_INDEX] = "CURSOR_INDEX",
    [VARIABLE_CURSOR_NUMBER] = "CURSOR_NUMBER",
    [VARIABLE_COMMENT_LINE] = "LINE_COMMENT",
    [VARIABLE_COMMENT_START] = "BLOCK_COMMENT_START",
    [VARIABLE_COMMENT_END] = "BLOCK_COMMENT_END",
    [VARIABLE_YEAR] = "CURRENT_YEAR",
    [VARIABLE_YEAR_SHORT] = "CURRENT_YEAR_SHORT",
    [VARIABLE_MONTH] = "CURRENT_MONTH",
    [VARIABLE_DATE] = "CURRENT_DATE",
    [VARIABLE_HOUR] = "CURRENT_HOUR",
    [VARIABLE_MINUTE] = "CURRENT_MINUTE",
    [VARIABLE_SECOND] = "CURRENT_SECOND",
    [VARIABLE_MILLISECOND] = "CURRENT_MILLISECOND",
    [VARIABLE_DAY_NAME] = "CURRENT_DAY_NAME",
    [VARIABLE_DAY_SHORT] = "CURRENT_DAY_NAME_SHORT",
    [VARIABLE_MONTH_NAME] = "CURRENT_MONTH_NAME",
    [VARIABLE_MONTH_SHORT] = "CURRENT_MONTH_NAME_SHORT",
    [VARIABLE_SECONDS_UNIX] = "CURRENT_SECONDS_UNIX",
    [VARIABLE_MILLISECONDS_UNIX] = "CURRENT_MILLISECONDS_UNIX",
    [VARIABLE_ZONE_OFFSET] = "CURRENT_TIMEZONE_OFFSET",
    [VARIABLE_ZONE_NAME] = "CURRENT_TIMEZONE_NAME",
    [VARIABLE_WORKSPACE_NAME] = "WORKSPACE_NAME",
    [VARIABLE_WORKSPACE_FOLDER] = "WORKSPACE_FOLDER",
    [VARIABLE_RANDOM] = "RANDOM",
    [VARIABLE_RANDOM_HEX] = "RANDOM_HEX",
    [VARIABLE_UUID] = "UUID",
};

static const char variable_days[7][10] = {
    "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
static const char variable_months[12][10] = {"January", "February", "March", "April", "May", "June",
    "July", "August", "September", "October", "November", "December"};

// A variable that is being resolved.
typedef struct variable_ask {
    bk_snippet_room *room;
    const bk_snippet_place *place;
    uint32_t marker;
    const bk_slice *before; // The last text before it, or NULL.
} variable_ask;

static bk_name variable_text(const char *text, uint32_t bytes_max) {
    BK_ASSERT(text != NULL);
    uint32_t size = 0;
    while (size < bytes_max && text[size] != 0) size += 1U;
    BK_ASSERT(size > 0);
    return (bk_name){.text = (const uint8_t *)text, .size = size};
}

static variable_kind variable_kind_of(bk_name name) {
    BK_ASSERT(name.text != NULL || name.size == 0);
    uint32_t kind = 0;
    for (; kind < (uint32_t)VARIABLE_NONE; kind += 1U) {
        const bk_name one = variable_text(variable_names[kind], sizeof(variable_names[kind]));
        if (one.size == name.size && bk_memory_is_equal(one.text, name.text, name.size)) break;
    }
    BK_ASSERT(kind <= (uint32_t)VARIABLE_NONE);
    return (variable_kind)kind;
}

// A text that the app gives. False if it does not know it.
static bool variable_given(bk_snippet_room *room, bk_name text, bk_slice *value) {
    BK_ASSERT(value != NULL);
    BK_ASSERT(text.text != NULL || text.size == 0);
    if (text.text == NULL) return false;
    *value = bk_snippet_put(room, text);
    return true;
}

bool bk_snippet_copy(
    bk_snippet_room *room, const bk_reader *reader, uint64_t start, uint64_t end, bk_slice *value) {
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= UINT32_MAX);
    const uint32_t bytes = (uint32_t)(end - start);
    *value = (bk_slice){.start = room->text_count, .bytes = 0};
    if (bytes == 0) return true;
    uint8_t *to = bk_snippet_reserve(room, bytes);
    if (to == NULL) return false;
    value->bytes = bytes;
    const uint64_t copied = bk_reader_copy(reader, (bk_byte){(uint32_t)start}, to, bytes);
    BK_ASSERT(copied == bytes);
    return true;
}

// Numbers ----------------------------------------------------------------------------------------

// In base ten, with zeros before it up to `width`. The sign goes first.
static bk_slice variable_number(bk_snippet_room *room, int64_t number, uint32_t width) {
    uint8_t digits[DIGITS_MAX];
    BK_ASSERT(width <= DIGITS_MAX);
    BK_ASSERT(number > INT64_MIN);
    uint64_t left = (uint64_t)(number < 0 ? -number : number);
    uint32_t at = DIGITS_MAX;
    while (left > 0 || at == DIGITS_MAX || DIGITS_MAX - at < width) {
        const bk_divided divided = bk_divide(left, 10);
        left = divided.whole;
        at -= 1U;
        digits[at] = (uint8_t)('0' + divided.rest);
    }
    if (number < 0) {
        BK_ASSERT(at > 0);
        at -= 1U;
        digits[at] = '-';
    }
    return bk_snippet_put(room, (bk_name){.text = &digits[at], .size = DIGITS_MAX - at});
}

// A number of 64 bits from one of the app: `splitmix64`. The app gives what is random.
static uint64_t variable_random(uint64_t *state) {
    BK_ASSERT(state != NULL);
    *state += 0x9E3779B97F4A7C15U;
    uint64_t mixed = *state;
    mixed = (mixed ^ (mixed >> 30U)) * 0xBF58476D1CE4E5B9U;
    mixed = (mixed ^ (mixed >> 27U)) * 0x94D049BB133111EBU;
    return mixed ^ (mixed >> 31U);
}

static uint8_t variable_hex(uint64_t bits) {
    const uint8_t digit = (uint8_t)(bits & 15U);
    BK_ASSERT(digit < 16);
    const uint8_t letter = digit < 10 ? (uint8_t)('0' + digit) : (uint8_t)('a' + digit - 10);
    BK_ASSERT(letter != 0);
    return letter;
}

// `RANDOM` and `RANDOM_HEX` are six digits, and `UUID` is one of version 4.
static bool variable_random_text(const variable_ask *ask, variable_kind kind, bk_slice *value) {
    bk_snippet_values *values = ask->place->values;
    BK_ASSERT(kind >= VARIABLE_RANDOM);
    BK_ASSERT(kind <= VARIABLE_UUID);
    if (!values->has_random) return false;
    uint8_t text[36];
    uint64_t bits = variable_random(&values->random[0]);
    if (kind != VARIABLE_UUID) {
        for (uint32_t at = 0; at < 6; at += 1U) {
            const bk_divided divided = bk_divide(bits, kind == VARIABLE_RANDOM ? 10U : 16U);
            bits = divided.whole;
            text[at] = variable_hex(divided.rest);
        }
        *value = bk_snippet_put(ask->room, (bk_name){.text = text, .size = 6});
        return true;
    }
    for (uint32_t at = 0; at < sizeof(text); at += 1U) {
        if (at == 18) bits = variable_random(&values->random[1]);
        const bool is_dash = at == 8 || at == 13 || at == 18 || at == 23;
        text[at] = variable_hex(bits);
        if (at == 19) text[at] = variable_hex(8U | (bits & 3U));
        if (at == 14) text[at] = '4';
        if (is_dash) text[at] = '-';
        if (!is_dash) bits >>= 4U;
    }
    *value = bk_snippet_put(ask->room, (bk_name){.text = text, .size = sizeof(text)});
    return true;
}

// The time ---------------------------------------------------------------------------------------

typedef struct variable_date {
    int64_t year;
    uint32_t month; // From 0.
    uint32_t date;  // From 1.
    uint32_t day;   // Of the week, from Sunday.
    uint32_t ms;    // Of the day.
} variable_date;

static int64_t floor_divide(int64_t number, uint32_t by) {
    BK_ASSERT(by > 0);
    BK_ASSERT(number > INT64_MIN);
    if (number >= 0) return (int64_t)bk_divide((uint64_t)number, by).whole;
    const bk_divided divided = bk_divide((uint64_t)-number, by);
    const int64_t whole = (int64_t)divided.whole;
    return divided.rest > 0 ? -whole - 1 : -whole;
}

// The calendar of `Date`, in the zone of the app. The year starts in March, so the day that some
// years have more is the last one.
static variable_date variable_date_of(const bk_snippet_values *values) {
    BK_ASSERT(values->time_ms >= -BK_SNIPPET_TIME_MAX);
    BK_ASSERT(values->time_ms <= BK_SNIPPET_TIME_MAX);
    const int64_t local = values->time_ms - (int64_t)values->offset_minutes * 60000;
    const int64_t days = floor_divide(local, MS_OF_DAY);
    const int64_t shifted = days + DAYS_BEFORE_1970;
    const int64_t era = floor_divide(shifted, DAYS_OF_ERA);
    const uint32_t of_era = (uint32_t)(shifted - (era * DAYS_OF_ERA));
    const uint32_t year = (of_era - (of_era / 1460U) + (of_era / 36524U) - (of_era / 146096U)) /
                          365U;
    const uint32_t of_year = of_era - ((365U * year) + (year / 4U) - (year / 100U));
    const uint32_t month = ((5U * of_year) + 2U) / 153U; // From March.
    BK_ASSERT(month < 12);
    const bool is_next = month >= 10; // January and February.
    return (variable_date){
        .year = (int64_t)year + (era * 400) + (is_next ? 1 : 0),
        .month = is_next ? month - 10U : month + 2U,
        .date = of_year - (((153U * month) + 2U) / 5U) + 1U,
        .day = (uint32_t)(days + 4 - (floor_divide(days + 4, 7) * 7)),
        .ms = (uint32_t)(local - (days * MS_OF_DAY)),
    };
}

// The last two letters of the year.
static bk_slice variable_year_short(bk_snippet_room *room, int64_t year) {
    bk_slice text = variable_number(room, year, 0);
    BK_ASSERT(text.bytes > 0 || room->result != BK_OK);
    if (text.bytes > 2) {
        text.start += text.bytes - 2U;
        text.bytes = 2;
    }
    BK_ASSERT(text.bytes <= 2);
    return text;
}

static bk_slice variable_offset(bk_snippet_room *room, int32_t minutes) {
    BK_ASSERT(minutes >= -BK_SNIPPET_OFFSET_MAX);
    BK_ASSERT(minutes <= BK_SNIPPET_OFFSET_MAX);
    const uint32_t size = (uint32_t)(minutes < 0 ? -minutes : minutes);
    const uint32_t hours = size / 60U;
    const uint32_t rest = size % 60U;
    const uint8_t text[6] = {minutes > 0 ? '-' : '+', (uint8_t)('0' + (hours / 10U)),
        (uint8_t)('0' + (hours % 10U)), ':', (uint8_t)('0' + (rest / 10U)),
        (uint8_t)('0' + (rest % 10U))};
    return bk_snippet_put(room, (bk_name){.text = text, .size = sizeof(text)});
}

static bool variable_time_name(const variable_ask *ask, variable_kind kind, bk_slice *value) {
    const variable_date date = variable_date_of(ask->place->values);
    const bool is_day = kind == VARIABLE_DAY_NAME || kind == VARIABLE_DAY_SHORT;
    BK_ASSERT(date.day < 7);
    BK_ASSERT(date.month < 12);
    bk_name name = is_day ? variable_text(variable_days[date.day], sizeof(variable_days[0]))
                          : variable_text(variable_months[date.month], sizeof(variable_months[0]));
    if (kind == VARIABLE_DAY_SHORT || kind == VARIABLE_MONTH_SHORT) name.size = 3;
    return variable_given(ask->room, name, value);
}

static bool variable_time(const variable_ask *ask, variable_kind kind, bk_slice *value) {
    bk_snippet_room *room = ask->room;
    const bk_snippet_values *values = ask->place->values;
    BK_ASSERT(kind >= VARIABLE_YEAR);
    BK_ASSERT(kind <= VARIABLE_ZONE_NAME);
    if (kind == VARIABLE_ZONE_NAME) return variable_given(room, values->timezone, value);
    if (!values->has_time) return false;
    if (kind >= VARIABLE_DAY_NAME && kind <= VARIABLE_MONTH_SHORT) {
        return variable_time_name(ask, kind, value);
    }
    const variable_date date = variable_date_of(values);
    if (kind == VARIABLE_YEAR) *value = variable_number(room, date.year, 0);
    if (kind == VARIABLE_YEAR_SHORT) *value = variable_year_short(room, date.year);
    if (kind == VARIABLE_MONTH) *value = variable_number(room, (int64_t)date.month + 1, 2);
    if (kind == VARIABLE_DATE) *value = variable_number(room, date.date, 2);
    if (kind == VARIABLE_HOUR) *value = variable_number(room, date.ms / 3600000U, 2);
    if (kind == VARIABLE_MINUTE) *value = variable_number(room, date.ms / 60000U % 60U, 2);
    if (kind == VARIABLE_SECOND) *value = variable_number(room, date.ms / 1000U % 60U, 2);
    if (kind == VARIABLE_MILLISECOND) *value = variable_number(room, date.ms % 1000U, 3);
    if (kind == VARIABLE_SECONDS_UNIX) {
        *value = variable_number(room, floor_divide(values->time_ms, 1000), 0);
    }
    if (kind == VARIABLE_MILLISECONDS_UNIX) *value = variable_number(room, values->time_ms, 0);
    if (kind == VARIABLE_ZONE_OFFSET) *value = variable_offset(room, values->offset_minutes);
    return true;
}

// The file ---------------------------------------------------------------------------------------

static bool variable_file(const variable_ask *ask, variable_kind kind, bk_slice *value) {
    const bk_snippet_values *values = ask->place->values;
    BK_ASSERT(kind <= VARIABLE_RELATIVE_PATH);
    if (kind == VARIABLE_RELATIVE_PATH) {
        return variable_given(ask->room, values->relative_path, value);
    }
    if (values->path.text == NULL) return false;
    if (kind == VARIABLE_PATH) return variable_given(ask->room, values->path, value);
    const bool is_windows = values->is_windows;
    if (kind == VARIABLE_FOLDER || kind == VARIABLE_FOLDER_BASE) {
        bk_name folder = bk_path_folder(values->path, is_windows);
        if (bk_path_is_dot(folder)) folder.size = 0;
        if (kind == VARIABLE_FOLDER_BASE) folder = bk_path_base(folder, is_windows);
        return variable_given(ask->room, folder, value);
    }
    bk_name base = bk_path_base(values->path, is_windows);
    BK_ASSERT(base.size <= values->path.size);
    uint32_t dot = base.size;
    while (dot > 0 && base.text[dot - 1U] != '.') dot -= 1U;
    // A name such as `.git` has nothing before its dot, and stays.
    if (kind == VARIABLE_FILE_BASE && dot > 1) base.size = dot - 1U;
    return variable_given(ask->room, base, value);
}

// The clipboard ----------------------------------------------------------------------------------

// The next line with something on it from `at` on, which goes after it. False after the last one.
static bool clipboard_line(bk_name text, uint32_t *at, bk_name *line) {
    BK_ASSERT(*at <= text.size);
    BK_ASSERT(line != NULL);
    while (*at < text.size) {
        const uint32_t start = *at;
        bool is_blank = true;
        uint32_t end = start;
        while (end < text.size && text.text[end] != '\n' && text.text[end] != '\r') {
            if (!bk_letter_is_space(bk_utf8_point(&text.text[end]))) is_blank = false;
            end += bk_utf8_letter_bytes(&text.text[end], text.size - end);
        }
        // Between both bytes of a break there is an empty line, which does not count.
        *at = end < text.size ? end + 1U : end;
        *line = (bk_name){.text = &text.text[start], .size = end - start};
        if (!is_blank) return true;
    }
    return false;
}

// The line before the one that starts at `start`, which is not the first one.
static uint32_t clipboard_before(bk_name text, uint32_t start) {
    BK_ASSERT(start > 0);
    BK_ASSERT(start <= text.size);
    uint32_t from = start;
    bool is_blank = true;
    while (is_blank && from > 0) {
        const uint32_t end = from - 1U; // Its break.
        from = end;
        while (from > 0 && text.text[from - 1U] != '\n' && text.text[from - 1U] != '\r') from -= 1U;
        uint32_t at = from;
        bk_name line = {.text = NULL, .size = 0};
        is_blank = !clipboard_line((bk_name){.text = text.text, .size = end}, &at, &line);
    }
    return from;
}

// The line of a cursor. The cursors come one after another, up or down.
static bk_name clipboard_line_of(bk_snippet_clip *clip, bk_name text, uint32_t index) {
    BK_ASSERT(clip->is_counted);
    BK_ASSERT(index < clip->count);
    uint32_t at = clip->start;
    bk_name line = {.text = NULL, .size = 0};
    bool is_there = clipboard_line(text, &at, &line);
    for (; clip->index < index; clip->index += 1U) is_there = clipboard_line(text, &at, &line);
    BK_ASSERT(is_there);
    clip->start = (uint32_t)(line.text - text.text);
    if (clip->index == index) return line;
    for (; clip->index > index; clip->index -= 1U) {
        clip->start = clipboard_before(text, clip->start);
    }
    at = clip->start;
    is_there = clipboard_line(text, &at, &line);
    BK_ASSERT(is_there);
    return line;
}

// With as many lines as cursors, each one has its own.
static bool variable_clipboard(const variable_ask *ask, bk_slice *value) {
    const bk_snippet_place *place = ask->place;
    bk_name text = place->values->clipboard;
    BK_ASSERT(place->editor != NULL);
    BK_ASSERT(text.text != NULL || text.size == 0);
    if (text.size == 0) return false;
    if (place->editor->settings.multi_paste == BK_PASTE_SPREAD) {
        bk_snippet_clip *clip = &place->values->clip;
        if (!clip->is_counted) {
            bk_name line = text;
            *clip = (bk_snippet_clip){.is_counted = true};
            for (uint32_t at = 0; clipboard_line(text, &at, &line);) clip->count += 1U;
        }
        if (clip->count == place->count) {
            if (place->index >= clip->count) return false;
            text = clipboard_line_of(clip, text, place->index);
        }
    }
    return variable_given(ask->room, text, value);
}

// The text ---------------------------------------------------------------------------------------

// The whitespace before the last text that goes before the variable, or of the line of the
// selection if there is none.
static bk_slice variable_indent(const variable_ask *ask, bk_slice line) {
    const bk_snippet_room *room = ask->room;
    const bk_slice indent = ask->before != NULL ? *ask->before : line;
    BK_ASSERT(room->markers[ask->marker].kind == BK_MARKER_VARIABLE);
    const bk_name text = bk_slice_name(room, indent);
    uint32_t start = text.size;
    while (start > 0 && text.text[start - 1U] != '\n' && text.text[start - 1U] != '\r') start -= 1U;
    const bk_name last = {.text = &text.text[start], .size = text.size - start};
    return (bk_slice){.start = indent.start + start, .bytes = bk_name_blanks(last)};
}

bool bk_snippet_is_pair(
    const bk_snippet_room *room, const bk_document *document, uint32_t transform) {
    if (!document->newline_is_pair) return false;
    if (transform == BK_MARKER_NONE) return true;
    BK_ASSERT(transform < room->markers_count);
    BK_ASSERT(room->markers[transform].kind == BK_MARKER_TRANSFORM);
    return (room->markers[transform].shape & BK_REGEX_LINES) == 0;
}

bk_slice bk_snippet_indented(bk_snippet_room *room, bk_slice value, bk_slice more, bool is_pair) {
    const bk_name text = bk_slice_name(room, value);
    const bk_name indent = bk_slice_name(room, more);
    bk_slice made = value;
    if (indent.size == 0 && !is_pair) return made;
    uint64_t bytes = text.size;
    for (uint32_t at = 0; at < text.size; at += 1U) {
        if (text.text[at] == '\n') bytes += indent.size + (is_pair ? 1U : 0U);
    }
    if (bytes > room->text_max) {
        bk_snippet_full(room, BK_LIMIT_SNIPPET_TEXT);
        return made;
    }
    const uint32_t start = room->text_count;
    uint8_t *to = bk_snippet_reserve(room, (uint32_t)bytes);
    if (to == NULL) return made;
    made = (bk_slice){.start = start, .bytes = (uint32_t)bytes};
    uint32_t size = 0;
    for (uint32_t at = 0; at < text.size; at += 1U) {
        const bool is_break = text.text[at] == '\n';
        if (is_break && is_pair) {
            to[size] = '\r';
            size += 1U;
        }
        to[size] = text.text[at];
        size += 1U;
        if (!is_break) continue;
        if (indent.size > 0) bk_memory_copy(&to[size], indent.text, indent.size);
        size += indent.size;
    }
    BK_ASSERT(size == made.bytes);
    return made;
}

// The text of `TM_SELECTED_TEXT`: the one that is selected, or else what the user typed over.
static bool variable_selection(const variable_ask *ask, const bk_reader *reader, bk_slice *value) {
    const bk_selection *selection = &ask->place->selection;
    const uint64_t start = bk_spot_byte(reader, bk_selection_first(selection));
    const uint64_t end = bk_spot_byte(reader, bk_selection_last(selection));
    const bk_snippet_values *values = ask->place->values;
    BK_ASSERT(start <= end);
    if (start < end) return bk_snippet_copy(ask->room, reader, start, end, value);
    BK_ASSERT(values->typed != NULL || values->typed_count == 0);
    if (ask->place->index >= values->typed_count) return false;
    const bk_name typed = values->typed[ask->place->index];
    if (typed.size > 0) return variable_given(ask->room, typed, value);
    // Another cursor had a selection and this one did not: it typed over an empty text.
    *value = (bk_slice){.start = 0};
    return true;
}

// `TM_SELECTED_TEXT`: a text of many lines takes the indentation that the snippet adds.
static bool variable_selected(const variable_ask *ask, const bk_reader *reader, bk_slice *value) {
    bk_snippet_room *room = ask->room;
    const bk_spot first = bk_selection_first(&ask->place->selection);
    const uint64_t start = bk_spot_byte(reader, first);
    BK_ASSERT(first.column <= start);
    bk_slice text = {.start = 0};
    if (!variable_selection(ask, reader, &text)) return false;
    const bk_name name = bk_slice_name(room, text);
    if (bk_utf8_find_byte(name.text, name.size, '\n') == name.size) {
        *value = text;
        return true;
    }
    const bk_moves moves = {.reader = reader, .tab_size = ask->place->editor->settings.tab_size};
    const uint32_t blanks = bk_moves_first_text(&moves, first.line);
    const uint64_t line_start = start - first.column;
    const uint64_t line_blanks = blanks < first.column ? blanks : first.column;
    bk_slice line = {.start = 0};
    if (!bk_snippet_copy(room, reader, line_start, line_start + line_blanks, &line)) return false;
    bk_slice indent = variable_indent(ask, line);
    const bk_name mine = bk_slice_name(room, indent);
    const bk_name old = bk_slice_name(room, line);
    uint32_t same = 0;
    while (same < mine.size && same < old.size && mine.text[same] == old.text[same]) same += 1U;
    indent.start += same;
    indent.bytes -= same;
    const uint32_t transform = room->markers[ask->marker].transform;
    const bool is_pair = bk_snippet_is_pair(room, ask->place->editor->document, transform);
    *value = bk_snippet_indented(room, text, indent, is_pair);
    BK_ASSERT(value->bytes > 0);
    return true;
}

// `getWordAtPosition` of the model, in a line of so many bytes. Only the letters around the place
// are copied, and only the word stays: the room is for all the cursors, and many may be in one
// line.
static bool variable_word(
    const variable_ask *ask, const bk_reader *reader, uint32_t line_bytes, bk_slice *value) {
    bk_snippet_room *room = ask->room;
    const bk_spot spot = ask->place->selection.place;
    const uint64_t line = bk_spot_byte(reader, (bk_spot){.line = spot.line, .column = 0});
    BK_ASSERT(spot.column <= line_bytes);
    const uint32_t far = BK_LANGUAGE_WORD_BYTES;
    uint32_t first = spot.column > far ? spot.column - far : 0;
    uint32_t last = line_bytes - spot.column > far ? spot.column + far : line_bytes;
    while (!bk_reader_is_place(reader, line + first)) first -= 1U;
    while (!bk_reader_is_place(reader, line + last)) last += 1U;
    bk_slice around = {.start = 0};
    if (!bk_snippet_copy(room, reader, line + first, line + last, &around)) return false;
    bk_word word = {.start = 0};
    const bk_name text = bk_slice_name(room, around);
    const bool has_word = bk_word_at(ask->place->editor, text, first, spot, &word);
    room->text_count = around.start;
    if (!has_word) return false;
    BK_ASSERT(word.start < word.end);
    uint8_t *to = bk_snippet_reserve(room, word.end - word.start);
    BK_ASSERT(to == &room->text[around.start]);
    bk_memory_move(to, &room->text[around.start + (word.start - first)], word.end - word.start);
    *value = (bk_slice){.start = around.start, .bytes = word.end - word.start};
    return true;
}

static bool variable_of_text(const variable_ask *ask, variable_kind kind, bk_slice *value) {
    const bk_editor *editor = ask->place->editor;
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_spot at = ask->place->selection.place;
    BK_ASSERT(kind == VARIABLE_SELECTION || kind == VARIABLE_SELECTED_TEXT ||
              kind == VARIABLE_LINE || kind == VARIABLE_WORD);
    if (kind != VARIABLE_LINE && kind != VARIABLE_WORD) {
        return variable_selected(ask, &reader, value);
    }
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    const uint64_t start = bk_spot_byte(&reader, (bk_spot){.line = at.line, .column = 0});
    const uint32_t bytes = bk_moves_line_bytes(&moves, at.line);
    BK_ASSERT(at.column <= bytes);
    if (kind == VARIABLE_WORD) return variable_word(ask, &reader, bytes, value);
    return bk_snippet_copy(ask->room, &reader, start, start + bytes, value);
}

static bool variable_comment(const variable_ask *ask, variable_kind kind, bk_slice *value) {
    const bk_comment_marks marks = bk_comments_marks(
        ask->place->editor, ask->place->selection.anchor);
    BK_ASSERT(kind >= VARIABLE_COMMENT_LINE);
    BK_ASSERT(kind <= VARIABLE_COMMENT_END);
    bk_name mark = marks.line;
    if (kind == VARIABLE_COMMENT_START) mark = marks.open;
    if (kind == VARIABLE_COMMENT_END) mark = marks.close;
    return mark.size > 0 && variable_given(ask->room, mark, value);
}

// All of them ------------------------------------------------------------------------------------

static bool variable_value(const variable_ask *ask, bk_slice *value) {
    const bk_snippet_place *place = ask->place;
    const bk_marker *marker = &ask->room->markers[ask->marker];
    BK_ASSERT(marker->kind == BK_MARKER_VARIABLE);
    const variable_kind kind = variable_kind_of(bk_slice_name(ask->room, marker->text));
    const int64_t line = place->selection.place.line.at;
    BK_ASSERT(kind <= VARIABLE_NONE);
    if (kind == VARIABLE_NONE) return false;
    if (kind <= VARIABLE_RELATIVE_PATH) return variable_file(ask, kind, value);
    if (kind == VARIABLE_CLIPBOARD) return variable_clipboard(ask, value);
    if (kind <= VARIABLE_WORD) return variable_of_text(ask, kind, value);
    if (kind <= VARIABLE_CURSOR_NUMBER) {
        const bool is_cursor = kind == VARIABLE_CURSOR_INDEX || kind == VARIABLE_CURSOR_NUMBER;
        const bool is_index = kind == VARIABLE_CURSOR_INDEX || kind == VARIABLE_LINE_INDEX;
        const int64_t number = is_cursor ? (int64_t)place->index : line;
        *value = variable_number(ask->room, is_index ? number : number + 1, 0);
        return true;
    }
    if (kind <= VARIABLE_COMMENT_END) return variable_comment(ask, kind, value);
    if (kind <= VARIABLE_ZONE_NAME) return variable_time(ask, kind, value);
    if (kind == VARIABLE_WORKSPACE_NAME) {
        return variable_given(ask->room, place->values->workspace_name, value);
    }
    if (kind == VARIABLE_WORKSPACE_FOLDER) {
        return variable_given(ask->room, place->values->workspace_folder, value);
    }
    return variable_random_text(ask, kind, value);
}

bk_slice bk_snippet_clean(bk_snippet_room *room, bk_name text) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    bk_source source = bk_source_open(text.text, text.size);
    const uint64_t bytes = bk_source_count(&source);
    bk_slice made = {.start = room->text_count, .bytes = 0};
    if (bytes > UINT32_MAX) bk_snippet_fail(room, BK_LIMIT_REACHED);
    if (bytes == 0 || room->result != BK_OK) return made;
    uint8_t *to = bk_snippet_reserve(room, (uint32_t)bytes);
    if (to == NULL) return made;
    while (made.bytes < bytes) {
        const uint32_t wrote = bk_source_write(
            &source, &to[made.bytes], (uint32_t)bytes - made.bytes);
        BK_ASSERT(wrote > 0);
        made.bytes += wrote;
    }
    return made;
}

// `Variable.resolve`: the text of a variable is its value, transformed. Without one, it stays.
// `before` is the last text of the tree that goes before the variable, or NULL if there is none.
static void variable_resolve(
    bk_snippet_room *room, const bk_snippet_place *place, uint32_t marker, const bk_slice *before) {
    BK_ASSERT(before == NULL || before->start + before->bytes <= room->text_count);
    BK_ASSERT(marker < room->markers_count);
    const variable_ask ask = {.room = room, .place = place, .marker = marker, .before = before};
    bk_slice value = {.start = 0};
    bool has_value = variable_value(&ask, &value);
    const uint32_t transform = room->markers[marker].transform;
    if (transform != BK_MARKER_NONE && room->result == BK_OK) {
        if (!has_value) value = (bk_slice){.start = 0};
        value = bk_snippet_transform(room, transform, value);
        has_value = true;
    }
    if (has_value && room->result == BK_OK) bk_marker_text_set(room, marker, value);
}

// The value of a variable may come from outside, as the clipboard does.
static void variable_clean(bk_snippet_room *room, uint32_t marker) {
    BK_ASSERT(marker < room->markers_count);
    if (room->markers[marker].count != 1U) return;
    bk_marker *value = &room->markers[room->cells[room->markers[marker].first].marker];
    if (value->kind != BK_MARKER_TEXT) return;
    const bk_name text = bk_slice_name(room, value->text);
    const bk_source source = bk_source_open(text.text, text.size);
    if (bk_source_count(&source) != text.size) value->text = bk_snippet_clean(room, text);
    BK_ASSERT(value->kind == BK_MARKER_TEXT);
}

void bk_snippet_variables(bk_snippet_room *room, const bk_snippet_place *place, uint32_t root,
    uint32_t from, const bk_snippet_front *front) {
    BK_ASSERT(place->values != NULL);
    BK_ASSERT(root < room->markers_count);
    bk_slice before = front->text; // The last one.
    bool has_before = front->has_text;
    uint32_t at = bk_snippet_front_next(front, room, root);
    for (; at != BK_MARKER_NONE; at = bk_marker_next(room, root, at)) {
        if (room->result != BK_OK || place->editor->ask.has_need) return;
        if (room->markers[at].kind == BK_MARKER_TEXT) {
            before = room->markers[at].text;
            has_before = true;
        }
        if (at < from || room->markers[at].kind != BK_MARKER_VARIABLE) continue;
        variable_resolve(room, place, at, has_before ? &before : NULL);
        if (room->result == BK_OK) variable_clean(room, at);
    }
}

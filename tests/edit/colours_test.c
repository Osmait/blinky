// The line colours of a document (D15), against a slow model: line colours opened again over the
// same text, which colour every line from the first one.
#include "edit/colours.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "blinky.h"
#include "blinky_grammars.h"
#include "edit/tokens.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/lexer.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/positions.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEXT_MAX 8192U
#define TOKENS_MAX 64U
#define EDITS_MAX 6U

typedef struct world {
    app_memory memory;
    bk_languages *languages;
    bk_document *document;
    uint32_t language;
    void *place;
    uint64_t bytes;
    bk_colours colours;
    bk_colours model;
    bk_token copy[TOKENS_MAX];
    uint64_t random;
} world;

// Limits that are small on purpose. Zero is the usual one.
typedef struct small_limits {
    uint32_t kept_max;
    uint32_t stacks_max;
} small_limits;

static void world_make(world *self, const blk_grammar *grammar, const char *text,
    uint32_t lines_max, small_limits small) {
    *self = (world){.memory = {.allocations = 0}, .random = 0x9E3779B97F4A7C15ULL};
    const blk_grammar *grammars[] = {grammar};
    const blk_allocator allocator = app_allocator(&self->memory);
    TEST_CHECK(bk_languages_create(&allocator, grammars, 1, &self->languages) == BK_OK);
    const uint32_t text_bytes = (uint32_t)strlen(text);
    self->document = app_document(&self->memory, text, TEXT_MAX + text_bytes);
    self->language = 0; // The only one.
    const bk_colours_limits limits = {.lines_max = lines_max,
        .tokens_max = TOKENS_MAX,
        .command_lines = 1000,
        .kept_max = small.kept_max,
        .stacks_max = small.stacks_max};
    bk_arena arena = bk_arena_measure();
    (void)bk_colours_create(&arena, self->languages, &limits);
    (void)bk_colours_create(&arena, self->languages, &limits);
    self->bytes = arena.used_bytes;
    self->place = aligned_alloc(64, (size_t)((self->bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->place != NULL);
    arena = bk_arena_open(self->place, self->bytes);
    self->colours = bk_colours_create(&arena, self->languages, &limits);
    self->model = bk_colours_create(&arena, self->languages, &limits);
    bk_arena_seal(&arena);
    bk_colours_open(&self->colours, self->document, self->language);
}

static void world_open(world *self, const char *text, uint32_t lines_max) {
    world_make(self, blk_grammar_typescript(), text, lines_max, (small_limits){.kept_max = 0});
}

static void world_close(world *self) {
    bk_memory_allow(self->place, self->bytes);
    free(self->place);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
    bk_languages_destroy(self->languages);
}

static uint32_t world_lines(const world *self) {
    const bk_reader reader = bk_document_reader(self->document);
    return bk_line_count(&reader);
}

// A line has the tokens of the model.
static void line_check(world *self, uint32_t line) {
    const bk_token *first = NULL;
    uint32_t count = 0;
    uint32_t steps = UINT32_MAX;
    TEST_CHECK(bk_colours_line(&self->model, line, &steps, &first, &count));
    TEST_CHECK(count > 0 && count <= TOKENS_MAX);
    const uint32_t expected = count;
    for (uint32_t index = 0; index < count; index += 1) self->copy[index] = first[index];
    steps = UINT32_MAX;
    TEST_CHECK(bk_colours_line(&self->colours, line, &steps, &first, &count));
    TEST_CHECK(count == expected);
    for (uint32_t index = 0; index < count; index += 1) {
        TEST_CHECK(first[index].start == self->copy[index].start);
        TEST_CHECK(first[index].kind == self->copy[index].kind);
        TEST_CHECK(first[index].language == self->copy[index].language);
        TEST_CHECK(first[index].has_brackets);
    }
}

// Every line has the tokens of the model, which colours the text from its start.
static void world_check(world *self) {
    bk_colours_open(&self->model, self->document, self->language);
    const uint32_t lines = world_lines(self);
    for (uint32_t line = 0; line < lines; line += 1) line_check(self, line);
    uint32_t steps = UINT32_MAX;
    TEST_CHECK(bk_colours_run(&self->colours, &steps));
}

// A change, as a key makes it: it may forget the oldest undo.
static void world_edit(world *self, const blk_edit *edits, uint32_t count) {
    const bk_edit_batch batch = {.edits = edits, .count = count, .forgets = true};
    bk_answer answer;
    TEST_CHECK(bk_document_edit(self->document, &batch, &answer) == BK_OK);
}

static uint32_t world_random(world *self, uint32_t below) {
    TEST_CHECK(below > 0);
    self->random ^= self->random << 13U;
    self->random ^= self->random >> 7U;
    self->random ^= self->random << 17U;
    return (uint32_t)(self->random % below);
}

// The kind of code of each token, as `toStandardTokenType` reads the name of its type.
static void tokens_have_their_kind(void) {
    world self;
    world_open(&self, "let a = 'x'; // b\n/a+/g.test(\"c\")", 64);
    const bk_token *first = NULL;
    uint32_t count = 0;
    uint32_t steps = 10;
    TEST_CHECK(bk_colours_line(&self.colours, 0, &steps, &first, &count));
    TEST_CHECK(steps == 10); // The first line has a right state before it.
    bool has_string = false;
    bool has_comment = false;
    for (uint32_t index = 0; index < count; index += 1) {
        has_string = has_string || (first[index].kind == BK_CODE_STRING && first[index].start == 8);
        has_comment = has_comment || first[index].kind == BK_CODE_COMMENT;
        TEST_CHECK(first[index].language == self.language);
    }
    TEST_CHECK(has_string && has_comment);
    TEST_CHECK(bk_colours_line(&self.colours, 1, &steps, &first, &count));
    TEST_CHECK(steps == 9);
    TEST_CHECK(first[0].kind == BK_CODE_REGEX);
    world_close(&self);
}

// A letter inserted takes the kind of code that it would have there: after a quote that opens, a
// string.
static void a_letter_inserted_has_its_kind(void) {
    world self;
    world_open(&self, "a = '", 64);
    uint32_t kind = BK_CODE_PLAIN;
    uint32_t steps = 1;
    const bk_tokens_need in_string = {.line = 0, .column = 5, .letter = 'x'};
    TEST_CHECK(bk_colours_inserting(&self.colours, &in_string, &steps, &kind));
    TEST_CHECK(kind == BK_CODE_STRING);
    const bk_tokens_need plain = {.line = 0, .column = 2, .letter = 'x'};
    TEST_CHECK(bk_colours_inserting(&self.colours, &plain, &steps, &kind));
    TEST_CHECK(kind == BK_CODE_PLAIN);
    world_close(&self);
}

// A quote with thousands of cursors asks for each of them, in the order that they have. Starting
// again from the start of the line each time would take minutes here.
static void a_letter_inserted_at_each_place_of_a_long_line(void) {
    static char text[9001];
    for (uint32_t at = 0; at + 9U <= sizeof(text); at += 9) memcpy(&text[at], "1, 'a b',", 9);
    text[sizeof(text) - 1U] = '\0';
    world self;
    world_open(&self, text, 64);
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        for (uint32_t step = 0; step + 1U < sizeof(text); step += 1) {
            const uint32_t column = turn == 0 ? step : (uint32_t)sizeof(text) - 2U - step;
            uint32_t kind = BK_CODE_PLAIN;
            uint32_t steps = 1;
            const bk_tokens_need need = {.line = 0, .column = column, .letter = 'x'};
            TEST_CHECK(bk_colours_inserting(&self.colours, &need, &steps, &kind));
            const uint32_t place = column % 9U;
            TEST_CHECK(kind == (place > 3 && place < 8 ? BK_CODE_STRING : BK_CODE_PLAIN));
        }
    }
    world_close(&self);
}

// A command colours the lines up to the one that it reads, as many as it may. An edit that leaves
// the state after its line as it was keeps the lines after it right; one that opens a comment does
// not.
static void an_edit_keeps_what_it_does_not_change(void) {
    world self;
    static char text[2048];
    uint32_t at = 0;
    for (uint32_t line = 0; line < 100; line += 1) {
        memcpy(&text[at], "let a = 1;\n", 11);
        at += 11;
    }
    text[at] = '\0';
    world_open(&self, text, 256);
    const bk_token *first = NULL;
    uint32_t count = 0;
    uint32_t steps = 50;
    TEST_CHECK(!bk_colours_line(&self.colours, 99, &steps, &first, &count));
    TEST_CHECK(steps == 0);
    steps = 100;
    TEST_CHECK(bk_colours_run(&self.colours, &steps));
    TEST_CHECK(steps == 49);
    const blk_edit same = {.start = 55, .end = 56, .text = (const uint8_t *)"b", .text_bytes = 1};
    world_edit(&self, &same, 1);
    steps = 1;
    TEST_CHECK(bk_colours_line(&self.colours, 99, &steps, &first, &count));
    TEST_CHECK(steps == 0);
    const blk_edit comment = {
        .start = 55, .end = 55, .text = (const uint8_t *)"/*", .text_bytes = 2};
    world_edit(&self, &comment, 1);
    steps = 10;
    TEST_CHECK(!bk_colours_line(&self.colours, 99, &steps, &first, &count));
    world_check(&self);
    world_close(&self);
}

// A limit of lines is one of time, so a line with the letters of forty takes the place of forty
// (#292). One of them is always coloured.
static void a_long_line_counts_as_many(void) {
    static const uint32_t bytes[] = {11, 253, 1023, 9999};
    static const uint32_t worth[] = {1, 1, 4, 40};
    static char text[1000001];
    for (uint32_t index = 0; index < sizeof(bytes) / sizeof(bytes[0]); index += 1) {
        const uint32_t lines = 100;
        uint32_t size = 0;
        for (uint32_t line = 0; line < lines; line += 1) {
            memset(&text[size], 'a', bytes[index]);
            size += bytes[index];
            text[size++] = '\n';
        }
        text[size] = '\0';
        world self;
        world_open(&self, text, 256);
        uint32_t steps = 80;
        TEST_CHECK(!bk_colours_run(&self.colours, &steps));
        TEST_CHECK(steps == 0);
        TEST_CHECK(self.colours.known == 1U + (80U / worth[index]));
        // The last one may be worth more than what is left, but nothing is coloured with nothing.
        const uint32_t before = self.colours.known;
        TEST_CHECK(!bk_colours_run(&self.colours, &steps));
        TEST_CHECK(self.colours.known == before);
        steps = 1;
        const bk_token *first = NULL;
        uint32_t count = 0;
        TEST_CHECK(!bk_colours_line(&self.colours, lines - 1U, &steps, &first, &count));
        TEST_CHECK(steps == 0);
        TEST_CHECK(self.colours.known == before + 1U);
        world_close(&self);
    }
}

// The first letter of each line that gets its colours, in order.
typedef struct heard {
    const world *self;
    char letters[64];
    uint32_t count;
} heard;

static void hear(void *context, uint32_t line, const bk_token *tokens, uint32_t count) {
    heard *all = context;
    TEST_CHECK(tokens != NULL && count > 0);
    TEST_CHECK(all->count + 1U < sizeof(all->letters));
    const bk_reader reader = bk_document_reader(all->self->document);
    const bk_line_bytes bytes = bk_reader_line(&reader, (bk_line){line});
    uint8_t letter = '.'; // An empty line.
    if (bytes.end > bytes.start) {
        TEST_CHECK(bk_reader_copy(&reader, (bk_byte){bytes.start}, &letter, 1) == 1);
    }
    all->letters[all->count] = (char)letter;
    all->count += 1;
}

// Asks for a line, from 1 on, or for all of them with 0, and looks at which ones it had to read to
// know the state before it. The line itself is read each time, and nobody is told.
static void heard_check(world *self, heard *all, uint32_t line, const char *expected) {
    const bk_token *first = NULL;
    uint32_t count = 0;
    uint32_t steps = UINT32_MAX;
    all->count = 0;
    if (line == 0) {
        TEST_CHECK(bk_colours_run(&self->colours, &steps));
    } else {
        TEST_CHECK(bk_colours_line(&self->colours, line - 1U, &steps, &first, &count));
        TEST_CHECK(count > 0);
    }
    all->letters[all->count] = 0;
    if (strcmp(all->letters, expected) != 0) (void)printf("%s, not %s\n", all->letters, expected);
    TEST_CHECK(strcmp(all->letters, expected) == 0);
}

static void write_at(world *self, uint32_t start, uint32_t end, const char *text) {
    const blk_edit edit = {
        .start = start, .end = end, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    world_edit(self, &edit, 1);
    bk_colours_follow(&self->colours); // Two changes without it start again.
}

// `Editor Model - Model Modes 1`: only the lines that changed are read again if they end as before.
static void only_what_changed_is_read_again(void) {
    static const char text[] = "1\n2\n3\n4\n5";
    static world self;
    static heard all;
    const bk_colours_listener listener = {.context = &all, .line = hear};
    static const struct {
        uint32_t start[2];
        uint32_t end[2];
        const char *text[2];
        const char *read;
        uint32_t edits;
    } changes[] = {
        {{0}, {0}, {"-"}, "-", 1},
        {{0}, {0}, {"0\n-\n+"}, "0-+", 1},
        {{1, 2}, {1, 2}, {"\n", "a"}, "1a", 2},
        {{1}, {1}, {"-"}, "1", 1},
        {{0}, {4}, {""}, "3", 1},
    };
    for (uint32_t index = 0; index < sizeof(changes) / sizeof(changes[0]); index += 1) {
        world_open(&self, text, 64);
        all.self = &self;
        bk_colours_listen(&self.colours, &listener);
        heard_check(&self, &all, 0, "12345");
        for (uint32_t edit = 0; edit < changes[index].edits; edit += 1) {
            write_at(&self, changes[index].start[edit], changes[index].end[edit],
                changes[index].text[edit]);
        }
        heard_check(&self, &all, 0, changes[index].read);
        heard_check(&self, &all, 0, "");
        world_close(&self);
    }
}

static void a_line_is_read_once(void) {
    static world self;
    static heard all;
    const bk_colours_listener listener = {.context = &all, .line = hear};
    world_open(&self, "1\n2\n3\n4\n5", 64);
    all.self = &self;
    bk_colours_listen(&self.colours, &listener);
    static const char *const each[] = {"", "1", "2", "3", "4"};
    for (uint32_t line = 1; line <= 5U; line += 1) {
        heard_check(&self, &all, line, each[line - 1U]);
        heard_check(&self, &all, line, "");
    }
    heard_check(&self, &all, 0, "5");
    heard_check(&self, &all, 0, "");
    world_close(&self);
}

// `Editor Model - Model Modes 2`, with a comment instead of a language that remembers each line:
// the lines are read until one ends as it did before.
static void lines_are_read_until_one_ends_as_before(void) {
    static world self;
    static heard all;
    const bk_colours_listener listener = {.context = &all, .line = hear};
    world_open(&self, "a\nb\nc*/\nd\ne", 64);
    all.self = &self;
    bk_colours_listen(&self.colours, &listener);
    heard_check(&self, &all, 0, "abcde");
    write_at(&self, 1, 1, "/*"); // It ends in the third line.
    heard_check(&self, &all, 0, "abc");
    write_at(&self, 1, 3, "");
    heard_check(&self, &all, 0, "abc");
    write_at(&self, 9, 9, "/*"); // `e` is inside of it now, and is the last one.
    heard_check(&self, &all, 0, "de");
    world_close(&self);
}

static bk_colours_sure sure_of(world *self, uint32_t line) {
    uint32_t state = 0;
    return bk_colours_state(&self->colours, line, &state);
}

// Several cursors: the lines between them keep their states, and each edit costs only its line.
static void each_edit_of_a_command_keeps_the_lines_after_it(void) {
    static world self;
    static heard all;
    const bk_colours_listener listener = {.context = &all, .line = hear};
    world_open(&self, "a\nb\nc\nd\ne\nf\ng\nh\ni", 64);
    all.self = &self;
    bk_colours_listen(&self.colours, &listener);
    heard_check(&self, &all, 0, "abcdefghi");
    const blk_edit edits[] = {{.start = 2, .end = 2, .text = (const uint8_t *)"1", .text_bytes = 1},
        {.start = 7, .end = 7, .text = (const uint8_t *)"2\n3", .text_bytes = 3},
        {.start = 13, .end = 15, .text = NULL, .text_bytes = 0}};
    world_edit(&self, edits, 3);
    static const bk_colours_sure sure[] = {BK_COLOURS_RIGHT, BK_COLOURS_RIGHT, BK_COLOURS_OLD,
        BK_COLOURS_OLD, BK_COLOURS_UNKNOWN, BK_COLOURS_OLD, BK_COLOURS_OLD, BK_COLOURS_OLD,
        BK_COLOURS_OLD};
    TEST_CHECK(world_lines(&self) == sizeof(sure) / sizeof(sure[0]));
    for (uint32_t line = 0; line < world_lines(&self); line += 1) {
        TEST_CHECK(sure_of(&self, line) == sure[line]);
    }
    // `b`, the two lines that were `d`, and `gh`, whose break went away.
    heard_check(&self, &all, 0, "1d3g");
    // The same edits back, from the first one, as undo does them.
    bk_answer answer;
    TEST_CHECK(bk_document_undo(self.document, &answer) == BK_OK);
    heard_check(&self, &all, 0, "bdgh");
    world_check(&self);
    world_close(&self);
}

// More lines than the room: the ones after it are plain.
// How many tokens a line that is painted has, without colouring any other.
static uint32_t shown(world *self, uint32_t line) {
    const bk_token *first = NULL;
    uint32_t count = 0;
    uint32_t steps = 0;
    TEST_CHECK(bk_colours_show(&self->colours, line, &steps, &first, &count));
    TEST_CHECK(self->colours.seen_line == line);
    return count;
}

// Each row of a long line asks for its old tokens, so they are not read again until something of
// what they depend on is another.
static void old_tokens_stay_too(void) {
    world self;
    world_open(&self, "a\nlet b = 1;\nlet c = 'x' + 'y';\nd", 64);
    world_check(&self);
    const uint32_t code = shown(&self, 1);
    TEST_CHECK(code > 1);
    write_at(&self, 0, 1, "/*");
    TEST_CHECK(sure_of(&self, 1) == BK_COLOURS_OLD);
    TEST_CHECK(shown(&self, 1) == code);
    // Only who reads the line again would write over this one.
    self.colours.tokens[0].type = 12345;
    TEST_CHECK(shown(&self, 1) == code);
    TEST_CHECK(self.colours.tokens[0].type == 12345);
    TEST_CHECK(shown(&self, 2) != code);
    TEST_CHECK(self.colours.tokens[0].type != 12345);
    TEST_CHECK(shown(&self, 1) == code);
    // Now it is in the comment, with the same text.
    uint32_t steps = UINT32_MAX;
    TEST_CHECK(bk_colours_run(&self.colours, &steps));
    TEST_CHECK(shown(&self, 1) == 1);
    world_check(&self);
    world_close(&self);
}

static void lines_after_the_room_are_plain(void) {
    world self;
    world_open(&self, "'a\n'b\n'c\n'd", 3);
    const bk_token *first = NULL;
    uint32_t count = 0;
    uint32_t steps = 10;
    TEST_CHECK(bk_colours_line(&self.colours, 1, &steps, &first, &count));
    TEST_CHECK(first[0].kind == BK_CODE_STRING);
    TEST_CHECK(bk_colours_line(&self.colours, 2, &steps, &first, &count));
    TEST_CHECK(count == 1 && first[0].kind == BK_CODE_PLAIN);
    TEST_CHECK(bk_colours_run(&self.colours, &steps));
    world_close(&self);
}

#define PIECES 14U

// Undo, redo, or some edits that write any of these pieces.
static void random_change(world *self, const char *const pieces[PIECES]) {
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t bytes = bk_reader_end(&reader).of[BK_SUM_BYTES];
    const uint32_t choice = world_random(self, 10);
    if (choice == 0) {
        bk_answer answer;
        const bk_result undone = bk_document_undo(self->document, &answer);
        TEST_CHECK(undone == BK_OK || undone == BK_NOTHING_TO_DO);
    } else if (choice == 1) {
        bk_answer answer;
        const bk_result redone = bk_document_redo(self->document, &answer);
        TEST_CHECK(redone == BK_OK || redone == BK_NOTHING_TO_DO);
    } else if (bytes < TEXT_MAX / 4U) {
        blk_edit edits[EDITS_MAX];
        const uint32_t count = choice < 5 ? 1U + world_random(self, EDITS_MAX) : 1U;
        uint32_t end = 0;
        for (uint32_t edit = 0; edit < count; edit += 1) {
            // Each one in its part of what is left, and after the one before.
            const uint32_t start = end + world_random(self, ((bytes - end) / (count - edit)) + 1U);
            end = start + (world_random(self, bytes - start + 1U) / (4U * count));
            const char *piece = pieces[world_random(self, PIECES)];
            edits[edit] = (blk_edit){.start = start,
                .end = end,
                .text = (const uint8_t *)piece,
                .text_bytes = strlen(piece)};
        }
        world_edit(self, edits, count);
    }
}

// Random edits, undo and redo, with lines coloured a few at a time in between: every line ends with
// the tokens of the model.
static void random_edits(uint32_t kept_max) {
    static const char *const pieces[PIECES] = {
        "a", " ", "\n", "/*", "*/", "'", "\"", "`", "//", "{", "}", "x\ny\n", "${", "/a/"};
    world self;
    world_make(&self, blk_grammar_typescript(), "let a = 1;\nlet b = '2';\n", 40,
        (small_limits){.kept_max = kept_max});
    for (uint32_t round = 0; round < 2000; round += 1) {
        random_change(&self, pieces);
        uint32_t steps = world_random(&self, 4);
        if (round % 3U != 0) {
            bk_colours_follow(&self.colours); // Another change comes before any line is coloured.
        } else if (world_random(&self, 2) == 0) {
            (void)bk_colours_run(&self.colours, &steps);
        } else {
            const bk_token *first = NULL;
            uint32_t count = 0;
            (void)bk_colours_line(
                &self.colours, world_random(&self, world_lines(&self)), &steps, &first, &count);
        }
        if (round % 50U == 49U) world_check(&self);
    }
    world_check(&self);
    world_close(&self);
}

// Lines of JSON that open lists and objects in every order, each one in another state. Between two
// of them, a line that closes everything.
#define DEEP_LINES 12000U
#define DEEP_LEVELS 13U

static char *deep_text(void) {
    char *text = malloc((size_t)DEEP_LINES * DEEP_LEVELS * 5U);
    TEST_CHECK(text != NULL);
    uint32_t at = 0;
    for (uint32_t line = 0; line < DEEP_LINES; line += 1) {
        const uint32_t path = line / 2U;
        for (uint32_t level = 0; level < DEEP_LEVELS; level += 1) {
            const bool is_open = line % 2U == 0;
            const uint32_t bit = is_open ? level : DEEP_LEVELS - 1U - level;
            const bool is_list = ((path >> bit) & 1U) != 0;
            const char *piece = is_list ? "]" : "}";
            if (is_open) piece = is_list ? "[" : "{\"\":";
            const size_t size = strlen(piece);
            memcpy(&text[at], piece, size);
            at += (uint32_t)size;
        }
        text[at] = '\n';
        at += 1;
    }
    text[at] = '\0';
    return text;
}

// With more states than the lexer has room for, all of them in use, it does not look at every line
// again for each one that comes.
static void a_full_lexer_does_not_look_again_each_time(void) {
    static world self;
    char *text = deep_text();
    world_make(&self, blk_grammar_json(), text, DEEP_LINES + 2U, (small_limits){.kept_max = 0});
    uint32_t rooms = 0;
    uint32_t steps = 0;
    bool is_done = false;
    while (!is_done) {
        const uint64_t before = self.colours.lexer.states_version;
        steps = 1;
        is_done = bk_colours_run(&self.colours, &steps);
        // It goes up each time that the lexer makes room.
        rooms += (uint32_t)(self.colours.lexer.states_version - before);
    }
    steps = UINT32_MAX;
    TEST_CHECK(rooms > 0);
    TEST_CHECK(rooms < DEEP_LINES / 50U);
    // Without those lines there is room again.
    write_at(&self, 0, (uint32_t)strlen(text), "[[[[[[[[[[[[[[[[[[[[1");
    const bk_token *first = NULL;
    uint32_t count = 0;
    TEST_CHECK(bk_colours_line(&self.colours, 0, &steps, &first, &count));
    TEST_CHECK(count == 2);
    world_close(&self);
    free(text);
}

// Whether the states before a line say the same, each one in its lexer.
static bool states_are_same(const world *self, uint32_t mine, uint32_t other) {
    const bk_lexer *lexers[] = {&self->colours.lexer, &self->model.lexer};
    uint32_t stacks[] = {lexers[0]->lines[mine].stack, lexers[1]->lines[other].stack};
    TEST_CHECK(lexers[0]->lines[mine].embedded == BK_LEXER_NONE); // There is only one language.
    while (stacks[0] != BK_LEXER_NONE && stacks[1] != BK_LEXER_NONE) {
        const bk_stack *both[] = {&lexers[0]->stacks[stacks[0]], &lexers[1]->stacks[stacks[1]]};
        if (both[0]->name != both[1]->name) return false; // Every name is of the grammar.
        stacks[0] = both[0]->parent;
        stacks[1] = both[1]->parent;
    }
    return stacks[0] == stacks[1];
}

// The lines are as the ones of the model, up to its first one without room. Whether it has one.
static uint32_t little_check(world *self) {
    uint32_t steps = UINT32_MAX;
    TEST_CHECK(bk_colours_run(&self->colours, &steps));
    bk_colours_open(&self->model, self->document, self->language);
    steps = UINT32_MAX;
    TEST_CHECK(bk_colours_run(&self->model, &steps));
    const uint32_t lines = world_lines(self);
    const uint32_t end = self->model.short_first < lines ? self->model.short_first : lines;
    TEST_CHECK(self->colours.short_first >= end);
    for (uint32_t line = 0; line < end; line += 1) {
        uint32_t mine = 0;
        uint32_t other = 0;
        TEST_CHECK(bk_colours_state(&self->colours, line, &mine) == BK_COLOURS_RIGHT);
        TEST_CHECK(bk_colours_state(&self->model, line, &other) == BK_COLOURS_RIGHT);
        if (mine == BK_LEXER_NONE || other == BK_LEXER_NONE) {
            TEST_CHECK(mine == other);
        } else {
            TEST_CHECK(states_are_same(self, mine, other));
        }
    }
    if (end < lines) return 1;
    for (uint32_t line = 0; line < lines; line += 1) line_check(self, line);
    return 0;
}

// The same with a lexer that has room for a few states: sometimes the text fits, and sometimes not.
// Whatever there was before, a text that fits is as the one that is opened again.
static void random_edits_in_a_little_room(void) {
    // Nearly all of them open or close something, in one line or in several. The last ones of the
    // second row take many states and leave the one that there was, so undoing them only gives
    // room.
    static const char *const pieces[][PIECES] = {
        {"`${", "`${\n", "{", "{\n", "}", "}\n", "}`", "}`\n", "`", "/*", "*/", "a\nb\n", "`a`\n",
            "`${`${1}`}`\n"},
        {"`${", "`${\n", "{", "{\n", "}", "}\n", "}`", "}`\n", "`", "/*", "*/", "a\nb\n",
            "`${\n`${\n{\n{\n}\n}\n}`\n}`\n", "{\n`${`${\n1}`}`\n}\n"}};
    static const small_limits rooms[] = {{.stacks_max = 5}, {.stacks_max = 8},
        {.stacks_max = 8, .kept_max = 2}, {.stacks_max = 12}, {.stacks_max = 12, .kept_max = 3},
        {.stacks_max = 20}, {.stacks_max = 40}};
    uint32_t fits = 0;
    uint32_t shorts = 0;
    const uint32_t rooms_count = sizeof(rooms) / sizeof(rooms[0]);
    for (uint32_t index = 0; index < 2U * rooms_count; index += 1) {
        world self;
        world_make(&self, blk_grammar_typescript(), "let a = `${1}`;\n", index % 3U == 0 ? 60 : 600,
            rooms[index % rooms_count]);
        for (uint32_t round = 0; round < 3000; round += 1) {
            random_change(&self, pieces[index / rooms_count]);
            bk_colours_follow(&self.colours);
            uint32_t steps = world_random(&self, 40);
            if (round % 3U == 0) (void)bk_colours_run(&self.colours, &steps);
            if (round % 3U == 1U) {
                const bk_token *first = NULL;
                uint32_t count = 0;
                const uint32_t line = world_random(&self, world_lines(&self));
                (void)bk_colours_show(&self.colours, line, &steps, &first, &count);
            }
            if (round % 5U != 4U) continue;
            const uint32_t is_short = little_check(&self);
            shorts += is_short;
            fits += 1U - is_short;
        }
        world_close(&self);
    }
    TEST_CHECK(fits > 500);
    TEST_CHECK(shorts > 500);
}

// What takes the places of the lexer goes, and the lines that had none are as in the text opened
// again, also if nobody touches them.
static void lines_without_room_get_their_colours_later(void) {
    static world self;
    static const char *const rest = "[\n/* a\n\"b\" */\n\"c\"]\n";
    char *deep = deep_text();
    const uint32_t deep_bytes = (uint32_t)strlen(deep);
    char *text = malloc(deep_bytes + strlen(rest) + 1U);
    TEST_CHECK(text != NULL);
    // The other one brings the end. NOLINTNEXTLINE(bugprone-not-null-terminated-result)
    memcpy(text, deep, deep_bytes);
    memcpy(&text[deep_bytes], rest, strlen(rest) + 1U);
    world_make(&self, blk_grammar_json(), text, DEEP_LINES + 8U, (small_limits){.kept_max = 0});
    uint32_t steps = UINT32_MAX;
    TEST_CHECK(bk_colours_run(&self.colours, &steps));
    const bk_token *first = NULL;
    uint32_t count = 0;
    TEST_CHECK(bk_colours_line(&self.colours, DEEP_LINES + 2U, &steps, &first, &count));
    TEST_CHECK(first[0].kind == BK_CODE_STRING); // The comment had no room.
    bk_colours_open(&self.model, self.document, self.language);
    TEST_CHECK(bk_colours_run(&self.model, &steps));
    TEST_CHECK(self.model.short_first == self.colours.short_first);
    write_at(&self, 0, deep_bytes, "");
    steps = UINT32_MAX;
    TEST_CHECK(bk_colours_run(&self.colours, &steps));
    TEST_CHECK(bk_colours_line(&self.colours, 2, &steps, &first, &count));
    TEST_CHECK(first[0].kind == BK_CODE_COMMENT);
    world_check(&self);
    TEST_CHECK(self.model.short_first == BK_INDEX_NONE);
    world_close(&self);
    free(text);
    free(deep);
}

static void random_edits_equal_the_model(void) {
    random_edits(0);
}

// With more edits than stretches of old states, some lines are coloured again for nothing.
static void a_few_stretches_are_enough_to_be_right(void) {
    random_edits(2);
    random_edits(5);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(tokens_have_their_kind),
        TEST_CASE(a_letter_inserted_has_its_kind),
        TEST_CASE(a_letter_inserted_at_each_place_of_a_long_line),
        TEST_CASE(an_edit_keeps_what_it_does_not_change),
        TEST_CASE(a_long_line_counts_as_many),
        TEST_CASE(only_what_changed_is_read_again),
        TEST_CASE(a_line_is_read_once),
        TEST_CASE(lines_are_read_until_one_ends_as_before),
        TEST_CASE(old_tokens_stay_too),
        TEST_CASE(lines_after_the_room_are_plain),
        TEST_CASE(a_full_lexer_does_not_look_again_each_time),
        TEST_CASE(lines_without_room_get_their_colours_later),
        TEST_CASE(each_edit_of_a_command_keeps_the_lines_after_it),
        TEST_CASE(random_edits_equal_the_model),
        TEST_CASE(random_edits_in_a_little_room),
        TEST_CASE(a_few_stretches_are_enough_to_be_right),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

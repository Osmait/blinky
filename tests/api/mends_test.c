// What the grammars of Blinky have and the ones of Monaco do not: `oracle/own/mends.mjs`.
#include "api/view_world.h"
#include "blinky_grammars.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define GRAMMARS_MAX 128U
#define LINES_MAX 8U
#define TOKENS_MAX 64U

static app_memory memory;
static blk_languages *languages;
static blk_lexer *lexer;

static const uint8_t *letters(const char *text) {
    return (const uint8_t *)text;
}

static uint32_t language_find(const char *name) {
    uint32_t language = BLK_LANGUAGE_UNKNOWN;
    const blk_result result = blk_language_find(languages, letters(name), strlen(name), &language);
    if (result != BLK_OK) (void)printf("nobody knows %s\n", name);
    TEST_CHECK(result == BLK_OK);
    return language;
}

static bool is_language(uint32_t language, const char *name) {
    return language == language_find(name);
}

// Colours -----------------------------------------------------------------------------------------

typedef struct painted {
    blk_token tokens[TOKENS_MAX];
    blk_line_colours colours;
} painted;

static void paint(painted *self, uint32_t state, const char *line) {
    self->colours = (blk_line_colours){.size = sizeof(self->colours),
        .state = state,
        .text_bytes = strlen(line),
        .text = letters(line),
        .tokens = self->tokens,
        .tokens_max = TOKENS_MAX};
    TEST_CHECK(blk_lexer_line(lexer, &self->colours) == BLK_OK);
    TEST_CHECK(self->colours.outcome == BLK_COLOURS_GOOD);
    TEST_CHECK(self->colours.is_cut == 0);
}

typedef struct piece_of_code {
    const char *language;
    const char *lines[LINES_MAX];
} piece_of_code;

static const piece_of_code pieces[] = {
    {"shell", {"echo it\\'s"}},
    {"shell", {"echo \"a \\\" b\""}},
    {"shell", {"echo 'a'\\''b'"}},
    {"shell", {"echo $'it\\'s' $\"a\\\"b\""}},
    {"shell", {"cat <<EOF", "it's here", "EOF"}},
    {"shell", {"cat <<-'E-1' | grep \"x\" > y", "\tit's $(", "\tE-1"}},
    {"shell", {"cat << \"THE END\"", "", "it's", "THE END"}},
    {"shell", {"cat <<\\X >y", "`", "X"}},
    {"shell", {"a=$(cat <<EOF", "it's", "EOF", ")"}},
    {"shell", {"cat <<<\"it's\"; cat <<< word"}},
    {"shell", {"[ x$(f \"$(g)\" || true) = \"x$p\" ]"}},
    {"shell", {"a=\"$(echo \"it's $(date \"+%Y\")\")\""}},
    {"shell", {"a=\"`echo \"it's\"`\""}},
    {"shell", {"a=$(b", "  (c)", ")"}},
    {"shell", {"a=\"${x:-it's}\" b=${x%'}'} c=\"${x//\\\"/}\" d=\"${x:-\"it's\"}\" e=${x:-${y}}"}},
    {"shell", {"a=$((1 << 2)); ((b <<= c, d = (4 << 1))); e=$((16#ff + 10#$x))"}},
    {"shell", {"ruby <<END", "def a", "end", "puts %q(it's)", "END"}},
    {"shell", {"cat <<EOF.1", "a", "EOF", "EOF.1"}},
    {"shell", {"cat <<E.O", "it's", "E.O"}},
    {"shell", {"cat <<-\\E.O;", "it's", "\tE.O"}},
    {"shell", {"cat <<'a.b $c' | d", "it's", "a.b $c"}},
    {"shell", {"a[1<<2]=x"}},
    {"shell", {"echo $[1<<2]"}},
    {"shell", {"cat <<E\"O\"F"}},
    {"shell", {"cat <<A <<B <<C", "it's", "A", "B", "it's", "C", "a"}},
    {"shell", {"cat <<A <<-B >c", "it's", "A", "", "it's", "\tB", "a"}},
    {"shell", {"x=\"$(case $1 in a) echo b;; *) echo \"it's\";; esac)\""}},
    {"shell", {"x=$(case $1 in (a) (case b in b) c;; esac);; esac)"}},
    {"shell", {"x=\"$(grep case file in dir)\""}},
    {"shell", {"echo \"$(echo just in case you are in doubt)\""}},
    {"shell", {"n=\"$(wc -l < case )\"; for i in a b; do echo \"$i\"; done"}},
    {"shell", {"x=\"$(grep --ignore-case foo in bar)\""}},
    {"shell", {"x=\"$(grep \\", "  case file)\""}},
    {"shell", {"y=$(echo do case a in b)"}},
    {"shell", {"x=\"$(case $1 in a) echo b;; esac)\""}},
    {"shell", {"x=\"$(case $1 in a) echo esac;; b) echo \"it's\";; esac)\""}},
    {"shell", {"x=\"$( case $1", "in a) echo \"it's\";; esac)\""}},
    {"shell", {"x=$(a && case $1 in b) y=;; esac; case $2 in c) d;; esac)"}},
    {"shell", {"x=$(", "  case $1 in", "  a) b ;;", "  *) case $2 in c) d;; esac", "  esac", ")"}},
    {"shell", {"x=$(for i in a; do case $i in a) if b; then c; fi esac; done)"}},
    {"shell", {"x=$(if a; then case b in b) { c; } esac; else", "case d in d) (e) ;; esac; fi)"}},
    {"shell", {"x=${y:-$(case $1 in a) b;; esac)} z=$( (case $1 in a) b;; esac) )"}},
    {"python", {"q = f\"\"\"", "select {a} from {{b}} where c = 'd''", "\"\"\""}},
    {"python", {"q = f'''", "it is \\''' {a[1:2]:>{b}}", "'''"}},
    {"python", {"'''it's \\''' '''"}},
    {"python", {"\"\"\"a \\\"\"\" \"\"\""}},
    {"python", {"x = f\"{{\""}},
    {"python", {"x = f''"}},
    {"mysql", {"SELECT 'a\\'b', \"c\\\"d\", '\\\\';"}},
    {"pgsql", {"SELECT E'a\\'b', 'c\\', 'd''e';"}},
    {"pgsql", {"SELECT $$it's$$, $q$it's$q$;"}},
    {"redis", {"SET a \"b\\\"c\" 'it\\'s'"}},
    {"swift", {"let a = \"\"\"", "b \\\"\"\" c", "\"\"\""}},
    {"c", {"#include FT_FREETYPE_H"}},
    {"cpp", {"#include"}},
    {"typescript", {"const a = /^[^/:]+:\\/*$/;"}},
    {"javascript", {"const a = /[/]/g, b = c / d[1] / e;"}},
    {"perl", {"$x =~ s/a/b/;", "a"}},
    {"perl", {"$x =~ s/^\\s+//;", "$x =~ m/a/", "a"}},
    {"perl", {"$x =~ s/\"/\\\"/g; tr/a'/b\"/; y/a/'/d;"}},
    {"perl", {"s{", " a's {1}}", " # it's", " {b\"s}gx;"}},
    {"perl", {"s{a}/it's/; s(a)[']; s<a> <\">e; s,',\",; tr{'}{\"}; m{a{1}'}x;"}},
    {"perl", {"$x = $x << 2; $y = 1 <<$z;"}},
    {"perl", {"my $f = 1<<BITS;"}},
    {"perl", {"my $f = 1<<index($x, $y);"}},
    {"perl", {"my $f = (1)<<FOO | 2;"}},
    {"perl", {"my $f = 1<<$n;"}},
    {"perl", {"my $f = $x << width();"}},
    {"perl", {"$f = 0x1F<<A | 1_000 <<B | 1.5e3<<C | 1e3<<D | $a[1] <<E | f() <<~F | 2<<'3';"}},
    {"perl", {"print <<EOT;", "it's", "EOT"}},
    {"perl", {"f(<<A, <<B);", "it's", "A", "it's", "B", "a"}},
    {"perl", {"$x = <<~EOT;", "it's", "  EOT"}},
    {"perl", {"print {$out[1]} <<EOT . (1 << 2);", "it's", "EOT"}},
    {"perl", {"print $out <<EOT;", "it's", "EOT"}},
    {"perl", {"if ($a eq '\\\\') { f('it\\'s'); }"}},
    {"perl", {"$h{y} = 1; $h{ s }; %a = (s => 1, q=>2); $a->y('b'); sub m { }"}},
    {"perl", {"s@a@b@g; s$'$a$; my(@o)=`it's $x`;"}},
    {"perl", {"if (/it's/ && !/[/\"]/x) {} $y =~ /'/ or split /\"/ and f;"}},
    {"perl", {"local $\" = ','; $' . $x;"}},
    {"perl", {"print <<\"A B\", \"c\";", "it's", "A B"}},
    {"perl", {"f(<<A, <<~'B');", "it's", "A", "\"", "  B", "a"}},
    {"perl", {"print <<A . 'b';", "A;", " A", "A"}},
    {"php", {"$a = <<<EOT", "it's", "EOT;"}},
    {"php", {"f(<<<'EOT'", "it's EOT", "  EOTA \"", "  EOT, \"b\");"}},
    {"php", {"$a = <<<\"EOT\"", "", "\"", "EOT . 'c';"}},
    {"markdown", {"Works with node <18 and later."}},
    {"markdown", {"we <3 you"}},
    {"markdown", {"less than <0.1% of them"}},
    {"markdown", {"a Map<String, List<X>> or <a.b c"}},
    {"markdown", {"if a <b then", ""}},
    {"markdown", {"if a <b then", "```", "ls a", "```"}},
    {"markdown", {"<b>c</b> <br/> <my-tag a=\"b\"> <https://a.b/c> <me@x.org>"}},
    {"markdown", {"<div class=\"a\"", "  id=\"b\"", ">"}},
};

// The line after it is as it would be alone, and so is every one below.
static void the_line_after_it_is_code_again(void) {
    for (uint32_t index = 0; index < sizeof(pieces) / sizeof(pieces[0]); index += 1) {
        const piece_of_code *code = &pieces[index];
        uint32_t start = 0;
        TEST_CHECK(blk_lexer_start(lexer, language_find(code->language), &start) == BLK_OK);
        painted one = {.colours = {.state = start}};
        if (is_language(language_find(code->language), "php")) {
            paint(&one, start, "<?php");
            start = one.colours.state;
        }
        for (uint32_t line = 0; line < LINES_MAX && code->lines[line] != NULL; line += 1) {
            paint(&one, one.colours.state, code->lines[line]);
        }
        if (one.colours.state != start) {
            (void)printf("%s: %s\n", code->language, code->lines[0]);
        }
        TEST_CHECK(one.colours.state == start);
    }
}

static void type_is(const painted *line, uint32_t place, const char *expected) {
    uint32_t token = 0;
    while (token + 1U < line->colours.tokens_count && line->tokens[token + 1U].start <= place) {
        token += 1;
    }
    const uint8_t *name = NULL;
    uint64_t size = 0;
    TEST_CHECK(blk_lexer_type(lexer, line->tokens[token].type, &name, &size) == BLK_OK);
    TEST_CHECK(size == strlen(expected));
    TEST_CHECK(memcmp(name, expected, (size_t)size) == 0);
}

static void what_is_inside_has_its_colour(void) {
    uint32_t start = 0;
    TEST_CHECK(blk_lexer_start(lexer, language_find("shell"), &start) == BLK_OK);
    painted line;
    paint(&line, start, "cat <<EOF | if");
    type_is(&line, 6, "string.heredoc.shell");
    type_is(&line, 12, "keyword.shell");
    paint(&line, line.colours.state, "if");
    type_is(&line, 0, "string.heredoc.shell");
    paint(&line, line.colours.state, " EOF");
    type_is(&line, 1, "string.heredoc.shell");
    paint(&line, line.colours.state, "EOF");
    type_is(&line, 0, "string.heredoc.delimiter.shell");
    // The shell looks at capitals, in its words too.
    paint(&line, line.colours.state, "IF");
    type_is(&line, 0, "");
    paint(&line, start, "a <<E.O.F");
    paint(&line, line.colours.state, "E.O");
    type_is(&line, 0, "string.heredoc.shell");
    paint(&line, line.colours.state, "E.O.F");
    type_is(&line, 0, "string.heredoc.delimiter.shell");
    paint(&line, start, "$(case a in b) if;; esac)");
    type_is(&line, 9, "keyword.shell");
    type_is(&line, 15, "keyword.shell");
    type_is(&line, 20, "keyword.shell");
    type_is(&line, 24, "variable.shell");
    paint(&line, start, "a=\"b $(if) c\"");
    type_is(&line, 3, "string.shell");
    type_is(&line, 7, "keyword.shell");
    type_is(&line, 11, "string.shell");
    // The code between two `$$` keeps its colours.
    TEST_CHECK(blk_lexer_start(lexer, language_find("pgsql"), &start) == BLK_OK);
    paint(&line, start, "AS $$ SELECT 'a' $$ AS");
    type_is(&line, 6, "keyword.sql");
    type_is(&line, 14, "string.sql");
    type_is(&line, 20, "keyword.sql");
    TEST_CHECK(blk_lexer_start(lexer, language_find("python"), &start) == BLK_OK);
    paint(&line, start, "f\"\"\"{{a}} {b}");
    type_is(&line, 5, "string.python");
    type_is(&line, 11, "identifier.python");
}

// The word that ends a here document has any letters, and nothing but the whole word ends it.
static void document_word(test_random *random, char *word, size_t word_max) {
    static const char *const letters_of_words[] = {
        "E", "e", "O", "F", "1", ".", ":", "-", "_", "+", "/", "@", "%", "\xC3\xB1"};
    const uint32_t count = sizeof(letters_of_words) / sizeof(letters_of_words[0]);
    word[0] = '\0';
    // The first one is a letter, so that `<<-` has only one meaning.
    test_text_add(word, word_max, (test_random_next(random) & 1U) != 0 ? "E" : "e");
    for (uint32_t more = test_random_next(random) % 6U; more > 0; more -= 1) {
        test_text_add(word, word_max, letters_of_words[test_random_next(random) % count]);
    }
}

static void document_line(test_random *random, const char *word, char *line, size_t line_max) {
    static const char *const others[] = {
        "it's", "\"", "`", "$(", "", "a <<b", "\\", "case x in a)"};
    const uint32_t kind = test_random_next(random) % 12U;
    line[0] = '\0';
    if (kind < 8U) {
        test_text_add(line, line_max, others[kind]);
        return;
    }
    if (kind == 8U) test_text_add(line, line_max, " ");
    test_text_add(line, line_max, word);
    if (kind == 9U) test_text_add(line, line_max, "x");
    // Without its last letter, if that is one byte.
    const size_t last = strlen(line) - 1U;
    if (kind == 10U) line[(uint8_t)line[last] < 0x80U ? last : 0U] = '\0';
    // The same word with the first letter as the other `e`.
    if (kind == 11U) line[0] = line[0] == 'E' ? 'e' : 'E';
}

static void documents_of_shell_made_by_chance(void) {
    static const char *const opens[][2] = {
        {"cat <<", ""}, {"cat <<\\", " | b"}, {"cat << '", "' >c"}, {"a \"b\"; c 3<<\"", "\";"}};
    test_random random = {.state = 442};
    for (uint32_t turn = 0; turn < 2000; turn += 1) {
        // Each word is one more state.
        blk_lexer_clear(lexer);
        uint32_t start = 0;
        TEST_CHECK(blk_lexer_start(lexer, language_find("shell"), &start) == BLK_OK);
        char word[32];
        char line[64] = "";
        document_word(&random, word, sizeof(word));
        const char *const *open = opens[test_random_next(&random) % 4U];
        test_text_add(line, sizeof(line), open[0]);
        test_text_add(line, sizeof(line), word);
        test_text_add(line, sizeof(line), open[1]);
        painted one;
        paint(&one, start, line);
        for (uint32_t inside = test_random_next(&random) % 6U; inside > 0; inside -= 1) {
            document_line(&random, word, line, sizeof(line));
            paint(&one, one.colours.state, line);
            TEST_CHECK(one.colours.state != start);
        }
        paint(&one, one.colours.state, word);
        if (one.colours.state != start) (void)printf("%s%s%s\n", open[0], word, open[1]);
        TEST_CHECK(one.colours.state == start);
    }
}

// One statement: an operator that quotes, between any letters, with quotes inside of it.
static void quote_of_perl(test_random *random, char *line, size_t line_max) {
    static const char *const names[] = {"q", "qq", "qw", "qx", "m", "qr", "s", "tr", "y"};
    static const char *const pairs[][2] = {{"(", ")"}, {"[", "]"}, {"{", "}"}, {"<", ">"},
        {"/", "/"}, {"!", "!"}, {",", ","}, {"|", "|"}, {"#", "#"}, {"@", "@"}, {"%", "%"},
        {"'", "'"}, {"\"", "\""}};
    static const char *const insides[] = {"", "a", "\\\\", "it\\'s \\\"", "$x y", "my $", "\\/"};
    static const char *const flags[] = {"", "", "g", "ex"};
    const uint32_t name = test_random_next(random) % 9U;
    const char *const *pair = pairs[test_random_next(random) % 13U];
    line[0] = '\0';
    test_text_add(line, line_max, (test_random_next(random) & 1U) != 0 ? "$x =~ " : "f ");
    test_text_add(line, line_max, names[name]);
    for (uint32_t half = 0; half < (name >= 6U ? 2U : 1U); half += 1) {
        if (half == 0 || pair[0] != pair[1]) test_text_add(line, line_max, pair[0]);
        test_text_add(line, line_max, insides[test_random_next(random) % 7U]);
        // A pair inside of another one does not end it.
        if (pair[0][0] != pair[1][0] && (test_random_next(random) & 1U) != 0) {
            test_text_add(line, line_max, pair[0]);
            test_text_add(line, line_max, "'");
            test_text_add(line, line_max, pair[1]);
        }
        test_text_add(line, line_max, pair[1]);
    }
    if (name >= 4U) test_text_add(line, line_max, flags[test_random_next(random) % 4U]);
    test_text_add(line, line_max, (test_random_next(random) & 1U) != 0 ? ";" : " or my $y;");
}

static void quotes_of_perl_made_by_chance(void) {
    uint32_t start = 0;
    TEST_CHECK(blk_lexer_start(lexer, language_find("perl"), &start) == BLK_OK);
    test_random random = {.state = 441};
    for (uint32_t turn = 0; turn < 4000; turn += 1) {
        char line[128];
        quote_of_perl(&random, line, sizeof(line));
        painted one;
        paint(&one, start, line);
        if (one.colours.state != start) (void)printf("%s\n", line);
        TEST_CHECK(one.colours.state == start);
    }
}

static void what_is_inside_of_perl_and_php(void) {
    uint32_t start = 0;
    TEST_CHECK(blk_lexer_start(lexer, language_find("perl"), &start) == BLK_OK);
    painted line;
    paint(&line, start, "s/a/b/g; tr/a/b/; $h{y}; m{a}");
    type_is(&line, 0, "regexp.delim.perl");
    type_is(&line, 2, "regexp.perl");
    type_is(&line, 3, "regexp.delim.perl");
    type_is(&line, 4, "string.perl");
    type_is(&line, 5, "regexp.delim.perl");
    type_is(&line, 6, "regexp.modifier.perl");
    type_is(&line, 7, "delimiter.perl");
    type_is(&line, 9, "string.delim.perl");
    type_is(&line, 14, "string.perl");
    type_is(&line, 21, "");
    // A flag is in the line of its match.
    paint(&line, line.colours.state, "my $a;");
    type_is(&line, 0, "type.identifier.perl");
    paint(&line, start, "f(<<A, my $b);");
    type_is(&line, 2, "string.heredoc.delimiter.perl");
    type_is(&line, 7, "type.identifier.perl");
    paint(&line, line.colours.state, "my");
    type_is(&line, 0, "string.heredoc.perl");
    TEST_CHECK(blk_lexer_start(lexer, language_find("php"), &start) == BLK_OK);
    paint(&line, start, "<?php $a = <<<A");
    type_is(&line, 11, "string.heredoc.delimiter.php");
    paint(&line, line.colours.state, "if");
    type_is(&line, 0, "string.heredoc.php");
    paint(&line, line.colours.state, " A if");
    type_is(&line, 1, "string.heredoc.delimiter.php");
    type_is(&line, 3, "keyword.php");
}

static void a_tag_of_markdown_has_a_name(void) {
    uint32_t start = 0;
    TEST_CHECK(blk_lexer_start(lexer, language_find("markdown"), &start) == BLK_OK);
    painted line;
    paint(&line, start, "a <3 *b* <c.d *e*");
    type_is(&line, 2, "");
    type_is(&line, 5, "emphasis.md");
    type_is(&line, 9, "");
    type_is(&line, 14, "emphasis.md");
    paint(&line, start, "<my-tag a=\"b\"> <br/> </b>");
    type_is(&line, 0, "tag.md");
    type_is(&line, 8, "attribute.name.html.md");
    type_is(&line, 10, "string.html.md");
    type_is(&line, 15, "tag.md");
    type_is(&line, 21, "tag.md");
    // An address has the colours of a tag, and what is in it is no emphasis.
    paint(&line, start, "<https://a.b/?x=*1*> <1.b@x.org> *c*");
    type_is(&line, 0, "tag.md");
    type_is(&line, 17, "attribute.name.html.md");
    type_is(&line, 19, "tag.md");
    type_is(&line, 21, "tag.md");
    type_is(&line, 31, "tag.md");
    type_is(&line, 33, "emphasis.md");
    paint(&line, start, "<div class=\"a\"");
    paint(&line, line.colours.state, "  id=\"b\">");
    type_is(&line, 2, "attribute.name.html.md");
    type_is(&line, 8, "tag.md");
    TEST_CHECK(line.colours.state == start);
}

// Names ------------------------------------------------------------------------------------------

static void names_that_people_write(void) {
    static const char *const names[][2] = {{"bash", "shell"}, {"zsh", "shell"},
        {"console", "shell"}, {"shellscript", "shell"}, {"tsx", "typescript"},
        {"typescriptreact", "typescript"}, {"jsx", "javascript"}, {"javascriptreact", "javascript"},
        {"golang", "go"}, {"rs", "rust"}, {"cs", "csharp"}, {"docker", "dockerfile"},
        {"jsonc", "json"}, {"md", "markdown"}, {"kt", "kotlin"}};
    for (uint32_t index = 0; index < sizeof(names) / sizeof(names[0]); index += 1) {
        TEST_CHECK(is_language(language_find(names[index][0]), names[index][1]));
    }
}

static void files_of_people(void) {
    static const char *const files[][3] = {{"install", "#!/bin/bash", "shell"},
        {"configure", "#! /bin/sh", "shell"}, {"tool", "#!/usr/bin/env zsh", "shell"},
        {"tool", "#!/usr/bin/env python3", "python"}, {"/a/.bashrc", "", "shell"},
        {".zshrc", "", "shell"}, {"a.zsh", "", "shell"}, {"Containerfile", "", "dockerfile"},
        {"types.pyi", "", "python"}, {"a.ipp", "", "cpp"}, {"a.inl", "", "cpp"}};
    for (uint32_t index = 0; index < sizeof(files) / sizeof(files[0]); index += 1) {
        const char *const *file = files[index];
        uint32_t language = BLK_LANGUAGE_UNKNOWN;
        TEST_CHECK(blk_lexer_language_of_file(lexer, letters(file[0]), strlen(file[0]),
                       letters(file[1]), strlen(file[1]), &language) == BLK_OK);
        TEST_CHECK(is_language(language, file[2]));
    }
    uint32_t language = 0;
    TEST_CHECK(blk_lexer_language_of_file(lexer, letters("a"), 1, letters("#!/bin/fish"), 11,
                   &language) == BLK_NOTHING_TO_DO);
}

// Comments ---------------------------------------------------------------------------------------

static void text_is(const view_world *world, const char *expected) {
    char text[256];
    uint64_t size = 0;
    const blk_text *shown = blk_document_text(world->document);
    TEST_CHECK(blk_text_read(shown, 0, (uint8_t *)text, sizeof(text), &size) == BLK_OK);
    TEST_CHECK(size == strlen(expected));
    TEST_CHECK(memcmp(text, expected, (size_t)size) == 0);
}

static blk_result comment(view_world *world, uint32_t kind) {
    const blk_editor_command command = {.size = sizeof(command), .kind = kind, .count = 1};
    return blk_editor_do(world->editor, &command, NULL);
}

// One that has none is here because its language has none, or because nobody knows which one.
static bool has_no_comments(uint32_t language) {
    static const char *const names[] = {"csp", "plaintext", "redis", "restructuredtext"};
    for (uint32_t index = 0; index < sizeof(names) / sizeof(names[0]); index += 1) {
        if (is_language(language, names[index])) return true;
    }
    return false;
}

static void every_language_has_a_comment(void) {
    const blk_grammar *grammars[GRAMMARS_MAX];
    const uint32_t count = blk_grammars_all(grammars, GRAMMARS_MAX);
    static view_world world;
    view_world_open(&world, "a", NULL);
    for (uint32_t language = 0; language < count; language += 1) {
        TEST_CHECK(blk_editor_language_set(world.editor, languages, language) == BLK_OK);
        const blk_result result = comment(&world, BLK_DO_LINE_COMMENT);
        TEST_CHECK(result == (has_no_comments(language) ? BLK_NOTHING_TO_DO : BLK_OK));
        if (result == BLK_OK) TEST_CHECK(comment(&world, BLK_DO_LINE_COMMENT) == BLK_OK);
        text_is(&world, "a");
    }
    TEST_CHECK(blk_editor_language_set(world.editor, NULL, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    view_world_close(&world);
}

static void the_marks_are_the_ones_of_the_language(void) {
    static const char *const marks[][3] = {{"dockerfile", "# a", ""}, {"tcl", "# a", ""},
        {"julia", "# a", "#= a =#"},
        {"liquid", "{% comment %} a {% endcomment %}", "{% comment %} a {% endcomment %}"},
        {"freemarker2", "<#-- a -->", "<#-- a -->"},
        {"freemarker2.tag-angle.interpolation-dollar", "<#-- a -->", "<#-- a -->"},
        {"freemarker2.tag-bracket.interpolation-dollar", "[#-- a --]", "[#-- a --]"},
        {"vb", "' a", ""}, {"mips", "# a", ""}};
    static const uint32_t kinds[] = {BLK_DO_LINE_COMMENT, BLK_DO_BLOCK_COMMENT};
    for (uint32_t index = 0; index < sizeof(marks) / sizeof(marks[0]); index += 1) {
        for (uint32_t kind = 0; kind < 2; kind += 1) {
            static view_world world;
            view_world_open(&world, "a", NULL);
            const blk_selection all = {0, 1};
            TEST_CHECK(blk_editor_select(world.editor, &all, 1, NULL) == BLK_OK);
            const uint32_t language = language_find(marks[index][0]);
            TEST_CHECK(blk_editor_language_set(world.editor, languages, language) == BLK_OK);
            const char *expected = marks[index][kind + 1U];
            const bool has = expected[0] != '\0';
            TEST_CHECK(comment(&world, kinds[kind]) == (has ? BLK_OK : BLK_NOTHING_TO_DO));
            text_is(&world, has ? expected : "a");
            TEST_CHECK(blk_editor_language_set(world.editor, NULL, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
            view_world_close(&world);
        }
    }
}

static void a_block_of_markdown(void) {
    static const char *const blocks[][3] = {{"```bash\n", "a", "# a"}, {"```tsx\n", "a", "// a"},
        {"```docker\n", "a", "# a"}, {"```golang\n", "a", "// a"},
        {"node <18\n\n```bash\n", "a", "# a"}, {"if a <b then\n```bash\n", "a", "# a"}};
    for (uint32_t index = 0; index < sizeof(blocks) / sizeof(blocks[0]); index += 1) {
        char text[64];
        (void)snprintf(text, sizeof(text), "%s%s\n```\n", blocks[index][0], blocks[index][1]);
        static view_world world;
        view_world_open(&world, text, NULL);
        const blk_document_colours_options options = {.size = sizeof(options),
            .language = language_find("markdown"),
            .allocator = app_allocator(&memory),
            .languages = languages,
            .document = world.document};
        blk_document_colours *colours = NULL;
        TEST_CHECK(blk_document_colours_create(&options, &colours) == BLK_OK);
        TEST_CHECK(blk_document_colours_run(colours, 10) == 1);
        TEST_CHECK(blk_editor_language_set(world.editor, languages, options.language) == BLK_OK);
        TEST_CHECK(blk_editor_colours_set(world.editor, colours) == BLK_OK);
        view_world_cursor(&world, strlen(blocks[index][0]));
        TEST_CHECK(comment(&world, BLK_DO_LINE_COMMENT) == BLK_OK);
        (void)snprintf(text, sizeof(text), "%s%s\n```\n", blocks[index][0], blocks[index][2]);
        text_is(&world, text);
        TEST_CHECK(blk_editor_colours_set(world.editor, NULL) == BLK_OK);
        blk_document_colours_destroy(colours);
        TEST_CHECK(blk_editor_language_set(world.editor, NULL, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
        view_world_close(&world);
    }
}

int main(void) {
    const blk_grammar *grammars[GRAMMARS_MAX];
    const uint32_t count = blk_grammars_all(grammars, GRAMMARS_MAX);
    TEST_CHECK(count <= GRAMMARS_MAX);
    const blk_allocator allocator = app_allocator(&memory);
    TEST_CHECK(blk_languages_create(&allocator, grammars, count, &languages) == BLK_OK);
    TEST_CHECK(blk_lexer_create(&allocator, languages, &lexer) == BLK_OK);
    static const test_case cases[] = {
        TEST_CASE(the_line_after_it_is_code_again),
        TEST_CASE(what_is_inside_has_its_colour),
        TEST_CASE(documents_of_shell_made_by_chance),
        TEST_CASE(quotes_of_perl_made_by_chance),
        TEST_CASE(what_is_inside_of_perl_and_php),
        TEST_CASE(a_tag_of_markdown_has_a_name),
        TEST_CASE(names_that_people_write),
        TEST_CASE(files_of_people),
        TEST_CASE(every_language_has_a_comment),
        TEST_CASE(the_marks_are_the_ones_of_the_language),
        TEST_CASE(a_block_of_markdown),
    };
    const int result = test_run(cases, sizeof(cases) / sizeof(cases[0]));
    blk_lexer_destroy(lexer);
    blk_languages_destroy(languages);
    TEST_CHECK(memory.alive == 0);
    return result;
}

#include "vim_phrases.h"

#include "test.h"

#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define PICK(names, choice) ((names)[(choice) % (sizeof(names) / sizeof((names)[0]))])

static const char *const phrase_counts[] = {"", "", "", "2", "3", "7"};
static const char *const phrase_registers[] = {"", "", "", "\"a", "\"A", "\"_", "\"+", "\"1"};
static const char *const phrase_operators[] = {"d", "c", "y", "d", "c", ">", "lt", "=", "gu", "gU",
    "g~", "g?", "gw", "gq", "gJ", "gc", "ys", "!", "zf", "g@"};
static const char *const phrase_motions[] = {"w", "b", "e", "ge", "W", "$", "0", "^", "j", "k", "G",
    "gg", "}", "{", ")", "(", "%", "f ", "to", "Fa", ";", ",", "fe\xCC\x81",
    "t\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD", "F\xF0\x9F\x87\xAA\xF0\x9F\x87\xB8", "/a<CR>", "?o<CR>",
    "/one/e<CR>", "//;/o<CR>", "2?a?;//<CR>", "'a", "`a", "`.", "`[", "']", "'}", "`{", "`)", "'(",
    "n", "N", "gn", "*", "]*", "[*", "]/", "]}", "[{", "])", "[(", "]m", "[[", "]]", "][", "]#",
    "H", "L", "gj", "gk", "gm", "g$", "|", "+", "-", "_", "iw", "aw", "iW", "is", "as", "ip", "ap",
    "i(", "a(", "i{", "a[", "i<lt>", "it", "at", "i\"", "a'", "i`", "a\"", "v}", "Vk", "vgj",
    "<C-v>j"};
/// They change something without waiting for more.
static const char *const phrase_changes[] = {"x", "X", "D", "J", "gJ", "~", "p", "P", "gp", "gP",
    "]p", "[p", "dd", "yyp", "rz", "r<CR>", "re\xCC\x81", "r\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD",
    "2r\xF0\x9F\x87\xAA\xF0\x9F\x87\xB8", "<C-a>", "<C-x>", "g&", "&", "u", "<C-r>", "xp", "ddp",
    "gvd", "gv<C-a>", "Vjg<C-a>", "@a", "@@", "@:", "gcc", "ds(", "cs({", "yss\"", "gwip", "gqG",
    "yi(p", "0y0Px", "qqyi\"$pj0q2@q", "O{/*}<Esc>0%", "O{ // }<Esc>0d%", "%", "d%", "dGvp",
    "3>>u<C-r>", "madv'a", "mbyyp`b", "mbyyP`b", "mbO<Esc>o<Esc>`b",
    "Oabcd<Esc>yypO<C-v><Tab>x<Esc>k0l<C-v>jjIz<Esc>", "O 017 <Esc>:set nf=octal<CR>0<C-a>"};
static const char *const phrase_inserts[] = {"i", "a", "I", "A", "o", "O", "R", "s", "S", "C", "cc",
    "cw", "ce", "gi", "gI", "c}", "cit", "ci(", "<C-v>jI", "<C-v>jA", "<C-v>2jllA", "<C-v>j$A",
    "V$%c", "<C-v>jlc", "<C-v>jlc", "vjc", "Vjc", "<C-v>jR", "gR",
    "Oabcd<Esc>yypO<C-v><Tab>x<Esc>k0l<C-v>jjI", "Oabcd<Esc>yypO<C-v><Tab><Esc>k0l<C-v>jjA",
    "<C-v>jI<Right>", "l<C-v>jI<End>", "w<C-v>jA<Home>", "w<C-v>2j$A<Left>"};
static const char *const phrase_typed[] = {"ab", " ", "one two ", "\xC3\xA9", "e\xCC\x81", "(", ")",
    "\"", "{<CR>", "}", "<CR>", "<Tab>", "    ", "<BS>", "<BS><BS><BS>", "<Del>", "<C-w>", "<C-u>",
    "<Left>", "<Right>", "<Up>", "<Down>", "<Home>", "<End>", "<C-t>", "<C-d>", "<C-g>u", "<C-g>j",
    "<C-r>a", "<C-r>\"", "<C-r><C-o>a", "<C-r><C-p>\"", "<C-r><C-r>a", "<C-r><C-o>+", "<C-o>x",
    "<C-o>dw", "<C-o>D", "<C-o>$", "<C-o>@a", "<C-o>u", "<C-o>p", "<C-o>.", "<C-o>:s/a/b/<CR>",
    "<C-e>", "<C-y>", "<C-x><C-o>", "<C-x><C-u>", "<C-x>s", "<C-\\><C-n>", "<C-a>", "<C-v>065",
    "<C-k>a:", "017 -09 0x1f", "/* a", " */", "// b", "<lt>p>a<lt>/p>", "<Tab><Tab><BS>", "<Esc>gi",
    "<Insert>", "<C-o>v}d", "<C-o><C-v>jd", "<C-o>:normal ix<CR>", "<C-o>:normal! Ax<C-v><C-o><CR>",
    "<C-o>:g/o/normal cwx<C-v><C-o>u<CR>", "<C-o>:normal \"+p<CR>", "<C-o>:normal .<CR>"};
static const char *const phrase_ends[] = {"<Esc>", "<Esc>", "<Esc>.", "<Esc>j.", "<Esc>2.",
    "<Esc>u", "<Esc>u.", "<Esc>gvp", "<C-c>", "<Esc>U", "<Esc>`.x", "<Esc>\".p"};
static const char *const phrase_ranges[] = {"", "", "%", ".", ".,+1", ".,$", "2,3", "1,2", "$", "0",
    "'a,.", "'<lt>,'>", "/a/", "?o?", "/one/,$", ".,/a/+1", "\\/", "\\&", "/a/;+1", "-1,.", "'[,']",
    "'{,'}", "'(,')"};
static const char *const phrase_commands[] = {"d", "y a", "m0", "m$", "t.", "t0", "j", "j!", ">",
    "lt>", "p", "s/o/0/g", "s/a/b\\r/", "s/\\n//", "s/o\\n/x/e", "s/\\v(a|o)/\\1\\1/g", "s//z/",
    "~", "&&", "g/o/d", "g/a/s/a/b/", "v/a/j", "g/o/t.", "g/a/normal! J", "g/o/normal! Ax",
    "g/a/m0", "g/./normal .", "g/a/normal @a", "normal! x", "normal ia", "normal .", "normal! .",
    "normal @a", "normal! \"ap", "sort", "sort! n", "sort u", "sort /o\\|a/", "sort! #o# r",
    "let mapleader=\" \"|nnoremap <lt>leader>x dw",
    "let g:maplocalleader='g'|nmap <lt>localleader>q x", "let @/='o\\|a'", "let @a='x'.@\".'|'",
    "s/o/\\='('.submatch(0).')'/g", "s/a/\\='b'.x/", "s/\\w/<~>/", "s/~/Q/", "s/o/\\0~/", "s/a//",
    "s\\/z/", "s\\&~&", "g\\/d", "g\\&s//~/", "s~o~\\~~", "s/a/b/|s/o/~/|&&", "v /o/ d", "g  /a/j",
    "s /o/0/g", "retab! 3", "put a", "put! \"", "copy .", "k a", "@a", "le 4", "right 20", "center",
    "g/o/s/\\n/,/", "g/o/.,+1j", "g/a/undo", "s/o/x/|d", "s/o/x/ \"a|d", "d \"a", "%d", ".,$s/o/x/",
    "3>", "%g/o/d", "s/.*/\\U&/", "s/\\w\\+/\\L\\u&/g", "normal vl", "normal! V", "g/./normal vlo",
    "v/\\w/1,$-1normal gJ", "g/^$/normal yyjp", "g/^$/normal jo", "delm! a", "silent! normal! f(x",
    "silent! g/o/normal! f,xA;", "g/./silent! s/zz/x/|d", "silent! normal @a",
    "g/./s/[[:cntrl:]]/x/", "s/[\\t- ]/y/g", "%s/^ *\\|\\n/;/g", "%s/\\n\\|\\<\\w/&/g",
    "%s/o\\|\\(\\(o\\|a.*\\)\\n\\)\\@<=./a\\1/g",
    "%s/\\n\\|\\(;.*\\)\\@<=\\w/\\=submatch(1).\";\"/g"};
static const char *const phrase_options[] = {"set sts=3 et sw=3", "set sts=0 noet",
    "set sts=-1 sw=4", "set nf=octal,hex,alpha", "set nf=", "set tw=9 fo=tcroqn", "set tw=0",
    "set ts=3", "set sta", "set ve=all", "set ve=", "set sol", "set tildeop", "set notildeop",
    "set bs=", "set bs=2", "set ic scs", "set noic", "set nows", "set ww=h,l,<lt>,>",
    "set com=s1:/*,mb:*,ex:*/ fo+=ro", "set sel=exclusive", "set sel=inclusive",
    "set cb=unnamedplus", "set cb=", "set mps+=<lt>:>"};
static const char *const phrase_questions[] = {"d:g/o/s//x/c<CR>", "c:g/a/s//b\\r/c<CR>",
    ":g/./s/o/xy/gc<CR>", ":%s/o/xy/gc<CR>", ":g/a/s/a/b\\r/c<CR>", ":%g/o/s/\\n/,/c<CR>",
    ":g/one/s/e/<CR>", ":g/o/normal! :s/o/z/c\r<CR>", ":%normal! :s/a/zz/c\r<CR>",
    ":g/a/s/./&&/c|t.<CR>", ":g/o/put +<CR>", ":g/./normal \"+p<CR>", ":%normal! \"+P<CR>",
    ":g/a/put! +|s/$/;/<CR>"};
static const char *const phrase_answers[] = {
    "y", "n", "a", "l", "q", "<Esc>", "yy", "nyyn", "yu", "y<C-\\><C-n>", "<C-\\>y"};

// `vim_random_phrases_each` goes over all of them.
static_assert(sizeof(phrase_commands) / sizeof(phrase_commands[0]) <= VIM_PHRASE_ENTRIES &&
                  sizeof(phrase_changes) / sizeof(phrase_changes[0]) <= VIM_PHRASE_ENTRIES &&
                  sizeof(phrase_motions) / sizeof(phrase_motions[0]) <= VIM_PHRASE_ENTRIES &&
                  sizeof(phrase_typed) / sizeof(phrase_typed[0]) <= VIM_PHRASE_ENTRIES,
    "every one of a table is typed");

static void phrase_add(vim_phrase *phrase, uint32_t step, const char *keys) {
    TEST_CHECK(step < VIM_PHRASE_STEPS);
    TEST_CHECK(keys != NULL);
    test_text_add(phrase->steps[step], VIM_PHRASE_KEYS, keys);
    if (phrase->count <= step) phrase->count = step + 1U;
}

/// An operator and where it goes. `is_held` if something may happen while it waits for that.
static void phrase_operator(const uint8_t *choices, vim_phrase *phrase, bool is_held) {
    phrase_add(phrase, 0, PICK(phrase_registers, choices[0]));
    phrase_add(phrase, 0, PICK(phrase_counts, choices[1]));
    const char *key = PICK(phrase_operators, choices[2]);
    phrase_add(phrase, 0, key);
    const uint32_t step = is_held ? 1U : 0U;
    const char *motion = PICK(phrase_motions, choices[4]);
    if (is_held && choices[3] % 4U == 0) { // It waits while the person writes what to look for.
        phrase_add(phrase, 0, choices[3] % 8U == 0 ? "/" : ":");
        phrase_add(phrase, 1, choices[3] % 8U == 0 ? "o<CR>" : "+1<CR>");
    } else {
        phrase_add(phrase, step, PICK(phrase_counts, choices[3]));
        phrase_add(phrase, step, motion);
    }
    if (strcmp(key, "c") == 0) {
        phrase_add(phrase, step, PICK(phrase_typed, choices[5]));
        phrase_add(phrase, step, PICK(phrase_ends, choices[6]));
    } else if (strcmp(key, "ys") == 0) {
        phrase_add(phrase, step, choices[5] % 2U == 0 ? ")" : "tb>");
    } else if (choices[6] % 4U == 0) {
        phrase_add(phrase, step + 1U, PICK(phrase_ends, choices[7]));
    }
}

static void phrase_insert(const uint8_t *choices, vim_phrase *phrase) {
    phrase_add(phrase, 0, PICK(phrase_counts, choices[0]));
    phrase_add(phrase, 0, PICK(phrase_inserts, choices[1]));
    phrase_add(phrase, 0, PICK(phrase_typed, choices[2]));
    phrase_add(phrase, 0, PICK(phrase_typed, choices[3]));
    const uint32_t step = choices[4] % 2U;
    phrase_add(phrase, step, PICK(phrase_typed, choices[5]));
    phrase_add(phrase, step, PICK(phrase_typed, choices[6]));
    phrase_add(phrase, step + (choices[7] % 2U), PICK(phrase_ends, choices[8]));
}

static void phrase_line(const uint8_t *choices, vim_phrase *phrase) {
    phrase_add(phrase, 0, ":");
    if (choices[0] % 4U == 0) {
        phrase_add(phrase, 0, PICK(phrase_options, choices[1]));
    } else {
        phrase_add(phrase, 0, PICK(phrase_ranges, choices[1]));
        phrase_add(phrase, 0, PICK(phrase_commands, choices[2]));
    }
    phrase_add(phrase, 0, "<CR>");
    if (choices[3] % 3U == 0) phrase_add(phrase, 1, choices[4] % 2U == 0 ? "u" : "@:");
    if (choices[3] % 3U == 1) phrase_add(phrase, 1, choices[4] % 2U == 0 ? "A<Tab><BS><Esc>" : ".");
}

/// A command that asks, and what happens before the answer and after it.
static void phrase_question(const uint8_t *choices, vim_phrase *phrase) {
    phrase_add(phrase, 0, PICK(phrase_questions, choices[0]));
    phrase_add(phrase, 1, PICK(phrase_answers, choices[1]));
    phrase_add(phrase, 2, PICK(phrase_answers, choices[2]));
}

/// A macro that is recorded and used, also in the middle of an insert.
static void phrase_macro(const uint8_t *choices, vim_phrase *phrase) {
    static const char *const uses[] = {"@a", "3@a", "ib<C-o>@a", "Rb<C-o>@ac<Esc>",
        ":g/o/normal @a<CR>", "\"ap", "i<C-r>a<Esc>", "Vj:normal @a<CR>", "ix<C-o>2@ay<Esc>.",
        ":2,3@a<CR>"};
    phrase_add(phrase, 0, "qaq");
    phrase_add(phrase, 0, choices[0] % 4U == 0 ? "qA" : "qa");
    // One that uses itself goes on until the keys of a macro run out, which takes many seconds.
    const char *change = PICK(phrase_changes, choices[1]);
    phrase_add(phrase, 0, change[0] == '@' ? "x" : change);
    phrase_add(phrase, 0, PICK(phrase_motions, choices[2]));
    phrase_add(phrase, 0, "<Esc>q");
    phrase_add(phrase, choices[3] % 2U, PICK(uses, choices[4]));
}

/// A mark, or a change, and what goes back to it.
static void phrase_again(const uint8_t *choices, vim_phrase *phrase) {
    static const char *const marks[] = {"ma", "mA", "mB", "qaq", "m[", "m<lt>", "yy", "\"ayiw"};
    static const char *const backs[] = {"`a", "'a", "`A", "d`A", "'B", "``", "g;", "2g;", "g,", ".",
        "3.", "U", "UU", "u", "uu", "<C-r>", "g-", "g+", "gvd", "gvp", "`[v`]d", "`<lt>v`>U"};
    phrase_add(phrase, 0, PICK(marks, choices[0]));
    phrase_add(phrase, choices[1] % 2U, PICK(phrase_motions, choices[2]));
    phrase_add(phrase, choices[1] % 2U, PICK(phrase_changes, choices[3]));
    phrase_add(phrase, choices[1] % 3U, PICK(backs, choices[4]));
    phrase_add(phrase, choices[1] % 3U, PICK(backs, choices[5]));
}

void vim_phrase_make(const uint8_t choices[VIM_PHRASE_CHOICES], vim_phrase *phrase) {
    *phrase = (vim_phrase){.count = 0};
    const uint8_t *rest = &choices[1];
    const uint32_t kind = choices[0] % 10U;
    if (kind < 2) {
        phrase_operator(rest, phrase, kind == 0);
    } else if (kind < 5) {
        phrase_insert(rest, phrase);
    } else if (kind < 7) {
        phrase_line(rest, phrase);
    } else if (kind == 7) {
        phrase_question(rest, phrase);
    } else if (kind == 8) {
        phrase_macro(rest, phrase);
    } else {
        phrase_again(rest, phrase);
    }
    TEST_CHECK(phrase->count > 0);
}

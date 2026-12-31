// The line of `:` and of a search: what runs it, how its pattern and its keys are read, and what is
// kept of it, row by row, as Neovim 0.13 does it.
#include "test.h"
#include "vim_world.h"

#include <stddef.h>
#include <stdint.h>

/// An `<Esc>` that a mapping, a macro or a `:normal` types in the line of a `:` or of a search runs
/// that line. Only who types it leaves. The answers are of Neovim 0.13.
static void an_escape_that_nobody_types_runs_the_line(void) {
    static const vim_row rows[] = {
        {"one two\nfoo bar", ":nmap Q :d<lt>Esc><CR>Q", "foo bar", 0},
        {"one two\nfoo bar", ":nnoremap Q :d<lt>Esc><CR>Q", "foo bar", 0},
        {"one two\nfoo bar", ":nmap Q :d<lt>Esc>x<CR>Q", "oo bar", 0},
        {"one two\nfoo bar", ":cmap Q <lt>Esc><CR>:dQ", "foo bar", 0},
        {"one two\nfoo bar", ":cnoremap Q <lt>Esc><CR>:dQx", "oo bar", 0},
        {"one two\nfoo bar", ":cmap Q d<lt>Esc>x<CR>:Q", "oo bar", 0},
        {"one two\nfoo bar", ":nmap Q :d<lt>C-c><CR>Qx", "ne two\nfoo bar", 0},
        {"one two\nfoo bar", ":nmap Q :d<lt>C-c>x<CR>Q", "ne two\nfoo bar", 0},
        {"one two\nfoo bar", ":nmap Q /foo<lt>Esc><CR>Q", "one two\nfoo bar", 8},
        {"one two\nfoo bar", ":nmap Q /foo<lt>Esc>x<CR>Q", "one two\noo bar", 8},
        {"one two\nfoo bar", ":nmap Q d/foo<lt>Esc>x<CR>Q", "oo bar", 0},
        {"one two\nfoo bar", ":normal :d<C-v><Esc>x<CR>", "oo bar", 0},
        {"one two\nfoo bar", ":normal :d<CR>", "one two\nfoo bar", 0},
        {"one two\nfoo bar", ":imap Q <lt>C-o>:d<lt>Esc>x<CR>iQ<Esc>", "xfoo bar", 0},
        {"one two\nfoo bar", ":nmap Q :d<lt>C-[>x<CR>Q", "oo bar", 0},
        {"one two\nfoo bar", ":nmap Q :<lt>Esc>x<CR>Q", "ne two\nfoo bar", 0},
        {"one two\nfoo bar", ":nmap Q :foo<lt>Esc>x<CR>Q", "one two\nfoo bar", 0},
        {"one two\nfoo bar", ":nmap Q :d<lt>Esc>x<CR>:normal Q<CR>", "oo bar", 0},
        {"one two\nfoo bar", ":d<Esc>x", "ne two\nfoo bar", 0},
        {"one two\nfoo bar", ":nmap Q :<CR>Qd<Esc>x", "ne two\nfoo bar", 0},
    };
    vim_world_rows(rows, (uint32_t)(sizeof(rows) / sizeof(rows[0])));
}

/// After `:let @/` the next `n` goes forward, whatever the last search did, and Up does not give
/// that pattern, for nobody looked for it. The answers are of Neovim 0.13.
static void a_let_of_the_search_goes_forward(void) {
    static const vim_row rows[] = {
        {"b a\na b\nc a b", "j?b<CR>:let @/='a'<CR>n", "b a\na b\nc a b", 2},
        {"b a\na b\nc a b", "j?b<CR>:let @/='a'<CR>N", "b a\na b\nc a b", 10},
        {"b a\na b\nc a b", "j#:let @/='a'<CR>n", "b a\na b\nc a b", 4},
        {"b a\na b\nc a b", "j#:let @/='b'<CR>n", "b a\na b\nc a b", 6},
        {"b a\na b\nc a b", "j#:let @/.='\\\\|b'<CR>n", "b a\na b\nc a b", 2},
        {"b a\na b\nc a b", "j?b?e<CR>:let @/='a'<CR>n", "b a\na b\nc a b", 2},
        {"b a\na b\nc a b", "j?b?+1<CR>:let @/='a'<CR>n", "b a\na b\nc a b", 10},
        {"b aa\naa b\nc aa b", "j?aa?e<CR>:let @/='aa'<CR>n", "b aa\naa b\nc aa b", 5},
        {"b aa\naa b\nc aa b", "j/aa/e<CR>:let @/='aa'<CR>n", "b aa\naa b\nc aa b", 12},
        {"b aa\naa b\nc aa b", "j/aa/+1<CR>:let @/='aa'<CR>n", "b aa\naa b\nc aa b", 12},
        {"b aa\naa b\nc aa b", "j?aa<CR>:let @/='aa'<CR>?<CR>", "b aa\naa b\nc aa b", 12},
        {"b aa\naa b\nc aa b", "j?aa<CR>:let @/='aa'<CR>gnd", "b \naa b\nc aa b", 1},
        {"b aa\naa b\nc aa b", "j?aa<CR>:let @/='aa'<CR>dn", "b \naa b\nc aa b", 1},
        {"b aa\naa b\nc aa b", "j?aa<CR>:let @/=''<CR>n", "b aa\naa b\nc aa b", 2},
        {"b aa\naa b\nc aa b", "?aa<CR>:let @/=@/<CR>n", "b aa\naa b\nc aa b", 2},
        {"a\nb a\nb", "/b<CR>:let @/='a'<CR>/<C-p><CR>", "a\nb a\nb", 6},
        {"a\nb a\nb", "/b<CR>:let @/='a'<CR>/<C-p><C-p><CR>", "a\nb a\nb", 6},
        {"a\nb a\nb", "/b<CR>:let @/='a'<CR>:let @/.='x'<CR>", "a\nb a\nb", 2},
        {"a\nb a\nb", "/b<CR>:let @/.='x'<CR>", "a\nb a\nb", 2},
        {"a\nb a\nb", "/b<CR>:let @/ .= 'x'<CR>", "a\nb a\nb", 2},
        {"a\nb a\nb", ":let @/.='x'<CR>", "a\nb a\nb", 0},
        {"a\nb a\nb", "/b<CR>:let @/='a'<CR>:let @/.='x'<CR>\"/P", "a\naxb a\nb", 3},
        {"a\nb a\nb", "/b<CR>:let @/.='x'<CR>\"/P", "a\nbxb a\nb", 3},
        {"a\nb a\nb", ":let @/.='x'<CR>\"/P", "xa\nb a\nb", 0},
        {"a\nb a\nb", "/b<CR>:let @/='a'<CR>/<C-p><CR>x", "a\nb a\n", 6},
        {"a\nb a\nb", "/b<CR>:let @/='a'<CR>/<C-p><C-p><CR>x", "a\nb a\n", 6},
        {"a\nb a\nb", ":let @/='b'<CR>?<CR>x", "a\nb a\n", 6},
        {"a\nb a\nb", "?b<CR>:let @/='b'<CR>:s//x/<CR>n", "a\nb a\nx", 2},
    };
    vim_world_rows(rows, (uint32_t)(sizeof(rows) / sizeof(rows[0])));
}

/// A letter of control that is written as itself in a mapping is its key, and a CTRL-V before a
/// letter takes away what that letter means. The answers are of Neovim 0.13.
static void a_mapping_may_have_letters_of_control(void) {
    static const vim_row rows[] = {
        {"abc 1\ndef\nghi", ":nmap Q :d<C-v><CR><CR>Q", "def\nghi", 0},
        {"abc 1\ndef\nghi", ":nmap Q :d<C-v><CR>x<CR>Q", "ef\nghi", 0},
        {"abc 1\ndef\nghi", ":nmap Q <C-v><C-a>x<CR>Q", "abc \ndef\nghi", 3},
        {"abc 1\ndef\nghi", ":nmap Q iZ<C-v><Esc>x<CR>Q", "abc 1\ndef\nghi", 0},
        {"abc 1\ndef\nghi", ":imap Q <C-v><C-w>x<CR>Aab Q<Esc>", "abc 1x\ndef\nghi", 5},
        {"abc 1\ndef\nghi", ":imap Q <C-v><C-v><C-v><C-w>x<CR>Aab Q<Esc>", "abc 1x\ndef\nghi", 5},
        {"abc 1\ndef\nghi", ":imap Q <C-v><C-v>x<CR>Aab Q<Esc>", "abc 1ab x\ndef\nghi", 8},
        {"abc 1\ndef\nghi", ":imap Q <lt>C-v><C-v><C-w>x<CR>Aab Q<Esc>", "abc 1ab x\ndef\nghi", 9},
        {"abc 1\ndef\nghi", ":nmap <C-v><C-a> x<CR><C-a>", "bc 1\ndef\nghi", 0},
        {"abc 1\ndef\nghi", ":nmap <lt>C-a> x<CR><C-a>", "bc 1\ndef\nghi", 0},
        {"abc 1\ndef\nghi", ":nmap <lt>C-a> x<CR>:nunmap <C-v><C-a><CR><C-a>", "abc 2\ndef\nghi",
            4},
        {"abc 1\ndef\nghi", ":nmap <C-v><Esc>x x<CR><Esc>x", "bc 1\ndef\nghi", 0},
        {"abc 1\ndef\nghi", ":imap Q a<C-v><Tab>b<CR>AQ<Esc>", "abc 1a\tb\ndef\nghi", 7},
        {"abc 1\ndef\nghi", ":imap <C-v><Tab> ab<CR>A<Tab><Esc>", "abc 1\t\ndef\nghi", 5},
        {"abc 1\ndef\nghi", ":nmap Q f<C-v><Tab>x<CR>Q", "abc 1\ndef\nghi", 0},
        {"abc 1\ndef\nghi", ":nmap Q r<C-v><Tab>x<CR>Q", "bc 1\ndef\nghi", 0},
        {"abc 1\ndef\nghi", ":imap Q a<C-v><C-h>b<CR>AQ<Esc>", "abc 1b\ndef\nghi", 5},
        {"abc 1\ndef\nghi", ":imap Q <C-v><C-r>/<CR>AQ<Esc>", "abc 1\ndef\nghi", 4},
        {"abc 1\ndef\nghi", ":inoremap Q <C-v><C-o>x<CR>iabQ<Esc>", "abbc 1\ndef\nghi", 1},
        {"abc 1\ndef\nghi", ":nmap Q <C-v><C-v><C-v><C-v>jd<CR>Q", "bc 1\nef\nghi", 0},
        {"abc 1\ndef\nghi", ":s/$/<C-v><C-a>/<CR>", "abc 1\ndef\nghi", 0},
        {"abc 1\ndef\nghi", ":imap Q a<C-v><C-[>b<CR>AQ<Esc>", "abc 1a\ndef\nghi", 4},
        {"abc 1\ndef\nghi", ":nmap Q <C-v><C-]>x<CR>Q", "abc 1\ndef\nghi", 0},
        {"abc 1\ndef\nghi", ":nmap Q <C-v><C-v><lt>CR>x<CR>jQ", "abc 1\ndef\nghi", 6},
        {"abc 1\ndef\nghi", ":imap Q <C-v><C-v><lt>CR>x<CR>AQ<Esc>", "abc 1<CR>x\ndef\nghi", 9},
        {"abc 1\ndef\nghi", ":imap Q a<C-v><C-v>|b<CR>AQ<Esc>", "abc 1a|b\ndef\nghi", 7},
        {"abc 1\ndef\nghi", ":imap Q a<C-v>|b<CR>AQ<Esc>", "abc 1a\ndef\nghi", 5},
        {"abc 1\ndef\nghi", ":imap Q a<C-v><C-v><CR>AQ<Esc><Esc>", "abc 1a\ndef\nghi", 5},
        {"abc 1\ndef\nghi", ":imap Q a<C-v><C-v>éb<CR>AQ<Esc>", "abc 1aéb\ndef\nghi", 8},
        {"abc 1\ndef", ":imap <C-v><C-v><C-v><C-v> x<CR>A<C-v><Esc>", "abc 1x\ndef", 5},
        {"abc 1\ndef", ":imap Q a<C-v><C-v><CR>AQb<Esc>", "abc 1ab\ndef", 6},
        {"abc 1\ndef", ":imap Q a<C-v><C-v><C-v><C-v><CR>AQ065<Esc>", "abc 1aA\ndef", 6},
        {"abc 1\ndef", ":imap Q <C-v><C-v><CR>AQb<Esc>", "abc 1b\ndef", 5},
        {"abc 1\ndef", ":imap Q a<lt>C-v><CR>AQb<Esc>", "abc 1ab\ndef", 6},
        {"abc 1\ndef", ":imap Q a<lt>C-v><CR>AQ065<Esc>", "abc 1aA\ndef", 6},
        {"abc 1\ndef", ":nmap Q <C-v><C-v><CR>Qjx", "abc 1\nef", 6},
        {"abc 1\ndef", ":nmap <C-v><C-v> x<CR><C-v>x", "bc 1\ndef", 0},
        {"abc 1\ndef", ":nmap <lt>C-v> x<CR>:nunmap <C-v><C-v><C-v><C-v><CR><C-v>jx", "bc 1\nef",
            0},
    };
    vim_world_rows(rows, (uint32_t)(sizeof(rows) / sizeof(rows[0])));
}

/// Up in a `/` gives back all that was typed, with its offset, and in a `?` it is written for that
/// sign. A pattern of `:s` or of `*` has none. The answers are of Neovim 0.13.
static void the_history_of_a_search_has_its_offset(void) {
    static const vim_row rows[] = {
        {"ab\nab\ncd\nab\nef", "/ab/+1<CR>gg/<C-p><CR>", "ab\nab\ncd\nab\nef", 6},
        {"ab\nab\ncd\nab\nef", "/ab/e<CR>gg/<C-p><CR>", "ab\nab\ncd\nab\nef", 4},
        {"ab\nab\ncd\nab\nef", "/ab/e<CR>gg?<C-p><CR>", "ab\nab\ncd\nab\nef", 10},
        {"ab\nab\ncd\nab\nef", "?ab?+1<CR>gg?<C-p><CR>", "ab\nab\ncd\nab\nef", 12},
        {"ab\nab\ncd\nab\nef", "?ab?+1<CR>gg/<C-p><CR>", "ab\nab\ncd\nab\nef", 6},
        {"ab\nab\ncd\nab\nef", "?ab?+1<CR>gg/<CR>", "ab\nab\ncd\nab\nef", 6},
        {"ab\nab\ncd\nab\nef", "?ab?+1<CR>:let @/='d'<CR>/<C-p><CR>", "ab\nab\ncd\nab\nef", 3},
        {"ab\nab\ncd\nab\nef", "?ab?+1<CR>:let @/='d'<CR>/<CR>", "ab\nab\ncd\nab\nef", 7},
        {"ab\nab\ncd\nab\nef", "?ab?+1<CR>:s/d/x/e<CR>/<C-p><C-p><CR>", "ab\nab\ncd\nab\nef", 3},
        {"ab\nab\ncd\nab\nef", "?ab?+1<CR>*gg/<C-p><CR>", "ab\nab\ncd\nab\nef", 12},
        {"a/b\nab\na?b\nab\nef", "/a\\/b<CR>gg/<C-p><CR>", "a/b\nab\na?b\nab\nef", 0},
        {"a/b\nab\na?b\nab\nef", "/a\\/b<CR>gg?<C-p><CR>", "a/b\nab\na?b\nab\nef", 0},
        {"a/b\nab\na?b\nab\nef", "?a\\?b<CR>gg/<C-p><CR>", "a/b\nab\na?b\nab\nef", 2},
        {"a/b\nab\na?b\nab\nef", "/ab/;/ef<CR>gg/<C-p><CR>", "a/b\nab\na?b\nab\nef", 14},
        {"a/b\nab\na?b\nab\nef", ":s/ab/x/e<CR>/<C-p>/+1<CR>", "a/b\nab\na?b\nab\nef", 7},
        {"a/b\nab\na?b\nab\nef", ":/ab/<CR>gg/<C-p>/+1<CR>", "a/b\nab\na?b\nab\nef", 7},
        {"a/b\nab\na?b\nab\nef", "/ab/e<CR>/a<C-p><CR>", "a/b\nab\na?b\nab\nef", 12},
        {"a/b\nab\na?b\nab\nef", ":s/a\\/b/&/e<CR>/<C-p><CR>", "a/b\nab\na?b\nab\nef", 0},
        {"a/b\nab\na?b\nab\nef", ":s#a/b#&#e<CR>/<C-p><CR>", "a/b\nab\na?b\nab\nef", 0},
        {"a/b\nab\na?b\nab\nef", ":s#a/b#&#e<CR>j?<C-p><CR>", "a/b\nab\na?b\nab\nef", 0},
        {"a/b\nab\na?b\nab\nef", "/ab<CR>?ab<CR>gg/<C-p><C-p><CR>", "a/b\nab\na?b\nab\nef", 4},
        {"a/b\nab\na?b\nab\nef", "/ef<CR>/ab<CR>?ab<CR>gg/<C-p><C-p><C-p><CR>",
            "a/b\nab\na?b\nab\nef", 14},
        {"a/b\nab\na?b\nab\nef", "/ef<CR>/ab<CR>/ef<CR>gg/<C-p><C-p><CR>", "a/b\nab\na?b\nab\nef",
            4},
        {"a/b\nab\na?b\nab\nef", "/[/]b/e<CR>gg?<C-p><CR>", "a/b\nab\na?b\nab\nef", 9},
        {"a/b\nab\na?b\nab\nef", "/ab/e<CR>gg/a<C-p><C-p><CR>", "a/b\nab\na?b\nab\nef", 5},
        {"a/b\nab\na?b\nab\nef", "/ab/;?a<CR>G?<C-p><CR>", "a/b\nab\na?b\nab\nef", 14},
        {"a/b\nab\na?b\nab\nef", ":%s/ab/x/e<CR>u:<C-p><CR>", "a/b\nx\na?b\nx\nef", 10},
        {"a/b\nab\na?b\nab\nef", "/zz<CR>/<C-p><C-u>ab<CR>", "a/b\nab\na?b\nab\nef", 4},
        {"a/b\nab\na?b\nab\nef", "j*gg?<C-p><CR>", "a/b\nab\na?b\nab\nef", 11},
    };
    vim_world_rows(rows, (uint32_t)(sizeof(rows) / sizeof(rows[0])));
}

/// The sign that a pattern is written between keeps its backslash, so in `:g.a\.b.` it is a dot and
/// not any letter. Only `\?` between two `?` is that letter alone. The answers are of Neovim 0.13.
static void a_sign_with_a_backslash_is_of_the_pattern(void) {
    static const vim_row rows[] = {
        {"a/b\nab\na?b\nab\nef", "/a?b<CR>gg?<C-p><CR>", "a/b\nab\na?b\nab\nef", 7},
        {"a/b\nab\na?b\nb\nef", "?a\\?b<CR>n", "a/b\nab\na?b\nb\nef", 7},
        {"a/b\nab\na?b\nb\nef", "/a\\?b<CR>", "a/b\nab\na?b\nb\nef", 2},
        {"a/b\nab\na?b\nb\nef", ":s?a\\?b?x?e<CR>", "a/b\nab\na?b\nb\nef", 0},
        {"a/b\nab\na?b\nb\nef", ":%s?a\\?b?x?e<CR>", "a/b\nab\nx\nb\nef", 7},
        {"a/b\nab\na?b\nb\nef", ":g?a\\?b?d<CR>", "a/b\nab\nb\nef", 7},
        {"a/b\nab\na?b\nb\nef", ":?a\\?b?d<CR>", "a/b\nab\nb\nef", 7},
        {"a/b\nab\na?b\nb\nef", ":%s?a/b?x\\?y?e<CR>", "x?y\nab\na?b\nb\nef", 0},
        {"a/b\nab\na?b\nb\nef", "?a\\\\\\?b<CR>", "a/b\nab\na?b\nb\nef", 0},
        {"a/b\nab\na?b\nb\nef", "?a[\\?]b<CR>", "a/b\nab\na?b\nb\nef", 7},
        {"a/b\nab\na?b\nb\nef", "?a\\?b?e<CR>", "a/b\nab\na?b\nb\nef", 9},
        {"a/b\nab\na?b\nb\nef", "d?a\\?b<CR>", "a?b\nb\nef", 0},
        {"a/b\nab\na?b\nb\nef", ":%s+a\\+b+x+e<CR>", "a/b\nx\na?b\nb\nef", 4},
        {"a/b\nab\na+b\nb\nef", ":%s+a\\+b+x+e<CR>", "a/b\nx\na+b\nb\nef", 4},
        {"a/b\nab\na?b\nb\nef", ":set ic<CR>?A\\?B<CR>", "a/b\nab\na?b\nb\nef", 7},
        {"a/b\nab\na?b\nb\nef", "?\\va\\?b<CR>", "a/b\nab\na?b\nb\nef", 11},
        {"a/b\nab\na?b\nb\nef", "?ab\\?<CR>", "a/b\nab\na?b\nb\nef", 0},
        {"a/b\nab\na?b\nb\nef", ":%s?a[\\?]b?x?e<CR>", "a/b\nab\nx\nb\nef", 7},
        {"a/b\nab\na?b\nb\nef", ":g?a[\\?]b?d<CR>", "a/b\nab\nb\nef", 7},
        {"a/b\nab\na?b\nb\nef", ":set nomagic<CR>?a\\[?]b<CR>", "a/b\nab\na?b\nb\nef", 7},
        {"a/b\nab\na?b\nb\nef", ":set nomagic<CR>:g?a[\\?]b?d<CR>", "a/b\nab\na?b\nb\nef", 0},
        {"a/b\nab\na?b\nb\nef", "?\\Va\\?b<CR>", "a/b\nab\na?b\nb\nef", 7},
        {"a/b\nab\na?b\nb\nef", "?a[\\?<CR>", "a/b\nab\na?b\nb\nef", 7},
        {"aab\na+b\na?b\na|b", ":g+a\\+b+d<CR>", "a+b\na?b\na|b", 0},
        {"aab\na+b\na?b\na|b", ":g?a\\?b?d<CR>", "aab\na+b\na|b", 8},
        {"aab\na+b\na?b\na/b", ":g/a\\/b/d<CR>", "aab\na+b\na?b", 8},
        {"aab\na=b\nb\na/b", ":g=a\\=b=d<CR>", "", 0},
        {"aab\na=b\nb\na.b", ":g.a\\.b.d<CR>", "aab\na=b\nb", 8},
        {"aab\na=b\nb\na.b", ":%s.a\\.b.x.<CR>", "aab\na=b\nb\nx", 10},
        {"aab\na*b\nb\na.b", ":g*a\\*b*d<CR>", "aab\nb\na.b", 4},
        {"aab\na*b\nb\na.b", ":g?a[?]b?d<CR>", "aab\na*b\nb\na.b", 0},
        {"aab\na(b\nb\na.b", ":g(\\(aa\\)(d<CR>", "a(b\nb\na.b", 0},
        {"aab\na(b\nb\na.b", ":g/a\\/b\\|b$/d<CR>", "", 0},
        {"aab\na(b\nb\na\\\\b", ":g/a\\\\b/d<CR>", "aab\na(b\nb\na\\\\b", 0},
    };
    vim_world_rows(rows, (uint32_t)(sizeof(rows) / sizeof(rows[0])));
}

/// A line that asks for room is typed again when it has it, and it is not the last one until then.
static void the_line_of_now_is_not_the_last_one(void) {
    static const vim_row rows[] = {
        {"one a\nb a", ":s/a/X/<CR>:put :<CR>", "one X\ns/a/X/\nb a", 6},
        {"one a\nb a", ":s/a/X/<CR>:put :|put :<CR>", "one X\ns/a/X/\ns/a/X/\nb a", 13},
        {"one a\nb a", ":s/a/X/<CR>:put :<CR>:put :<CR>", "one X\ns/a/X/\nput :\nb a", 13},
        {"one a\nb a", ":s/a/X/<CR>j:put :<CR>@:", "one X\nb a\ns/a/X/\nput :", 17},
    };
    vim_world_rows(rows, (uint32_t)(sizeof(rows) / sizeof(rows[0])));
}

/// The motion of an operator may be a line that undoes. The operator is a step of its own, which
/// starts where its text starts, and it comes after all the steps of the line.
static void an_operator_goes_after_an_undo(void) {
    static const vim_row rows[] = {
        {"one two\nthree\nfour", "x.Gg~:earlier 2<CR>", "ONE TWO\nTHREE\nfour", 0},
        {"one two\nthree\nfour", "x.Gg~:earlier 2<CR>u", "one two\nthree\nfour", 0},
        {"one two\nthree\nfour", "x.Gg~:undo|undo<CR>u", "one two\nthree\nfour", 0},
        {"one two\nthree\nfour", "x.Gg~:normal! 2g-<CR>u", "one two\nthree\nfour", 0},
        {"one two\nthree\nfour", "x.G>:undo|undo<CR>u", "one two\nthree\nfour", 0},
        {"one two\nthree\nfour", "x.GgU:undo|$<CR>u", "ne two\nthree\nfour", 13},
        {"one two\nthree\nfour", "x.Gd:earlier 9<CR>", "four", 0},
        {"one two\nthree\nfour", "x.G:undo|$<CR>u", "one two\nthree\nfour", 0},
        {"one two\nthree\nfour", "x.uuGg?:redo<CR>", "ar gjb\nguerr\nfour", 0},
    };
    vim_world_rows(rows, (uint32_t)(sizeof(rows) / sizeof(rows[0])));
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(an_escape_that_nobody_types_runs_the_line),
        TEST_CASE(a_let_of_the_search_goes_forward),
        TEST_CASE(a_mapping_may_have_letters_of_control),
        TEST_CASE(the_history_of_a_search_has_its_offset),
        TEST_CASE(a_sign_with_a_backslash_is_of_the_pattern),
        TEST_CASE(the_line_of_now_is_not_the_last_one), TEST_CASE(an_operator_goes_after_an_undo)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}

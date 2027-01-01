// The marks of Vim whose lines go away and come back, against a slow model that knows each line by
// its number.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_vim.h"

#include "test.h"
#include "vim/jumps.h"
#include "vim/operators.h"
#include "vim/structs.h"
#include "vim/visual.h"
#include "vim_world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define KEYS_MAX 64U
#define TEXT_MAX 4096U
#define AREA_RUNS 1500U
#define AREA_ACTS 24U
#define AREA_STEPS AREA_ACTS // Fewer than what the module remembers.

/// Some keys over six lines, from `a1` to `f6`. They end with a letter that is taken away where the
/// mark is, or where the cursor was if there is no mark.
typedef struct marks_row {
    const char *keys;
    const char *after;
    bool is_forgotten; // The message is E20.
} marks_row;

static bool marks_says_e20(vim_world *world) {
    const char says[] = "E20: Mark not set";
    const blk_vim_state state = vim_world_state(world);
    return state.message.text_bytes == sizeof(says) - 1U &&
           memcmp(state.message.text, says, sizeof(says) - 1U) == 0;
}

/// As Neovim 0.13.0 and Vim 9.2 do them.
static const marks_row marks_rows[] = {
    {"jmajdk:'a,'ad<CR>", "a1\nd4\ne5\nf6", true},
    {"jmaVd:1,'ad<CR>", "a1\nc3\nd4\ne5\nf6", true},
    {"jmajjmbkkVjjd:'a,'bs/$/X/<CR>", "a1\ne5\nf6", true},
    {"jmaddGp'ax", "a1\nc3\nd4\ne5\nf6\n2", true},
    {"jjmak:2,3d<CR>:'a,$s/$/!/<CR>", "a1\nd4\ne5\nf6", true},
    {"jma:%d<CR>u'aix<Esc>", "a1\nxb2\nc3\nd4\ne5\nf6", false},
    // Each way to take a line out.
    {"jma:g/b2/d<CR>'ax", "a1\n3\nd4\ne5\nf6", true},
    {"jjma:g/[bc]/d<CR>'ax", "a1\n4\ne5\nf6", true},
    {"Gma:g/f/d<CR>'ax", "a1\nb2\nc3\nd4\n5", true},
    {"jma:v/a1/d<CR>'ax", "1", true},
    {"jma:g/b2/normal dd<CR>'ax", "a1\n3\nd4\ne5\nf6", true},
    {"jmakVjjcq<Esc>'ax", "\nd4\ne5\nf6", true},
    {"jmaggvjjd'ax", "\nd4\ne5\nf6", true},
    {"jmaggvjjcq<Esc>'ax", "3\nd4\ne5\nf6", true},
    {"yyjmaVp'ax", "a1\n1\nc3\nd4\ne5\nf6", true},
    {"jmadip'ax", "", true},
    {"Gmadd'ax", "a1\nb2\nc3\nd4\n5", true},
    {"jix<Esc>dd`^x", "a1\n3\nd4\ne5\nf6", true},
    {"3Gggjjdd''x", "a1\nb2\n4\ne5\nf6", true},
    // In these it goes with its line, or stays in it.
    {"jmaggvjd'ax", "\nc3\nd4\ne5\nf6", false},
    {"jmacc<Esc>'aix<Esc>", "a1\nx\nc3\nd4\ne5\nf6", false},
    {"jma:2m0<CR>'ax", "2\na1\nc3\nd4\ne5\nf6", false},
    {"jmakJ'ax", "1 b2\nc3\nd4\ne5\nf6", false},
    {"jma:%s/\\n//<CR>'ax", "1b2c3d4e5f6", false},
    // The area and the last change are in the line that is left.
    {"jmaVd'<x", "a1\n3\nd4\ne5\nf6", false},
    {"jmaVd'>x", "a1\n3\nd4\ne5\nf6", false},
    {"jmaVd'[x", "a1\n3\nd4\ne5\nf6", false},
    {"jmaVd']x", "a1\n3\nd4\ne5\nf6", false},
    // Undo gives it back, in its column, and redo takes it away again.
    {"jlmaddu`ax", "a1\nb\nc3\nd4\ne5\nf6", false},
    {"jlmaddu<C-r>`ax", "a1\nc\nd4\ne5\nf6", true},
    {"jlmaddu<C-r>u`ax", "a1\nb\nc3\nd4\ne5\nf6", false},
    {"jmakvjdu<C-r>u'ax", "a1\n2\nc3\nd4\ne5\nf6", false},
    {"jma:2,3d<CR>:undo<CR>'ax", "a1\n2\nc3\nd4\ne5\nf6", false},
    {"jjma:g/[bc]/d<CR>u'ax", "a1\nb2\n3\nd4\ne5\nf6", false},
    {"jma:2,3m$<CR>:s/$/x/<CR>uu'ax", "a1\n2\nc3\nd4\ne5\nf6", false},
    {"jjmaggdddddduu'ax", "b2\n3\nd4\ne5\nf6", false},
    {"jjma:2,4s/.*/z/<CR>:2,4sort u<CR>u'ax", "a1\nz\n\nz\ne5\nf6", false},
    // One of a line that an undo takes away.
    {"onew<Esc>mau'ax", "1\nb2\nc3\nd4\ne5\nf6", true},
    {"Onew<Esc>mau'ax", "1\nb2\nc3\nd4\ne5\nf6", true},
    {"onew<Esc>mau<C-r>'ax", "a1\new\nb2\nc3\nd4\ne5\nf6", false},
    // The step joins the line with another one before it takes out the letters of both.
    {":normal! Oab cd<C-v><Esc>0f r<C-v><CR><CR>jmau'ax", "1\nb2\nc3\nd4\ne5\nf6", false},
    {":normal! Oab cd<C-v><Esc>0f r<C-v><CR><CR>mau", "a1\nb2\nc3\nd4\ne5\nf6", false},
    {"j:normal! Oab cd<C-v><Esc>0f r<C-v><CR><CR>jjmau'ax", "a1\nb2\n3\nd4\ne5\nf6", false},
    // Who sets it again keeps it there.
    {"jmaddjmau'ax", "a1\nb2\nc3\n4\ne5\nf6", false},
};

/// A mark is a column of its line, whatever comes or goes before it. As Neovim 0.13.0 does them.
static const marks_row column_rows[] = {
    {"wma0iab<Esc>`aix<Esc>", "abonxe two\none two", false},
    {"wma0x`aix<Esc>", "ne txwo\none two", false},
    {"wma0dw`aix<Esc>", "twxo\none two", false},
    {"wmayiw0P`aix<Esc>", "twooxne two\none two", false},
    {"wma>>`aix<Esc>", "\tonex two\none two", false},
    {"wma0<C-v>jd`aix<Esc>", "ne txwo\nne two", false},
    {"wma:s/one/abcde/<CR>`aix<Esc>", "abcdxe two\none two", false},
    {"wmaccabcdef<Esc>`aix<Esc>", "abcdxef\none two", false},
    {"wma0Diabcdef<Esc>`aix<Esc>", "abcdxef\none two", false},
    // Where its line is cut it stays above.
    {"wma0a<CR><Esc>`aix<Esc>", "xo\nne two\none two", false},
    {"wma:s/ /\\r/<CR>`aix<Esc>", "onxe\ntwo\none two", false},
    // The lines around it take it with them.
    {"wmaOab<Esc>`aix<Esc>", "ab\none xtwo\none two", false},
    {"jwmakdd`aix<Esc>", "one xtwo", false},
    {"jwmakJ`aix<Esc>", "one two one xtwo", false},
    // The other ones: the last insert and the last jump.
    {"wixy<Esc>yiw0Pgiz<Esc>", "xytwoozne xytwo\none two", false},
    {"wixy<Esc>0xgiz<Esc>", "ne xytzwo\none two", false},
    {"wm'0iab<Esc>``ix<Esc>", "abonxe two\none two", false},
    {"wjgg0iab<Esc><C-o>ix<Esc>", "abone two\none xtwo", false},
    // Undo and redo leave the column too.
    {"wma0iab<Esc>u`aix<Esc>", "one xtwo\none two", false},
    {"wma0iab<Esc>u<C-r>`aix<Esc>", "abonxe two\none two", false},
    {"wixy<Esc>0iab<Esc>u`^iz<Esc>", "onze xytwo\none two", false},
    {"wma0Du`aix<Esc>", "one xtwo\none two", false},
};

/// The only line goes away with a mark of any file in it, which is still a column. As Neovim 0.13.0
/// does them (#776).
static const marks_row far_rows[] = {
    {"wmAddiabcdefgh<Esc>`Aix<Esc>", "abcdxefgh", false},
    {"wmAVdiabcdefgh<Esc>`Aix<Esc>", "abcdxefgh", false},
    {"wmA:d<CR>iabcdefgh<Esc>`Aix<Esc>", "abcdxefgh", false},
    {"wmA:g/o/d<CR>iabcdefgh<Esc>`Aix<Esc>", "abcdxefgh", false},
    {"wmA:%d<CR>iabcdefgh<Esc>`Aix<Esc>", "abcdxefgh", false},
    {"wmAdGiabcdefgh<Esc>`Aix<Esc>", "abcdxefgh", false},
    {"wmAccabcdefgh<Esc>`Aix<Esc>", "abcdxefgh", false},
    {"wmAggdGiabcdefgh<Esc>`Aix<Esc>", "abcdxefgh", false},
    {"wmAVcabcdefgh<Esc>`Aix<Esc>", "abcdxefgh", false},
    {"wmAdipiabcdefgh<Esc>`Aix<Esc>", "abcdxefgh", false},
    {"wmA:normal dd<CR>iabcdefgh<Esc>`Aix<Esc>", "abcdxefgh", false},
    {"wmAddu`Aix<Esc>", "one xtwo", false},
    {"wmAddu<C-r>iabcdefgh<Esc>`Aix<Esc>", "abcdxefgh", false},
};

/// `gv` after an undo and a redo, over six lines of `ab cd ef g1`. As Neovim 0.13.0 does them
/// (#799).
static const marks_row area_rows[] = {
    {"jVjjdugvd", "ab cd ef g1\nab cd ef g5\nab cd ef g6", false},
    {"jVjj:d<CR>ugvd", "ab cd ef g1\nab cd ef g5\nab cd ef g6", false},
    {"jVjjdu<C-r>ugvd", "ab cd ef g1\nab cd ef g5\nab cd ef g6", false},
    {"jVjjdu<C-r>gvd", "ab cd ef g1\nab cd ef g6", false},
    {"jVjjc<Esc>ugvd", "ab cd ef g1\nab cd ef g5\nab cd ef g6", false},
    {"yyjVjjpugvd", "ab cd ef g1\nab cd ef g5\nab cd ef g6", false},
    {"yyjVjjpu<C-r>gvd", "ab cd ef g1\nab cd ef g5\nab cd ef g6", false},
    {"jwvjwdugvd", "ab cd ef g1\nab f g3\nab cd ef g4\nab cd ef g5\nab cd ef g6", false},
    {"yyjviwpugvd", "ab cd ef g1\n cd ef g2\nab cd ef g3\nab cd ef g4\nab cd ef g5\nab cd ef g6",
        false},
    {"jw<C-v>jldugvd", "ab cd ef g1\nab  ef g2\nab  ef g3\nab cd ef g4\nab cd ef g5\nab cd ef g6",
        false},
    {"j<C-v>jj$dugvd", "ab cd ef g1\n\n\n\nab cd ef g5\nab cd ef g6", false},
    {"j<C-v>jj$dugvAZ<Esc>",
        "ab cd ef g1\nab cd ef g2Z\nab cd ef g3Z\nab cd ef g4Z\nab cd ef g5\nab cd ef g6", false},
    {"jVjrZugvd", "ab cd ef g1\nab cd ef g4\nab cd ef g5\nab cd ef g6", false},
    {"jVj>ugvd", "ab cd ef g1\nab cd ef g4\nab cd ef g5\nab cd ef g6", false},
    {"jvjUugvd", "ab cd ef g1\nb cd ef g3\nab cd ef g4\nab cd ef g5\nab cd ef g6", false},
    {"jvl<Esc>ddGVk<Esc>ugvd",
        "ab cd ef g1\n cd ef g2\nab cd ef g3\nab cd ef g4\nab cd ef g5\nab cd ef g6", false},
    {"jvl<Esc>ddGVk<Esc>u<C-r>gvd", "ab cd ef g1\nab cd ef g3\nab cd ef g4", false},
    {"jvl<Esc>ddGVk<Esc>u<C-r>ugvd",
        "ab cd ef g1\n cd ef g2\nab cd ef g3\nab cd ef g4\nab cd ef g5\nab cd ef g6", false},
    {"xGVk<Esc>ugvd", "ab cd ef g1\nab cd ef g2\nab cd ef g3\nab cd ef g4", false},
    {"xGVk<Esc>uggvl<Esc><C-r>gvd",
        "cd ef g1\nab cd ef g2\nab cd ef g3\nab cd ef g4\nab cd ef g5\nab cd ef g6", false},
    {"j<C-v>jldGVkxugvd", "ab cd ef g1\n cd ef g2\n cd ef g3\nab cd ef g4", false},
    {"j<C-v>jldGVkxuugvd",
        "ab cd ef g1\n cd ef g2\n cd ef g3\nab cd ef g4\nab cd ef g5\nab cd ef g6", false},
    {"j<C-v>jldGVkxuu<C-r>gvd", "ab cd ef g1\n cd ef g2\n cd ef g3\nab cd ef g4", false},
    {"j<C-v>jldggVjxuu<C-r><C-r>gvd", "ab cd ef g4\nab cd ef g5\nab cd ef g6", false},
    {"j<C-v>jldGVkx2ugvd",
        "ab cd ef g1\n cd ef g2\n cd ef g3\nab cd ef g4\nab cd ef g5\nab cd ef g6", false},
    {"jVjjdu:'<lt>,'>s/a/Z/<CR>",
        "ab cd ef g1\nZb cd ef g2\nZb cd ef g3\nZb cd ef g4\nab cd ef g5\nab cd ef g6", false},
    {"jVjjdu`>rZ", "ab cd ef g1\nab cd ef g2\nab cd ef g3\nab cd ef gZ\nab cd ef g5\nab cd ef g6",
        false},
    {"jVjjdGvh<Esc>:undo<CR>gvd", "ab cd ef g1\nab cd ef g5\nab cd ef g6", false},
    {"jVjdddu:earlier 1<CR>gvd", "ab cd ef g1\nab cd ef g4\nab cd ef g5\nab cd ef g6", false},
};

/// `gv` after lines of the area went away: an end that was in one is in its column still. As Neovim
/// 0.13.0 does them.
static const marks_row gone_rows[] = {
    {"wVdgvrZ", "ZZZZZZZZ\nmn op qr\nst uv wx", false},
    {"jwVdgvrZ", "ab cd ef\nZZZZZZZZ\nst uv wx", false},
    {"jwVdgvAZ<Esc>", "ab cd ef\nmn oZp qr\nst uv wx", false},
    {"jwv<Esc>ddgvrZ", "ab cd ef\nmn Zp qr\nst uv wx", false},
    {"jwvl<Esc>ddgvrZ", "ab cd ef\nmn ZZ qr\nst uv wx", false},
    {"jwvl<Esc>kddgvrZ", "gh ZZ kl\nmn op qr\nst uv wx", false},
    {"jwvl<Esc>jddgvrZ", "ab cd ef\ngh ZZ kl\nst uv wx", false},
    {"jwvl<Esc>k3ddgvrZ", "st ZZ wx", false},
    {"jwvjl<Esc>ddgvrZ", "ab cd ef\ngh ZZZZZ\nZZZZZ wx", false},
    {"jwvjl<Esc>jddgvrZ", "ab cd ef\ngh ZZZZZ\nZZZZZ qr", false},
    {"jwvjl<Esc>2ddgvrZ", "ab cd ef\ngh ZZ kl", false},
    {"jw<C-v>jl<Esc>ddgvrZ", "ab cd ef\ngh ZZ kl\nst ZZ wx", false},
    {"jw<C-v>jl<Esc>jddgvrZ", "ab cd ef\ngh ZZ kl\nmn ZZ qr", false},
    {"jw<C-v>jldgvrZ", "ab cd ef\ngh ZZl\nmn ZZr\nst uv wx", false},
    {"jwVjdgvrZ", "ab cd ef\nZZZZZZZZ", false},
    {"jwvl<Esc>dd`<rZ", "ab cd ef\nmn Zp qr\nst uv wx", false},
    {"jwvl<Esc>dd`>rZ", "ab cd ef\nmn oZ qr\nst uv wx", false},
    {"jwmAdd`ArZ", "ab cd ef\nmn Zp qr\nst uv wx", false},
    {"GwmAdd`ArZ", "ab cd ef\ngh ij kl\nmn Zp qr", false},
    {"jwvjl<Esc>:2d<CR>gvrZ", "ab cd ef\nmn ZZ qr\nst uv wx", false},
    {"jwvjl<Esc>:g/ij/d<CR>gvrZ", "ab cd ef\nmn ZZ qr\nst uv wx", false},
    {"jwvjl<Esc>ddpgvrZ", "ab cd ef\ngh ZZZZZ\nZZZZZ wx\nmn op qr", false},
    {"jwvjl<Esc>:2m$<CR>gvrZ", "ab cd ef\nmn oZZZZ\nZZZZZZZZ\nZZZZj kl", false},
    {"jwvl<Esc>ddugvrZ", "ab cd ef\ngh ZZ kl\nmn op qr\nst uv wx", false},
    {"jwvjl<Esc>jddugvrZ", "ab cd ef\ngh ZZZZZ\nZZZZZ qr\nst uv wx", false},
    {"jwvjl<Esc>jdduddgvrZ", "ab cd ef\ngh ZZZZZ\nZZZZZ qr", false},
};

/// CTRL-O after a deletion that leaves two jumps in one line: only the last one of them is there.
/// As Neovim 0.13.0 does them after `:clearjumps`, since it makes a jump when it opens a file.
static const marks_row line_rows[] = {
    {"/$<CR>gg0dwAxyz<Esc>j<C-o><C-o>rZ", "bbxyZ\ncc dd\nee ff\ngg hh\nii jj\nkk ll", false},
    {"/$<CR>gg0dwj<C-o><C-o>rZ", "bZ\ncc dd\nee ff\ngg hh\nii jj\nkk ll", false},
    {"/$<CR>gg0dwAxyz<Esc>j<C-o><C-o><C-i>rZ", "bbxyz\ncc dZ\nee ff\ngg hh\nii jj\nkk ll", false},
    {"/$<CR>j``gg:1d<CR>G<C-o><C-o>rZ", "Zc dd\nee ff\ngg hh\nii jj\nkk ll", false},
    {"jm`jm`gg:2d<CR>G<C-o><C-o>rZ", "Za bb\nee ff\ngg hh\nii jj\nkk ll", false},
    {"jm`jm`jm`gg:3d<CR>jj<C-o><C-o>rZ", "aa bb\ncc dd\nZg hh\nii jj\nkk ll", false},
    {"jm`jm`jm`gg:3d<CR>jj<C-o><C-o><C-i>rZ", "Za bb\ncc dd\ngg hh\nii jj\nkk ll", false},
    {"jm`jm`jm`gg:2,3d<CR>G<C-o><C-o>rZ", "Za bb\ngg hh\nii jj\nkk ll", false},
    {"jm`jm`jm`<C-o><C-o>:1,2d<CR><C-i>rZ", "Ze ff\ngg hh\nii jj\nkk ll", false},
    {"jm`jm`jm`<C-o>:2,3d<CR><C-i>rZ", "aa bb\nZg hh\nii jj\nkk ll", false},
    {"jm`jm`jm`<C-o>:2,3d<CR><C-o>rZ", "aa bb\nZg hh\nii jj\nkk ll", false},
    {"jm`jm`jm`ggjJ<C-o><C-o>rZ", "aa bb\ncc dd ee ff\nZg hh\nii jj\nkk ll", false},
    {"jm`jm`jm`ggjJ<C-o><C-o><C-o>rZ", "aa bb\ncc dd ee ff\nZg hh\nii jj\nkk ll", false},
    {"jm`jm`jm`gg:2,3j<CR>G<C-o><C-o><C-i>rZ", "aa bb\nZc dd ee ff\ngg hh\nii jj\nkk ll", false},
    {"jm`jm`jm`gg:2,4j<CR>G3<C-o>rZ", "aa bb\ncc dd ee ff gg hh\nii jj\nZk ll", false},
    {"jlm`jm`kh2<C-o>rZ", "aa bb\ncZ dd\nee ff\ngg hh\nii jj\nkk ll", false},
    {"jlm`jm`kh2<C-o><C-i>rZ", "aa bb\nZc dd\nee ff\ngg hh\nii jj\nkk ll", false},
    {"jlm`jm`kh2<C-o>j<C-o>rZ", "aa bb\ncc dd\neZ ff\ngg hh\nii jj\nkk ll", false},
    {"jm`jm`jm`:1,2j<CR>3<C-o>rZ", "aa bb Zc dd\nee ff\ngg hh\nii jj\nkk ll", false},
    {"jm`jjm`j:3d<CR>3<C-o>rZ", "aa bb\nZc dd\ngg hh\nii jj\nkk ll", false},
};

static uint32_t marks_check(const char *text, const marks_row *row) {
    static char after[TEXT_MAX];
    vim_world world;
    vim_world_open(&world, vim_piece(text), 0, (vim_world_size){0});
    (void)vim_world_keys(&world, row->keys);
    (void)vim_world_text(&world, after, sizeof(after));
    const bool is_wrong = strcmp(after, row->after) != 0 ||
                          marks_says_e20(&world) != row->is_forgotten;
    if (is_wrong) {
        (void)fprintf(stderr, "%s gives [%s], and not [%s]\n", row->keys, after, row->after);
    }
    vim_world_close(&world);
    return is_wrong ? 1U : 0U;
}

static void a_mark_goes_away_with_its_line(void) {
    uint32_t wrong = 0;
    // What comes after a mark that is not set is done where the cursor is.
    for (size_t index = 0; index < sizeof(marks_rows) / sizeof(marks_rows[0]); index += 1) {
        wrong += marks_check("a1\nb2\nc3\nd4\ne5\nf6", &marks_rows[index]);
    }
    TEST_CHECK(wrong == 0);
}

static void a_mark_keeps_its_column(void) {
    uint32_t wrong = 0;
    for (size_t index = 0; index < sizeof(column_rows) / sizeof(column_rows[0]); index += 1) {
        wrong += marks_check("one two\none two", &column_rows[index]);
    }
    TEST_CHECK(wrong == 0);
}

static void a_mark_of_a_file_keeps_its_column(void) {
    uint32_t wrong = 0;
    for (size_t index = 0; index < sizeof(far_rows) / sizeof(far_rows[0]); index += 1) {
        wrong += marks_check("one two", &far_rows[index]);
    }
    TEST_CHECK(wrong == 0);
}

static void the_area_keeps_its_columns(void) {
    uint32_t wrong = 0;
    for (size_t index = 0; index < sizeof(gone_rows) / sizeof(gone_rows[0]); index += 1) {
        wrong += marks_check("ab cd ef\ngh ij kl\nmn op qr\nst uv wx", &gone_rows[index]);
    }
    TEST_CHECK(wrong == 0);
}

static void a_line_has_one_jump(void) {
    uint32_t wrong = 0;
    for (size_t index = 0; index < sizeof(line_rows) / sizeof(line_rows[0]); index += 1) {
        wrong += marks_check("aa bb\ncc dd\nee ff\ngg hh\nii jj\nkk ll", &line_rows[index]);
    }
    TEST_CHECK(wrong == 0);
}

static void an_undo_gives_the_area_back(void) {
    uint32_t wrong = 0;
    for (size_t index = 0; index < sizeof(area_rows) / sizeof(area_rows[0]); index += 1) {
        wrong += marks_check(
            "ab cd ef g1\nab cd ef g2\nab cd ef g3\nab cd ef g4\nab cd ef g5\nab cd ef g6",
            &area_rows[index]);
    }
    TEST_CHECK(wrong == 0);
}

// The model --------------------------------------------------------------------------------------

#define LINES_MAX 256U
#define LETTERS 3U
#define STEPS_MAX 30U // The ones that the engine keeps are a few more.
#define RUNS 600U

#define BLANKS_SHIFT 24U // The number of a text is below, and its first blanks are above.
#define BLANKS_MAX 5U

/// A line has a number that no other one had, and its text is another number.
typedef struct model_line {
    uint32_t id;
    uint32_t text;
} model_line;

typedef struct model_mark {
    uint32_t id; // Zero if it is not set.
    uint32_t column;
    uint32_t stamp;
} model_mark;

typedef struct model_state {
    model_line lines[LINES_MAX];
    uint32_t count;
    model_mark marks[LETTERS];
} model_state;

typedef struct model {
    model_state states[STEPS_MAX + 1U];
    uint32_t now;
    uint32_t last; // The newest one that a redo can give.
    uint32_t next; // For numbers.
    uint32_t taken[LINES_MAX];
    uint32_t taken_count;
    uint32_t first; // The line of `''` in a window that never jumps, or zero. Undo gives none back.
} model;

static model_state *model_now(model *self) {
    return &self->states[self->now];
}

/// The state after a new step of undo, which starts as the one before.
static model_state *model_step(model *self) {
    TEST_CHECK(self->now < STEPS_MAX);
    self->states[self->now + 1U] = self->states[self->now];
    self->now += 1;
    self->last = self->now;
    return model_now(self);
}

static uint32_t model_blanks(uint32_t text) {
    return text >> BLANKS_SHIFT;
}

static uint32_t model_size(uint32_t text) {
    const uint32_t number = text & ((1U << BLANKS_SHIFT) - 1U);
    char digits[16];
    return model_blanks(text) + 1U + (uint32_t)snprintf(digits, sizeof(digits), "%u", number);
}

static bool model_has(const model_state *state, uint32_t id) {
    for (uint32_t row = 0; row < state->count; row += 1) {
        if (state->lines[row].id == id) return true;
    }
    return false;
}

static void model_take(model *self, model_state *state, uint32_t row, uint32_t count) {
    TEST_CHECK(row + count <= state->count);
    self->taken_count = count;
    for (uint32_t index = 0; index < count; index += 1) {
        self->taken[index] = state->lines[row + index].text;
        if (self->first == state->lines[row + index].id) self->first = 0;
        for (uint32_t mark = 0; mark < LETTERS; mark += 1) {
            if (state->marks[mark].id == state->lines[row + index].id) state->marks[mark].id = 0;
        }
    }
    (void)memmove(&state->lines[row], &state->lines[row + count],
        (state->count - row - count) * sizeof(model_line));
    state->count -= count;
}

static void model_put(
    model *self, model_state *state, uint32_t row, const uint32_t *texts, uint32_t count) {
    TEST_CHECK(state->count + count <= LINES_MAX);
    (void)memmove(
        &state->lines[row + count], &state->lines[row], (state->count - row) * sizeof(model_line));
    for (uint32_t index = 0; index < count; index += 1) {
        self->next += 1;
        state->lines[row + index] = (model_line){.id = self->next, .text = texts[index]};
    }
    state->count += count;
}

/// Undo or redo: the text is the one of that state. A mark that nobody set again is as it was
/// there, and another one stays if its line does.
static void model_go(model *self, uint32_t to) {
    const model_state before = *model_now(self);
    self->now = to;
    model_state *state = model_now(self);
    for (uint32_t index = 0; index < LETTERS; index += 1) {
        const model_mark *mark = &before.marks[index];
        const bool is_same = mark->stamp == state->marks[index].stamp;
        if (!is_same && model_has(state, mark->id)) state->marks[index] = *mark;
        state->marks[index].stamp = mark->stamp;
    }
    if (!model_has(state, self->first)) self->first = 0;
}

// Both of them -----------------------------------------------------------------------------------

static void both_check(vim_world *world, model *self, const char *keys) {
    static char text[TEXT_MAX];
    static char want[TEXT_MAX];
    const model_state *state = model_now(self);
    const bk_vim_window *window = &world->vim->windows[world->window - 1U];
    const bk_vim_window *still = &world->vim->windows[world->other_window - 1U];
    uint32_t places[LETTERS];
    for (uint32_t index = 0; index < LETTERS; index += 1) places[index] = BK_VIM_NOWHERE;
    uint32_t first = BK_VIM_NOWHERE;
    want[0] = 0;
    for (uint32_t row = 0; row < state->count; row += 1) {
        char line[32];
        const uint32_t number = state->lines[row].text;
        (void)snprintf(line, sizeof(line), "%s%*sL%u", row == 0 ? "" : "\n",
            (int)model_blanks(number), "", number & ((1U << BLANKS_SHIFT) - 1U));
        for (uint32_t index = 0; index < LETTERS; index += 1) {
            if (state->marks[index].id != state->lines[row].id) continue;
            const uint32_t column = state->marks[index].column;
            const uint32_t size = model_size(number); // It may have been longer.
            places[index] = (uint32_t)strlen(want) + (row == 0 ? 0U : 1U) +
                            (column < size ? column : size);
        }
        if (state->lines[row].id == self->first) {
            first = (uint32_t)strlen(want) + (row == 0 ? 0U : 1U);
        }
        test_text_add(want, sizeof(want), line);
    }
    (void)vim_world_text(world, text, sizeof(text));
    bool is_right = strcmp(text, want) == 0;
    for (uint32_t index = 0; index < LETTERS; index += 1) {
        const uint32_t place = bk_vim_letter_mark(window, 'a' + index);
        if (place == places[index]) continue;
        (void)fprintf(
            stderr, "'%c is at %u and not at %u\n", (char)('a' + index), place, places[index]);
        is_right = false;
    }
    if (bk_vim_letter_mark(still, '\'') != first) {
        (void)fprintf(
            stderr, "'' is at %u and not at %u\n", bk_vim_letter_mark(still, '\''), first);
        is_right = false;
    }
    if (!is_right) (void)fprintf(stderr, "after %s\n[%s]\n[%s]\n", keys, text, want);
    TEST_CHECK(is_right);
}

/// Lines go out: with an operator, in Visual mode, with `:d`, or line by line with `:g`.
static void both_delete(model *self, char *keys, uint32_t row, uint32_t number) {
    static const char *const ways[][3] = {
        {"", "Gd", "j"}, {"", "GV", "jd"}, {":", ";+", "d<CR>"}, {":", ";+", "g/L/d<CR>"}};
    model_state *state = model_step(self);
    const uint32_t most = state->count - 1U - row < 3U ? state->count - 1U - row : 3U;
    const uint32_t more = most > 0 ? number % (most + 1U) : 0;
    if (more + 1U == state->count) { // One line has to stay.
        self->now -= 1U;
        self->last = self->now;
        (void)snprintf(keys, KEYS_MAX, "<Esc>");
        return;
    }
    if (more == 0) {
        (void)snprintf(keys, KEYS_MAX, "%uGdd", row + 1U);
    } else {
        const char *const *way = ways[number / 8U % 4U];
        (void)snprintf(keys, KEYS_MAX, "%s%u%s%u%s", way[0], row + 1U, way[1], more, way[2]);
    }
    model_take(self, state, row, more + 1U);
    // Each line of a `:g` was another delete, so the register has the last one.
    if (more > 0 && number / 8U % 4U == 3U) {
        self->taken[0] = self->taken[more];
        self->taken_count = 1;
    }
}

static void both_put(model *self, char *keys, uint32_t row, uint32_t number) {
    model_state *state = model_step(self);
    const bool is_after = number % 2U == 0;
    const uint32_t text = self->next + 1U;
    if (number % 4U < 2U && self->taken_count > 0) {
        (void)snprintf(keys, KEYS_MAX, "%uG%s", row + 1U, is_after ? "p" : "P");
        model_put(self, state, row + (is_after ? 1U : 0U), self->taken, self->taken_count);
        return;
    }
    (void)snprintf(keys, KEYS_MAX, "%uG%sL%u<Esc>", row + 1U, is_after ? "o" : "O", text);
    model_put(self, state, row + (is_after ? 1U : 0U), &text, 1);
}

/// `:m`, or a delete and a put that are one step of undo.
static void both_move(model *self, char *keys, uint32_t row, uint32_t number) {
    model_state *state = model_step(self);
    const uint32_t to = number / 2U % state->count; // In the lines without that one.
    const model_line line = state->lines[row];
    if (number % 2U == 0 || state->count < 3U) {
        if (to != row) (void)snprintf(keys, KEYS_MAX, ":%um%u<CR>", row + 1U, to + (to > row));
        if (to == row) (void)snprintf(keys, KEYS_MAX, "%uG", row + 1U);
        const uint32_t taken = self->taken_count;
        const uint32_t first = self->taken[0];
        model_mark marks[LETTERS];
        (void)memcpy(marks, state->marks, sizeof(marks));
        const uint32_t first_line = self->first;
        model_take(self, state, row, 1);
        model_put(self, state, to, &line.text, 1);
        state->lines[to].id = line.id;
        (void)memcpy(state->marks, marks, sizeof(marks));
        self->first = first_line;
        self->taken_count = taken;
        self->taken[0] = first;
        if (to != row) return;
        self->now -= 1U; // A step that changes nothing is not one.
        self->last = self->now;
        return;
    }
    (void)snprintf(keys, KEYS_MAX, ":%unormal ddggp<CR>", row + 1U);
    model_take(self, state, row, 1);
    model_put(self, state, 1, self->taken, 1);
}

static void both_mark(model *self, char *keys, uint32_t row, uint32_t number, uint32_t stamp) {
    model_state *state = model_now(self);
    const uint32_t mark = number % LETTERS;
    const uint32_t column = number / LETTERS % model_size(state->lines[row].text);
    (void)snprintf(keys, KEYS_MAX, "%uG%u|m%c", row + 1U, column + 1U, (char)('a' + mark));
    state->marks[mark] = (model_mark){.id = state->lines[row].id, .column = column, .stamp = stamp};
}

/// Blanks come or go at the start of a line, and its marks stay in their columns.
static void both_blanks(model *self, char *keys, uint32_t row, uint32_t number) {
    model_state *state = model_step(self);
    const uint32_t blanks = model_blanks(state->lines[row].text);
    if (blanks > 0 && number % 2U == 0) {
        const uint32_t gone = 1U + (number / 2U % blanks);
        (void)snprintf(keys, KEYS_MAX, ":%us/^ \\{%u}//<CR>", row + 1U, gone);
        state->lines[row].text -= gone << BLANKS_SHIFT;
    } else if (blanks < BLANKS_MAX) {
        (void)snprintf(keys, KEYS_MAX, "%uG0i <Esc>", row + 1U);
        state->lines[row].text += 1U << BLANKS_SHIFT;
    } else {
        (void)snprintf(keys, KEYS_MAX, "%uG0x", row + 1U);
        state->lines[row].text -= 1U << BLANKS_SHIFT;
        self->taken_count = 0; // The register has a blank, and not a line.
    }
}

static void both_key(model *self, char *keys, test_random *random) {
    const uint32_t what = test_random_next(random) % 20U;
    const uint32_t number = test_random_next(random) >> 4U;
    const uint32_t row = (test_random_next(random) >> 4U) % model_now(self)->count;
    if (what < 4U) {
        both_mark(self, keys, row, number, test_random_next(random) | 1U);
    } else if (what < 7U && self->now > 0) {
        (void)snprintf(keys, KEYS_MAX, "u");
        model_go(self, self->now - 1U);
    } else if (what < 9U && self->now < self->last) {
        (void)snprintf(keys, KEYS_MAX, "<C-r>");
        model_go(self, self->now + 1U);
    } else if (self->now == STEPS_MAX) {
        (void)snprintf(keys, KEYS_MAX, "<Esc>");
    } else if (what < 12U) {
        both_delete(self, keys, row, number);
    } else if (what < 14U) {
        both_put(self, keys, row, number);
    } else if (what < 16U) {
        both_move(self, keys, row, number);
    } else {
        both_blanks(self, keys, row, number);
    }
}

static void each_mark_is_as_in_a_list_of_lines(void) {
    static model self;
    const test_part part = test_part_asked();
    test_random random = {.state = 434U + part.at};
    for (uint32_t run = 0; run < RUNS / part.count; run += 1) {
        self = (model){.next = 6, .first = 1};
        self.states[0].count = 6;
        for (uint32_t row = 0; row < 6U; row += 1) {
            self.states[0].lines[row] = (model_line){.id = row + 1U, .text = row + 1U};
        }
        vim_world world;
        vim_world_open(&world, vim_piece("L1\nL2\nL3\nL4\nL5\nL6"), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, ":set noautoindent<CR>") == BLK_OK);
        vim_world_split(&world);
        static char all[TEXT_MAX]; // The keys of this run.
        all[0] = 0;
        for (uint32_t step = 0; step < 60U; step += 1) {
            char keys[KEYS_MAX] = "";
            both_key(&self, keys, &random);
            test_text_add(all, sizeof(all), keys);
            test_text_add(all, sizeof(all), " ");
            TEST_CHECK(vim_world_keys(&world, keys) == BLK_OK);
            both_check(&world, &self, all);
        }
        vim_world_close(&world);
    }
}

/// Where the area was before each step that is done, and after each one that is undone.
typedef struct area_steps {
    bk_vim_visual kept[AREA_STEPS];
    uint32_t done;
    uint32_t count;
} area_steps;

static bk_vim_visual area_now(const vim_world *world) {
    bk_vim_visual now = {.mode = BK_VIM_NORMAL};
    now.is_set = bk_vim_visual_last(&world->vim->windows[world->window - 1U], &now);
    return now;
}

static uint32_t area_content(const vim_world *world) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(world->document, &info) == BLK_OK);
    return info.content;
}

/// The column that `j` wants is of the area too: with `$`, a block takes each line up to its end.
static bool area_same(const bk_vim_visual *one, const bk_vim_visual *other) {
    if (!one->is_set || !other->is_set) return one->is_set == other->is_set;
    return one->mode == other->mode && one->start == other->start && one->end == other->end &&
           one->want == other->want;
}

/// A command over an area that is selected for it, or one with no area. It is a step or nothing.
/// `D` is not here: over a block it takes the area to the end of its lines first.
static void area_change(vim_world *world, area_steps *steps, test_random *random, char *all) {
    static const char *const starts[] = {"gg", "G", "j", "k", "w", "b", "0", "$"};
    static const char *const kinds[] = {"v", "V", "<C-v>"};
    static const char *const ends[] = {"", "j", "jj", "k", "w", "e", "$", "j$", "G", "iw"};
    static const char *const does[] = {"d", "x", "c<Esc>", "cZ<Esc>", "p", "P", "J", "U", "~", ">",
        "rZ", "y", "<Esc>", ":d<CR>", ":t.<CR>", ":s/o/ZZ/e<CR>", ":m0<CR>", "gJ"};
    static const char *const alone[] = {
        "dd", "x", "o-<Esc>", "I-<Esc>", "yyp", ":1d<CR>", ":$t0<CR>", "J", "cwab c<Esc>"};
    char keys[KEYS_MAX] = "";
    const uint32_t before = area_content(world);
    const bool has_area = test_random_next(random) % 3U != 0;
    test_text_add(keys, sizeof(keys), starts[test_random_next(random) % 8U]);
    if (has_area) {
        test_text_add(keys, sizeof(keys), kinds[test_random_next(random) % 3U]);
        test_text_add(keys, sizeof(keys), ends[test_random_next(random) % 10U]);
        test_text_add(all, TEXT_MAX, keys);
        TEST_CHECK(vim_world_keys(world, keys) == BLK_OK);
        keys[0] = 0;
    }
    // What the next key finds: the area that is open, as `gv` would know it after an Escape.
    bk_vim_window *window = &world->vim->windows[world->window - 1U];
    bk_vim_visual area = area_now(world);
    if (has_area) {
        area = (bk_vim_visual){.is_set = true,
            .mode = window->mode,
            .start = window->anchor,
            .end = window->cursor,
            .want = bk_vim_want(window)};
    }
    test_text_add(keys, sizeof(keys),
        has_area ? does[test_random_next(random) % 18U] : alone[test_random_next(random) % 9U]);
    test_text_add(all, TEXT_MAX, keys);
    test_text_add(all, TEXT_MAX, " ");
    (void)vim_world_keys(world, keys);
    if (area_content(world) == before) return;
    steps->kept[steps->done] = area;
    steps->done += 1;
    steps->count = steps->done;
}

/// The area changes places with the one of the step. If the step had none, it stays where the text
/// leaves it.
static void area_undo(vim_world *world, area_steps *steps, bool is_redo, char *all) {
    if (is_redo ? steps->done == steps->count : steps->done == 0) return;
    bk_vim_visual *kept = &steps->kept[is_redo ? steps->done : steps->done - 1U];
    const bk_vim_visual before = area_now(world);
    test_text_add(all, TEXT_MAX, is_redo ? "<C-r> " : "u ");
    TEST_CHECK(vim_world_keys(world, is_redo ? "<C-r>" : "u") == BLK_OK);
    steps->done = is_redo ? steps->done + 1U : steps->done - 1U;
    if (!kept->is_set) return;
    const bk_vim_visual now = area_now(world);
    if (!area_same(&now, kept)) {
        (void)fprintf(stderr, "%s: mode %d from %u to %u, and not mode %d from %u to %u\n", all,
            (int)now.mode, now.start, now.end, (int)kept->mode, kept->start, kept->end);
    }
    TEST_CHECK(area_same(&now, kept));
    *kept = before;
}

/// Whatever the command, and with any room: each step of undo has the area of its other side, and
/// not where its letters went (#799).
static void each_step_gives_its_area_back(void) {
    const blk_piece text = vim_piece("one two (a b)\n\tfoo bar\n\nx\n  two one two\nend of it "
                                     "all\n\xC3\xB1o \xE6\x97\xA5 o\nlast o");
    const test_part part = test_part_asked();
    test_random random = {.state = 799U + part.at};
    for (uint32_t run = 0; run < AREA_RUNS / part.count; run += 1) {
        static char all[TEXT_MAX]; // The keys of this run.
        area_steps steps = {.done = 0};
        vim_world world;
        const uint32_t more = test_random_next(&random) % 600U;
        const bool is_little = test_random_next(&random) % 2U == 0;
        all[0] = 0;
        vim_world_open(&world, text, 0,
            (vim_world_size){.document_bytes = is_little ? (uint32_t)text.text_bytes + more : 0U});
        world.gives_room = true;
        for (uint32_t step = 0; step < AREA_ACTS; step += 1) {
            const uint32_t what = test_random_next(&random) % 5U;
            if (what < 2U) area_change(&world, &steps, &random, all);
            if (what >= 2U) area_undo(&world, &steps, what == 4U, all);
        }
        vim_world_close(&world);
    }
}

/// The marks of a step that is too old to be known are as the text leaves them.
static void an_old_step_leaves_the_marks(void) {
    vim_world world;
    vim_world_open(&world, vim_piece("a1\nb2\nc3\nd4"), 0, (vim_world_size){0});
    TEST_CHECK(vim_world_keys(&world, "jmajmbkdd") == BLK_OK);
    for (uint32_t step = 0; step < BK_VIM_UNDO_MARKS; step += 1) {
        TEST_CHECK(vim_world_keys(&world, "Gix<Esc>") == BLK_OK);
    }
    TEST_CHECK(vim_world_keys(&world, "33u") == BLK_OK);
    (void)vim_world_keys(&world, "'a");
    TEST_CHECK(marks_says_e20(&world));
    TEST_CHECK(vim_world_keys(&world, "'bx") == BLK_OK);
    vim_world_check(&world, "a1\nb2\n3\nd4", vim_world_state(&world).cursor);
    vim_world_close(&world);
}

// `:k` and `:mark` put it in the first letter that is no blank.
static void a_mark_of_a_line_is_in_its_first_letter(void) {
    static const vim_row rows[] = {
        {"x\n  bar", ":2ka<CR>`ax", "x\n  ar", 4},
        {"x\n  bar", "2G$:mark a<CR>gg`ax", "x\n  ar", 4},
        {"x\n   \n", ":2ka<CR>`ax", "x\n  \n", 3},
        {"x\n\n\ty", ":2ka<CR>`aix<Esc>", "x\nx\n\ty", 2},
        {"x\n  bar\n\tbaz", ":g/ba/k e<CR>gg`ex", "x\n  bar\n\taz", 9},
        {"x\n  bar\n\tbaz", ":2,3ma a<CR>gg`ax", "x\n  bar\n\taz", 9},
        {"x\n  bar baz", ":2ka<CR>G$d`a", "x\n  z", 4},
    };
    vim_world_rows(rows, (uint32_t)(sizeof(rows) / sizeof(rows[0])));
}

/// Until the first jump, `''` is the first line. A mark as the others, that goes with it.
static void the_place_before_is_the_first_line(void) {
#define THREE "foo bar\nbaz qux\nend of it"
    static const struct {
        vim_row row;
        bool is_forgotten;
    } rows[] = {
        {{THREE, ":nnoremap <lt>silent> cn *``cgn<CR>cnNEW dd<Esc>",
             "NEW dd bar\nbaz qux\nend of it", 5},
            false},
        {{THREE, "jw/\\<lt><C-r><C-w>\\>\\C<CR>``cgnZ<Esc>", "foo bar\nbaz Z\nend of it", 12},
            false},
        {{THREE, "jw``x", "oo bar\nbaz qux\nend of it", 0}, false},
        {{THREE, "jwd``", "qux\nend of it", 0}, false},
        {{THREE, "j:'',.d<CR>", "end of it", 0}, false},
        {{THREE, "jw````x", "foo bar\nbaz ux\nend of it", 12}, false},
        {{THREE, "jwi<C-o>``Z<Esc>", "Zfoo bar\nbaz qux\nend of it", 0}, false},
        {{"  foo\nbaz", "jl''x", "  oo\nbaz", 2}, false},
        {{"", "``ix<Esc>", "x", 0}, false},
        {{THREE, "ggOnew<Esc>jj``x", "new\noo bar\nbaz qux\nend of it", 4}, false},
        {{THREE, "j:1m$<CR>``x", "baz qux\nend of it\noo bar", 18}, false},
        // Its line went away.
        {{THREE, "ddj``x", "baz qux\nnd of it", 8}, true},
        {{THREE, "ddPj``x", "foo bar\naz qux\nend of it", 8}, true},
        // There was no place before, so a search that comes back leaves the one that it had.
        {{THREE, "ddw*``x", "baz ux\nend of it", 4}, false},
        {{THREE, "ddw*G``x", "baz ux\nend of it", 4}, false},
    };
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        const vim_row *row = &rows[index].row;
        vim_world world;
        vim_world_open(&world, vim_piece(row->text), 0, (vim_world_size){0});
        TEST_CHECK(vim_world_keys(&world, row->keys) == BLK_OK);
        vim_world_check(&world, row->after, row->cursor);
        if (marks_says_e20(&world) != rows[index].is_forgotten) {
            (void)fprintf(stderr, "E20 after %s\n", row->keys);
            TEST_CHECK(false);
        }
        vim_world_close(&world);
    }
}

/// A mark after the last letter of its line, as after `$max`, is on that letter for an operator,
/// which leaves it out. The answers are of Neovim 0.13.
static void a_mark_after_the_end_leaves_the_last_letter(void) {
    static const vim_row rows[] = {
        {"abc", "$max0d`a", "b", 0},
        {"abc", "$max0y`a", "ab", 0},
        {"abc", "$maX$x0y`a", "a", 0},
        {"abc", "$maxx0y`a", "a", 0},
        {"abc", "$mAx0d`A", "b", 0},
        {"abc", "$maxv`ay", "ab", 1},
        {"abc", "$max0v`ay", "ab", 0},
        {"abc", "$max0v`ad", "", 0},
        {"abc", "$max0c`aX<Esc>", "Xb", 0},
        {"abc", "$max0gU`a", "Ab", 0},
        {"abc", "$max0dv`a", "", 0},
        {"abc", "$max0dV`a", "", 0},
        {"abc", "$max0d<C-v>`a", "", 0},
        {"abc", "$maxd`a", "ab", 1},
        {"abc\ndef", "$maxjd`a", "aef", 1},
        {"abc\ndef", "j$maxkd`a", "ae", 1},
        {"abc\ndef", "j$maxk$d`a", "abe", 2},
        {"abc\ndef", "j$maccx<Esc>kd`a", "x", 0},
        {"abc\ndef", "j$macc<Esc>kd`a", "", 0},
        {"abc\ndef", "j$macc<Esc>d`a", "abc\n", 4},
        {"abc\n\ndef", "jjlma0Dkkd`a", "", 0},
        {"abc", "Axy<Esc>0d`^", "y", 0},
        {"abc", "Axy<Esc>0y`^", "abcxy", 0},
        {"abc", "Axy<Esc>0d`]", "y", 0},
        {"abc", "Axy<Esc>0v`^d", "", 0},
        {"abc\ndef", "V<Esc>d`>", "c\ndef", 0},
        {"abc\ndef", "V<Esc>0y`>", "abc\ndef", 0},
        {"abc\ndef", "V<Esc>0c`>X<Esc>", "Xc\ndef", 0},
        {"abc\ndef", "v$<Esc>0d`>", "c\ndef", 0},
        {"abc\ndef", "v$<Esc>jd`>", "abf", 2},
        {"abc\ndef", "yy0d`]", "c\ndef", 0},
        {"abc\ndef", "yyjd`]", "ab\ndef", 1},
        {"ab\\u00e9\ndef", "$max0d`a", "e\ndef", 0},
        {"\\u65e5\\u672c\\u8a9e\ndef", "$max0d`a", "9\ndef", 0},
        {"abc", "$max0d`a.", "b", 0},
        {"abc", "$max0:normal d`a<CR>", "b", 0},
        {"abc", "$max0>`a", "\tab", 0},
        {"abc", "$max0g~`a", "Ab", 0},
        {"abc", "$max0`a", "ab", 1},
        {"abc", "$max0d'a", "", 0},
    };
    vim_world_rows(rows, (uint32_t)(sizeof(rows) / sizeof(rows[0])));
}

/// Undo and redo are jumps, one for each step, and with nothing to undo they are none. When the
/// step takes the line of `''` away, that is the one before, and a place of the list of jumps stays
/// in its row and column. The answers are of Neovim 0.13.
static void an_undo_is_a_jump(void) {
#define LINES "aa\nba\ncc\ndd"
#define LONGER "nxab\nendef\nabcde"
    static const vim_row rows[] = {
        {LINES, "jm`jxkku``rZ", "Za\nba\ncc\ndd", 0},
        {LINES, "jm`jxkkuG<C-r>``rZ", "aa\nba\nc\nZd", 8},
        {LINES, "jm`jxkk:undo<CR>``rZ", "Za\nba\ncc\ndd", 0},
        {LINES, "jm`jxkkg-``rZ", "Za\nba\ncc\ndd", 0},
        {LINES, "jm`jxkk:earlier 1<CR>``rZ", "Za\nba\ncc\ndd", 0},
        {LINES, "jm`jxkk:normal u<CR>``rZ", "Za\nba\ncc\ndd", 0},
        {LINES, "jxjxjxgg3u``rZ", "aa\nba\nZc\ndd", 6},
        {LINES, "jxjxjxgg3u<C-o><C-o>rZ", "aa\nba\ncc\nZd", 9},
        {LINES, "jm`Gxggu<C-o>rZ", "Za\nba\ncc\ndd", 0},
        {LINES, "jm`Gu``rZ", "aa\nZa\ncc\ndd", 3},
        {LINES, "jm`GxkU``rZ", "aa\nZa\ncc\ndd", 3},
        {LINES, "jm`Gxu``rZ", "aa\nZa\ncc\ndd", 3},
        {LINES, "jm`Gxgg:g/b/normal u<CR>``rZ", "Za\nba\ncc\ndd", 0},
        {LONGER, "jm`gyyplluj``rZ", "nxab\nZndef\nabcde", 5},
        {LONGER, "jm`gyyplluj<C-o>rZ", "nxab\nZndef\nabcde", 5},
        {LONGER, "yypllujj``rZ", "Zxab\nendef\nabcde", 0},
        {LONGER, "yypllujj<C-o>rZ", "nxab\nenZef\nabcde", 7},
        {LONGER, "jobcdefg<Esc>02luk``rZ", "Zxab\nendef\nabcde", 0},
        {LONGER, "jobcdefg<Esc>02luk<C-o>rZ", "nxab\nendef\nabZde", 13},
        {LONGER, "jddull<C-r>k<C-o>rZ", "nxab\nabZde", 7},
        {LONGER, "jjddull<C-r>k``rZ", "nxab\nZndef", 5},
    };
#undef LONGER
#undef LINES
    vim_world_rows(rows, (uint32_t)(sizeof(rows) / sizeof(rows[0])));
}

/// At the end of the list, the last place is none to go back to if the cursor is in its line, and
/// it goes away also if there is no other. The answers are of Neovim 0.13.
static void ctrl_o_leaves_no_place_of_its_line(void) {
#define LINES "a\nb\nc\nd\ne"
    static const vim_row rows[] = {
        {LINES, "jjm`<C-o>jm`<C-o>rZ", "a\nb\nc\nZ\ne", 6},
        {LINES, "jjm`<C-i>jm`<C-o><C-o>rZ", "a\nb\nc\nZ\ne", 6},
        {LINES, "<C-o>jm`<C-o>rZ", "a\nZ\nc\nd\ne", 2},
        {LINES, "<C-o>jjG<C-o>rZ", "a\nb\nZ\nd\ne", 4},
        {LINES, "jm`jm`jm`5<C-o>jm`<C-o>rZ", "a\nb\nZ\nd\ne", 4},
        {LINES, "jm`jm`jm`j5<C-o>jm`<C-o>rZ", "a\nb\nc\nZ\ne", 6},
        {LINES, "jm`jm`jm`j3<C-o>rZ", "a\nZ\nc\nd\ne", 2},
        {LINES, "jm`jm`jm`2<C-o>2<C-i>rZ", "a\nb\nc\nZ\ne", 6},
        {LINES, "jm`jm`jm`2<C-o><C-i><C-i><C-i>rZ", "a\nb\nc\nZ\ne", 6},
        {LINES, "jm`jm`jm`5<C-o>``rZ", "a\nb\nc\nZ\ne", 6},
        {LINES, "jm`jm`jm`<C-o>jjm`<C-o><C-o>rZ", "a\nb\nZ\nd\ne", 4},
        {"a\nb\n\n\n", "jjm`<C-o>jm`<C-o>x", "a\nb\n\n\n", 5},
    };
#undef LINES
    vim_world_rows(rows, (uint32_t)(sizeof(rows) / sizeof(rows[0])));
}

/// A command that jumps and ends where it started leaves `''` as it was, whatever goes between. The
/// mark of each row is in the second line.
static void a_jump_that_comes_back_is_none(void) {
#define LINES "aa\nba\ncc"
    static const vim_row rows[] = {
        {LINES, "jm`ggyG``rZ", "aa\nZa\ncc", 3},
        {LINES, "jm`gg:s/a/x/<CR>``rZ", "xa\nZa\ncc", 3},
        {LINES, "jm`G:g/c/s/c/x/<CR>``rZ", "aa\nZa\nxc", 3},
        {LINES, "jm`gg:3|1<CR>``rZ", "aa\nZa\ncc", 3},
        {LINES, "jm`gg:s/a/x/c<CR>n``rZ", "aa\nZa\ncc", 3},
        {LINES, "jm`gg:s/a/x/c<CR>y``rZ", "xa\nZa\ncc", 3},
        {LINES, "jm`ggy:3<CR>``rZ", "aa\nZa\ncc", 3},
        {LINES, "jm`ggy:s/a/b/<CR>``rZ", "ba\nZa\ncc", 3},
        {LINES, "jm`gg:nnoremap Q :s/a/x/<lt>CR><CR>Q``rZ", "xa\nZa\ncc", 3},
        {LINES, "jm`gg:1normal yG<CR>``rZ", "aa\nZa\ncc", 3},
        // Until its Escape, an insert is a part of the command that opened it.
        {LINES, "jm`GcG<Esc>``rZ", "aa\nZa\n", 3},
        {LINES, "jm`GcGx<Esc>``rZ", "aa\nZa\nx", 3},
        {LINES, "jm`GcGfoo<Esc>``rZ", "aa\nba\nZoo", 6},
        {LINES, "jm`ggi<C-o>yG<Esc>``rZ", "aa\nZa\ncc", 3},
        // The line of the jump goes away, and the one of before stays.
        {LINES, "m`jd2G``rZ", "Za\ncc", 0},
        {LINES, "m`j:d<CR>``rZ", "Za\ncc", 0},
        // Each command of a `:normal` ends by itself, and one in the middle is somewhere else.
        {LINES, "jm`gg:1normal yGG<CR>``rZ", "Za\nba\ncc", 0},
        {LINES, "jm`Gl:s/c/x/|normal l<CR>``rZ", "aa\nZa\nxc", 3},
        {LINES, "jm`gg:g/a/normal x<CR>``rZ", "a\nZ\ncc", 2},
        {LINES, "jm`G:g/a/s/a/x/|3<CR>``rZ", "xa\nZx\ncc", 3},
        // A `g`, a count and a letter that is waited for end nothing.
        {LINES, "jm`G:g/c/normal ggG<CR>``rZ", "aa\nba\nZc", 6},
        {LINES, "jm`G:g/c/normal 2k<CR>``rZ", "aa\nba\nZc", 6},
        {LINES, "jm`G:g/c/normal fck<CR>``rZ", "aa\nba\nZc", 6},
        {LINES, "jm`G:g/c/normal \"ayggG<CR>``rZ", "aa\nZa\ncc", 3},
        // Another column of a line that got shorter is another place.
        {LINES, "jm`Gl:s/cc//<CR>gg``ix<Esc>", "aa\nba\nx", 6},
        // `m'` is for this place, wherever the cursor is.
        {LINES, "jm`ggm'j``rZ", "Za\nba\ncc", 0},
        // It is a jump for CTRL-O.
        {LINES "\ndd", "jjgg:d<CR>jG<C-o><C-o>rZ", "Za\ncc\ndd", 0},
    };
    vim_world_rows(rows, (uint32_t)(sizeof(rows) / sizeof(rows[0])));
}

// The first ones are slow, and do only the part that BLINKY_TEST_PART asks for. The other ones are
// in its first part.
#define DIVIDED_CASES 2U

int main(void) {
    static const test_case cases[] = {TEST_CASE(each_mark_is_as_in_a_list_of_lines),
        TEST_CASE(each_step_gives_its_area_back), TEST_CASE(the_place_before_is_the_first_line),
        TEST_CASE(a_jump_that_comes_back_is_none),
        TEST_CASE(a_mark_after_the_end_leaves_the_last_letter), TEST_CASE(an_undo_is_a_jump),
        TEST_CASE(ctrl_o_leaves_no_place_of_its_line),
        TEST_CASE(a_mark_of_a_line_is_in_its_first_letter),
        TEST_CASE(a_mark_goes_away_with_its_line), TEST_CASE(a_mark_keeps_its_column),
        TEST_CASE(a_mark_of_a_file_keeps_its_column), TEST_CASE(an_undo_gives_the_area_back),
        TEST_CASE(the_area_keeps_its_columns), TEST_CASE(a_line_has_one_jump),
        TEST_CASE(an_old_step_leaves_the_marks)};
    const bool is_first = test_part_asked().at == 0;
    return test_run(cases, is_first ? sizeof(cases) / sizeof(cases[0]) : DIVIDED_CASES);
}

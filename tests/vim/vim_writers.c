#include "vim_writers.h"

#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_vim.h"

#include "test.h"
#include "vim_world.h"

#include <stdint.h>

const char *const vim_writers[VIM_WRITERS] = {"x", "X", "dd", "3dd", "D", "dw", "de", "dl", "dh",
    "dj", "dk", "d0", "d$", "dG", "dgg", "diw", "daw", "ciw", "cw", "cc", "C", "s", "S", "\"add",
    "\"ax", "\"_dd", "p", "P", "gp", "gP", "]p", "\"ap", "yiwP", "i", "a", "I", "A", "gi", "gI",
    "o", "O", "R", "gR", "<Insert>", "A!<Esc>", "3ix<Esc>", "ofoo<Esc>", "Ofoo<Esc>", "r-", "r<CR>",
    "~", "g~w", "guu", "gUU", "gUiw", "g??", "J", "gJ", "3J", ">>", "<lt><lt>", ">j", "==", "gww",
    "gwap", "gqq", "gqip", "u", "<C-r>", "U", "g-", "g+", ".", "3.", "&", "g&", "vd", "vx", "vc",
    "vs", "v~", "vu", "vU", "vrx", "vJ", "v>", "vp", "vP", "Vd", "Vp", "Vjd", "V>", "V=", "Vgw",
    "Vgq", "viwd", "<C-v>jd", "<C-v>jc", "<C-v>jIx<Esc>", "<C-v>jAx<Esc>", "<C-v>j$Ax<Esc>",
    "<C-v>jrx", "<C-v>j>", ":s/o/0/<CR>", ":s/o/0/c<CR>", ":%s/o/0/<CR>", ":%s/o/0/g<CR>",
    ":s//0/<CR>", ":&&<CR>", ":d<CR>", ":d a<CR>", ":2,3d<CR>", ":%d<CR>", ":m0<CR>", ":m$<CR>",
    ":t.<CR>", ":co0<CR>", ":j<CR>", ":%j<CR>", ":><CR>", ":<lt><CR>", ":sort<CR>", ":put<CR>",
    ":put! a<CR>", ":normal dd<CR>", ":normal! ix<CR>", ":normal ddj<CR>", ":%normal x<CR>",
    ":undo<CR>", ":redo<CR>", ":earlier 1<CR>", ":g/o/d<CR>", ":g/o/s/o/0/<CR>", ":g/o/s/o/0/g<CR>",
    ":g/o/normal x<CR>", ":g/o/m0<CR>", ":g/o/t.<CR>", ":g/o/j<CR>", ":v/o/d<CR>", "gcc", "gcj",
    "ysiw)", "yss)", "vS)", "ds)", ":s/o/0/|normal j<CR>", ":1<CR>:2<CR>:d|normal j<CR>", "@b",
    ":normal @b<CR>"};

void vim_writers_open(vim_world *world, blk_piece text, uint64_t cursor) {
    static const char *const maps[] = {"nmap gcc <Plug>(comment-line)", "nmap gc <Plug>(comment)",
        "nmap ys <Plug>(surround-add)", "nmap yss <Plug>(surround-line)",
        "nmap ds <Plug>(surround-delete)", "xmap S <Plug>(surround-visual)",
        "set commentstring=#\\ %s"};
    vim_world_open(world, text, cursor, (vim_world_size){.columns = 80, .rows = 22});
    for (uint32_t map = 0; map < sizeof(maps) / sizeof(maps[0]); map += 1) {
        TEST_CHECK(vim_world_command(world, maps[map]) == BLK_OK);
    }
    TEST_CHECK(vim_world_keys(world, "yl:s/o/o/<CR>``ma") == BLK_OK);
    TEST_CHECK(vim_world_keys(world, "ix<Esc>ix<Esc>u`a") == BLK_OK);
    TEST_CHECK(blk_vim_register_set(world->vim, 'a', vim_piece("aa"), BLK_VIM_CHARS) == BLK_OK);
    TEST_CHECK(blk_vim_register_set(world->vim, 'b', vim_piece("ddj"), BLK_VIM_CHARS) == BLK_OK);
}

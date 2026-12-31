// What the simulator does. To add an action, write its function in one of the files `do_*.c` and
// its row here: the name is what a failure prints, and the weight how often it comes.
#include "simulator/simulator.h"

#include <stdint.h>

const sim_action sim_actions[] = {
    // The app and its documents.
    {"edit", 8, sim_do_edit},
    {"promise", 2, sim_do_promise},
    {"fits", 3, sim_do_fits},
    {"step", 2, sim_do_step},
    {"undo", 6, sim_do_undo},
    {"newline", 1, sim_do_newline},
    {"snapshot", 3, sim_do_snapshot},
    {"room", 2, sim_do_room},
    {"open", 1, sim_do_open},
    {"close", 1, sim_do_close},
    {"window", 2, sim_do_window},
    {"view", 2, sim_do_view},
    {"language", 1, sim_do_language},
    {"anchor", 1, sim_do_anchor},
    {"mark", 2, sim_do_mark},
    {"given", 2, sim_do_given},
    {"wait", 4, sim_do_wait},
    {"background", 6, sim_do_background},
    // A person in an editor.
    {"type", 10, sim_do_type},
    {"type_apart", 3, sim_do_type_apart},
    {"helpers", 1, sim_do_helpers},
    {"command", 12, sim_do_command},
    {"history", 5, sim_do_history},
    {"select", 5, sim_do_select},
    {"edits", 3, sim_do_edits},
    {"snippet", 3, sim_do_snippet},
    {"link", 2, sim_do_link},
    {"paste", 4, sim_do_paste},
    {"compose", 2, sim_do_compose},
    {"compose_letter", 4, sim_do_compose_letter},
    {"type_pair", 4, sim_do_type_pair},
    {"sequence", 4, sim_do_sequence},
    {"setting", 3, sim_do_setting},
    {"occurrences", 2, sim_do_occurrences},
    {"options", 2, sim_do_options},
    // The keys of Vim.
    {"vim_keys", 20, sim_do_vim_keys},
    {"vim_half", 6, sim_do_vim_half},
    {"vim_phrase", 10, sim_do_vim_phrase},
    {"vim_shown", 4, sim_do_vim_shown},
    {"vim_insert", 6, sim_do_vim_insert},
    {"vim_question", 4, sim_do_vim_question},
    {"vim_line", 5, sim_do_vim_line},
    {"vim_app", 3, sim_do_vim_app},
    {"vim_click", 4, sim_do_vim_click},
    {"vim_click_insert", 1, sim_do_vim_click_insert},
    {"vim_reader", 2, sim_do_vim_reader},
    {"vim_time", 1, sim_do_vim_time},
    // The screen.
    {"scroll", 2, sim_do_scroll},
    {"resize", 3, sim_do_resize},
    {"click", 4, sim_do_click},
    {"hide", 2, sim_do_hide},
    {"item", 3, sim_do_item},
    {"widths", 1, sim_do_widths},
    {"screen", 2, sim_do_screen},
    {"fold", 4, sim_do_fold},
    {"fold_app", 2, sim_do_fold_app},
    // What helps to write.
    {"find", 3, sim_do_find},
    {"find_go", 5, sim_do_find_go},
    {"replace_all", 2, sim_do_replace_all},
    {"echoes", 3, sim_do_echoes},
    {"complete", 4, sim_do_complete},
    {"accept", 4, sim_do_accept},
    {"signatures", 1, sim_do_signatures},
    {"format", 3, sim_do_format},
    {"suggest", 4, sim_do_suggest},
    {"next_edit", 3, sim_do_next_edit},
    // The language server.
    {"ask", 2, sim_do_ask},
    {"server", 2, sim_do_server},
};

const uint32_t sim_actions_count = sizeof(sim_actions) / sizeof(sim_actions[0]);

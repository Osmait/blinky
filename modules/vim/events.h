// What the app is told, and what it is asked for.
#pragma once

#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// The levels of a message.
#define BK_VIM_SAYS 0U
#define BK_VIM_WARNS 1U
#define BK_VIM_FAILS 2U

/// Puts an event after the others. The texts are copied. False if there is no room and it is a
/// request: any other one only makes the oldest go.
bool bk_vim_event_add(
    struct blk_vim *vim, const bk_vim_event *event, bk_vim_text name, bk_vim_text text);

/// Takes the texts that nobody has any more out of the room.
void bk_vim_events_clean(bk_vim_events *events);

/// Takes out what the unit that is open said, for it starts again and says it then.
void bk_vim_events_take_back(bk_vim_events *events);

/// A message in the last line of the window. The next key takes it out.
void bk_vim_say(bk_vim_window *window, uint32_t level, bk_vim_text text);

/// An error, with something after it.
void bk_vim_fail(bk_vim_window *window, bk_vim_text text, bk_vim_text after);

/// `3 lines yanked`: how many, and what was done with them. `before` may be empty.
void bk_vim_say_lines(bk_vim_window *window, bk_vim_text before, uint32_t count, bk_vim_text after);

void bk_vim_ring(bk_vim_window *window);

/// A key comes: the message of the one before it goes away.
void bk_vim_message_pass(bk_vim_window *window);

/// Puts what a region covers in an event.
void bk_vim_event_region(
    const bk_vim_window *window, const bk_vim_region *region, bk_vim_event *event);

/// Asks the app for something. If nothing goes on without the answer, the keys wait for it. False
/// if there is no room, and then the command is refused.
bool bk_vim_request(bk_vim_window *window, const bk_vim_event *event, bk_vim_text name,
    bk_vim_text text, bool is_blocking);

/// Asks the app to write a clipboard, `+` or `*`, with what its register has when the app takes the
/// request. So one request that waits is enough for each of them, and it needs no room.
bool bk_vim_request_clipboard(bk_vim_window *window, uint32_t reg);

/// An action of the app, by its name. Some are always there, as the ones of the folds.
/// `region` is NULL for the place of the cursor, and `letter` zero if it asked for none.
bool bk_vim_ask(
    bk_vim_window *window, bk_vim_text name, const bk_vim_region *region, uint32_t letter);

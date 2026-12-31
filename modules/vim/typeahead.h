// The keys that wait, the macro that is recorded, and the change that `.` does again.
#pragma once

#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// Puts keys before the ones that wait, or after them. False if they do not fit, and then none
/// does.
bool bk_vim_type_first(struct blk_vim *vim, const uint32_t *keys, uint32_t count, bk_vim_typed as);

/// The ones that the app gives before the ones that wait. A command that asked for the clipboard or
/// for room is done again, and its keys do not wait: these are for after it, as if a person typed
/// them then.
bool bk_vim_type_next(struct blk_vim *vim, const uint32_t *keys, uint32_t count, bk_vim_typed as);
bool bk_vim_type_last(struct blk_vim *vim, const uint32_t *keys, uint32_t count, bk_vim_typed as);

/// Keys of the engine, before the ones that wait. If they do not fit, the command ends.
bool bk_vim_stuff(struct blk_vim *vim, const uint32_t *keys, uint32_t count, bool can_map);

/// The keys over the first ones are typed some times in all, and only the ones of a turn wait at
/// once. If they do not fit, the command ends.
bool bk_vim_type_times(struct blk_vim *vim, uint32_t first, uint32_t times);

/// Puts the keys of the next turn in the place of the mark that waits there. If they do not fit,
/// the command ends.
bool bk_vim_type_turn(struct blk_vim *vim, uint32_t mark);

/// The letters of a text, as if they were typed in a command line.
bool bk_vim_stuff_text(struct blk_vim *vim, bk_vim_text text);

/// Takes the next key.
bk_vim_typed bk_vim_type_take(struct blk_vim *vim);

/// The keys that nobody typed go away, but the ones that a command before this one left below.
void bk_vim_type_drop(struct blk_vim *vim);

/// Whether what runs now is after a `:silent!`, or inside of what one runs: an error ends only its
/// own command, and the keys after it go on.
bool bk_vim_type_is_quiet(const struct blk_vim *vim);

/// Forgets all of them.
void bk_vim_type_clear(struct blk_vim *vim);

/// Puts a key in a record. One that does not fit makes it of no use, and it says so.
void bk_vim_record_key(bk_vim_repeat *record, uint32_t key);
void bk_vim_record_text(bk_vim_repeat *record, bk_vim_text text);

/// The same for a macro, whose register is read as keys: CTRL-V goes before each letter that would
/// be another key.
void bk_vim_record_literal(bk_vim_repeat *record, bk_vim_text text);
void bk_vim_record_empty(bk_vim_repeat *record);

/// The letters of a line that is typed after `/` or `:`, and its Enter.
void bk_vim_record_line(bk_vim_repeat *record, bk_vim_text line);

/// A count or a register, before the command that has it. Zero is none.
void bk_vim_record_count(bk_vim_repeat *record, uint32_t count);
void bk_vim_record_register(bk_vim_repeat *record, uint32_t reg);

/// Whether the change of this window is the one that is being recorded for `.`.
bool bk_vim_repeat_is_of(const bk_vim_window *window);

/// Starts to record a change of this window. An insert that is open in another one ends there for
/// `.`, as after a click: that window starts another when it goes on.
void bk_vim_repeat_open(bk_vim_window *window);

/// A key of the change that `.` may do again, if one of this window is being recorded.
void bk_vim_repeat_key(bk_vim_window *window, uint32_t key);

/// The line of `d:` or `d/`, and its Enter.
void bk_vim_repeat_line(bk_vim_window *window, bk_vim_text line);

/// The change ended: it is the one of `.` from now on.
void bk_vim_repeat_keep(bk_vim_window *window);

//! A source of edits away from the cursor that is easy to see: the last word that somebody changed
//! also changes in the other places, one after another. Blinky says how each one is shown, what Tab
//! does with it, and how it ended.
const std = @import("std");
const c = @import("blinky");
const model_zig = @import("model.zig");
const Model = model_zig.Model;
const piece_of = @import("server.zig").piece_of;
const check = model_zig.check;
const sized = model_zig.sized;

/// Of a word. A longer one is not a word for this source.
const word_max = 64;
/// All of the text is searched at once, so there is none in a larger one.
const text_max = 1 << 20;
/// Enough for a screen.
const boxes_max = 1_024;

pub fn is_of_name(letter: u8) bool {
    return std.ascii.isAlphanumeric(letter) or letter == '_' or letter == '$' or letter >= 0x80;
}

const Name = struct {
    room: [word_max]u8 = undefined,
    size: usize = 0,

    fn of(text: []const u8) Name {
        var name: Name = .{ .size = text.len };
        @memcpy(name.room[0..text.len], text);
        return name;
    }

    fn slice(name: *const Name) []const u8 {
        return name.room[0..name.size];
    }

    fn is_same(name: *const Name, other: *const Name) bool {
        return std.mem.eql(u8, name.slice(), other.slice());
    }
};

const Word = struct { start: u64, name: Name = .{} };
const Change = struct { old: Name, new: Name };
/// The place of the letters that go inside of a row, which the rest of the row leaves free.
const Room = struct { mark: c.blk_mark, place: u64, width: u32 };

pub const Guess = struct {
    /// Null if nobody asked for it.
    next_edit: ?*c.blk_next_edit = null,
    content: u32 = 0,
    /// The word at the cursor, as it was when the cursor came to it.
    seen: Word = .{ .start = 0 },
    change: ?Change = null,
    /// What the last edit is about.
    offered: ?Change = null,
    id: u32 = 0,
    /// Of the last change. A timer of an older one does nothing.
    turn: u32 = 0,
    room: ?Room = null,
    /// How the edits ended, by `BLK_END_...`: what a source would send to who made it.
    ended: [3]u32 = @splat(0),
    shown: u32 = 0,

    pub fn create(guess: *Guess, model: *Model) !void {
        std.debug.assert(guess.next_edit == null);
        var options = sized(c.blk_next_edit_options);
        options.allocator = model_zig.allocator;
        options.editor = model.editor;
        options.boxes_max = boxes_max;
        try check(c.blk_next_edit_create(&options, &guess.next_edit));
        guess.content = model.document_info().content;
        guess.seen = word_at(model, model.selected()[0].cursor);
    }

    /// Before the editor and its view.
    pub fn destroy(guess: *Guess, model: *Model) void {
        guess.leave_room(model);
        if (guess.next_edit) |next_edit| c.blk_next_edit_destroy(next_edit);
        guess.* = .{};
    }

    /// After anything that may change the text or the cursor. True if there is something to ask the
    /// source some time after it, with `ask`.
    pub fn follow(guess: *Guess, model: *Model) bool {
        if (guess.next_edit == null) return false;
        guess.hear();
        const content = model.document_info().content;
        const is_changed = content != guess.content;
        guess.content = content;
        const selected = model.selected();
        const now = word_at(model, selected[0].cursor);
        if (!is_changed or now.start != guess.seen.start) {
            guess.seen = now;
        } else if (selected.len == 1 and guess.seen.name.size > 0 and now.name.size > 0) {
            guess.change = .{ .old = guess.seen.name, .new = now.name };
            if (now.name.is_same(&guess.seen.name)) {
                guess.change = null;
                _ = c.blk_next_edit_set(guess.next_edit, null);
            }
        }
        if (!is_changed or guess.change == null) return false;
        guess.turn +%= 1;
        return true;
    }

    /// What the source learns from how its edits end.
    fn hear(guess: *Guess) void {
        var end = sized(c.blk_next_edit_end);
        while (c.blk_next_edit_end_get(guess.next_edit, &end) == c.BLK_OK) {
            guess.ended[end.ending] += 1;
            if (end.ending == c.BLK_END_REJECTED) guess.change = null;
        }
    }

    pub fn is_open(guess: *const Guess) bool {
        const next_edit = guess.next_edit orelse return false;
        var state = sized(c.blk_next_edit_state);
        return c.blk_next_edit_state_get(next_edit, &state) == c.BLK_OK and state.pieces_count > 0;
    }

    /// Asks the source for the next place, from the cursor on. True if there is one that is new.
    pub fn ask(guess: *Guess, model: *Model) bool {
        const next_edit = guess.next_edit orelse return false;
        const change = guess.change orelse return false;
        if (guess.is_open()) if (guess.offered) |offered| {
            if (offered.old.is_same(&change.old) and offered.new.is_same(&change.new)) return false;
        };
        guess.offered = null;
        const place = place_of(model, change.old.slice()) orelse {
            _ = c.blk_next_edit_set(next_edit, null);
            return false;
        };
        guess.id = (guess.id + 1) % std.math.maxInt(u32);
        var edit = std.mem.zeroes(c.blk_suggestion);
        edit.start = place;
        edit.end = place + change.old.size;
        edit.text = piece_of(change.new.slice());
        edit.id = guess.id;
        if (c.blk_next_edit_set(next_edit, &edit) != c.BLK_OK) return false;
        guess.offered = change;
        return true;
    }

    // What somebody does with it -------------------------------------------------------------------

    /// Tab. False if it is for the text.
    pub fn take(guess: *Guess, model: *Model) bool {
        const next_edit = guess.next_edit orelse return false;
        switch (c.blk_next_edit_key(next_edit)) {
            c.BLK_KEY_JUMP => {
                if (c.blk_next_edit_jump(next_edit) != c.BLK_OK) return false;
                if (model.folds) |folds| _ = c.blk_folds_reveal(folds);
                return true;
            },
            c.BLK_KEY_ACCEPT => {
                if (!accept(next_edit, model)) return false;
                guess.hear();
                _ = guess.ask(model);
                return true;
            },
            else => return false,
        }
    }

    fn accept(next_edit: *c.blk_next_edit, model: *Model) bool {
        for (0..2) |_| {
            var answer = sized(c.blk_editor_answer);
            const result = c.blk_next_edit_accept(next_edit, &answer);
            if (result == c.BLK_OK or answer.missing_bytes == 0) return result == c.BLK_OK;
            if (!model.reserve(@max(answer.missing_bytes, Model.room_least))) return false;
        }
        return false;
    }

    /// Escape. False if there was nothing.
    pub fn reject(guess: *Guess) bool {
        const next_edit = guess.next_edit orelse return false;
        if (c.blk_next_edit_reject(next_edit) != c.BLK_OK) return false;
        guess.hear();
        return true;
    }

    // What is painted ------------------------------------------------------------------------------

    /// With the text at some pixels from its start, which is what the view of Blinky has then. It is
    /// there until the next call. Every row of gpuzi has the same height, so the new lines go over
    /// the ones that are below, and no zone makes room for them.
    pub fn show(guess: *Guess, model: *Model, top: u64) ?c.blk_next_edit_shown {
        const next_edit = guess.next_edit orelse return null;
        while (c.blk_view_scroll_set(model.view, top, 0) == c.BLK_NEEDS_WIDTHS) model.give_widths();
        var shown = sized(c.blk_next_edit_shown);
        while (true) {
            const result = c.blk_next_edit_show(next_edit, c.BLK_SHOW_KEEPS_ROWS, &shown);
            if (result == c.BLK_OK) break;
            if (result != c.BLK_NEEDS_WIDTHS) return null;
            model.give_widths();
        }
        guess.shown += shown.is_first;
        return shown;
    }

    /// The letters that go inside of a row need that the rest of it leaves them room. True if the
    /// rows changed, and then they are drawn again.
    pub fn make_room(guess: *Guess, model: *Model, shown: *const c.blk_next_edit_shown) bool {
        if (guess.room) |room| {
            if (room.place == shown.room_place and room.width == shown.room_width) return false;
            guess.leave_room(model);
        } else if (shown.room_width == 0) return false;
        if (shown.room_width == 0) return true;
        var hint = sized(c.blk_hint);
        hint.start = shown.room_place;
        hint.end = shown.room_place;
        hint.stops = c.BLK_STOPS_LEFT;
        hint.width = shown.room_width * model_zig.units_per_pixel;
        var mark: c.blk_mark = undefined;
        if (c.blk_view_hint_add(model.view, &hint, &mark) != c.BLK_OK) return false;
        guess.room = .{ .mark = mark, .place = shown.room_place, .width = shown.room_width };
        return true;
    }

    fn leave_room(guess: *Guess, model: *Model) void {
        if (guess.room) |room| _ = c.blk_view_hint_remove(model.view, room.mark);
        guess.room = null;
    }
};

/// The whole word where a place is, or beside it. Without letters if there is none.
fn word_at(model: *const Model, place: u64) Word {
    const text = c.blk_document_text(model.document);
    const first = place -| word_max;
    var room: [2 * word_max]u8 = undefined;
    var size: u64 = 0;
    const end = @min(place + word_max, c.blk_text_end(text).byte);
    const result = c.blk_text_read(text, first, &room, end - first, &size);
    if (result != c.BLK_OK) return .{ .start = place };
    const letters = room[0..@intCast(end - first)];
    var from: usize = @intCast(place - first);
    var to = from;
    while (from > 0 and is_of_name(letters[from - 1])) from -= 1;
    while (to < letters.len and is_of_name(letters[to])) to += 1;
    if (to - from >= word_max) return .{ .start = place };
    return .{ .start = first + from, .name = .of(letters[from..to]) };
}

/// The next place that has a whole word, after the cursor and then from the start.
fn place_of(model: *Model, word: []const u8) ?u64 {
    if (c.blk_text_end(c.blk_document_text(model.document)).byte > text_max) return null;
    const gpa = std.heap.c_allocator;
    const text = model.whole_text(gpa) catch return null;
    defer gpa.free(text);
    const cursor = model.selected()[0].cursor;
    var first: ?u64 = null;
    var at: usize = 0;
    while (std.mem.findPos(u8, text, at, word)) |found| : (at = found + 1) {
        const end = found + word.len;
        if (found > 0 and is_of_name(text[found - 1])) continue;
        if (end < text.len and is_of_name(text[end])) continue;
        if (found >= cursor) return found;
        if (first == null) first = found;
    }
    return first;
}

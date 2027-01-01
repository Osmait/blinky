//! The view of the text: its rows, its cursors, its folds, the keyboard and the mouse.
const std = @import("std");
const gpuzi = @import("gpuzi");
const c = @import("blinky");
const action_zig = @import("action.zig");
const Action = action_zig.Action;
const find_zig = @import("find.zig");
const look = @import("look.zig");
const guess_zig = @import("guess.zig");
const help_zig = @import("help.zig");
const Files = @import("files.zig").Files;
const model_zig = @import("model.zig");
const Model = model_zig.Model;
const Popup = @import("popup.zig").Popup;
const vim_zig = @import("vim.zig");
const Vim = vim_zig.Vim;
const row_height = model_zig.row_height;
const ink = look.ink;
const quiet = look.quiet;
const text_style = look.text_style;

pub const gutter = 80;
/// Where the arrow of a fold is, before the letters.
const arrow_left = 64;
/// And the one of an edit that is suggested.
const sign_left = 48;
const ruler_letters = 100;
const ruler: [ruler_letters]u8 = @splat('0');
const parts_max = 256;
/// Of a row, that say what they are under the mouse.
const names_max = 64;
/// Letters of one box of an edit that is suggested.
const guess_bytes_max = 4_096;
const name_key: u64 = 1 << 60;
/// Between the presses of a double click.
const click_ns = 500 * std.time.ns_per_ms;
/// After a letter, before asking for proposals, and for the arguments: as Monaco.
const quick_ns = 10 * std.time.ns_per_ms;
const arguments_ns = 120 * std.time.ns_per_ms;
/// The mouse over a name, before saying what it is.
const hover_ns = 300 * std.time.ns_per_ms;
/// After the last letter, before a source suggests something.
const guess_ns = 300 * std.time.ns_per_ms;
/// Each second, for a drag that is out of the text: this or a whole screen of them, as in Monaco.
const drag_rows_least = 30;
/// For a frame to be on the screen.
const settle_ns = 40 * std.time.ns_per_ms;

pub const Code = struct {
    const Context = gpuzi.Context(Code);
    /// Of the first file. Each one has its own, so gpuzi knows that it is another list.
    const list_key_first: u64 = 1 << 40;
    const ruler_key = 2;
    const rows_key = 16;
    const sticky_key: u64 = 1 << 41;
    const sticky_row_key: u64 = 1 << 42;

    state: State,
    data: struct {
        model: *Model,
        /// Of `Files`. Null with the usual keys.
        vim: ?*Vim = null,
    },

    const State = struct {
        popup: gpuzi.Entity(Popup),
        edits: u32 = 0,
        /// The last press of the button: a second one soon after it, in the same place, is of a
        /// word, and a third one of a line.
        press_ns: u64 = 0,
        press_place: u64 = 0,
        presses: u32 = 0,
        /// The button went down in the text of this file, and did not go up yet.
        is_dragging: bool = false,
        /// Where the mouse is with that button down, while it is out of the text.
        drag_out: ?gpuzi.Dragged = null,
        drag_turn: u32 = 0,
        /// The text or the cursors changed.
        on_change: ?gpuzi.Handler = null,
        /// Escape, when the box of find is open.
        on_escape: ?gpuzi.Handler = null,
        /// A button of the mouse went down over the text.
        on_press: ?gpuzi.Handler = null,
        /// The box that somebody opened to write in it. It has the focus only when it is on the
        /// screen, and what is typed before that comes here.
        box: ?gpuzi.Entity(gpuzi.TextField) = null,
        /// The last one that a timer was asked for.
        arguments_turn: u32 = 0,
        /// The row under the mouse, and the last name that it came over or left.
        hover_row: ?u32 = null,
        hover_x: u32 = 0,
        hover_turn: u32 = 0,
        /// The `number` of the file that asked for the clipboard.
        paste_number: u32 = 0,
        /// The box with a list is over the text, and what comes from the mouse would be over it.
        is_covered: bool = false,
    };

    pub fn list_key(code: *const Code) u64 {
        return key_of(code.data.model);
    }

    pub fn key_of(model: *const Model) u64 {
        return list_key_first + model.number;
    }

    pub fn deinit(_: *Code) void {
        // The model belongs to `Files`.
    }

    pub fn do(code: *Code, context: *Context, kind: u32, how: Model.How) void {
        // A letter goes to the same place whatever is folded.
        if (kind != c.BLK_DO_TYPE) code.data.model.settle_folds();
        _ = code.data.model.run(kind, how);
        code.data.model.find.follow(code.data.model.is_edited);
        code.changed(context);
    }

    /// Something changed the text, the cursors or the folds.
    pub fn changed(code: *Code, context: *Context) void {
        if (code.data.vim) |vim| vim.follow(code.data.model, false);
        _ = code.data.model.open_to_cursors();
        code.follow(context);
        code.reveal(context);
        code.redraw(context);
    }

    fn follow(code: *Code, context: *Context) void {
        code.data.model.help.follow(code.data.model);
        if (code.data.model.help.completion_state().is_quick == 1) {
            // Without a timer free, somebody asks with the keys.
            _ = context.timers().after(context.on(.tick), quick_ns) catch {};
        }
        const arguments = code.data.model.help.arguments.state();
        if (arguments.is_waiting == 1 and arguments.turn != code.state.arguments_turn) {
            code.state.arguments_turn = arguments.turn;
            const handler = context.on_with(.tick_arguments, arguments.turn);
            _ = context.timers().after(handler, arguments_ns) catch {};
        }
        const guess = &code.data.model.guess;
        if (guess.follow(code.data.model)) {
            _ = context.timers().after(context.on_with(.tick_guess, guess.turn), guess_ns) catch {};
        }
    }

    /// Nobody typed since it was asked for.
    pub fn tick_guess(code: *Code, context: *Context, turn: u32) void {
        const guess = &code.data.model.guess;
        if (turn == guess.turn and guess.ask(code.data.model)) code.redraw(context);
    }

    /// Tab goes to the edit that is suggested, or writes it. False if it is for the text.
    fn take_guess(code: *Code, context: *Context) bool {
        const model = code.data.model;
        const content = model.document_info().content;
        if (!model.guess.take(model)) return false;
        model.find.follow(model.document_info().content != content);
        if (code.data.vim) |vim| vim.follow(model, true);
        code.changed(context);
        return true;
    }

    // The keys of Vim -----------------------------------------------------------------------------

    fn now_ms(context: *const Context) u64 {
        return context.now_ns() / std.time.ns_per_ms;
    }

    /// The first row that is seen whole.
    fn row_first(code: *const Code, context: *const Context) u32 {
        const scroll = context.scroll_of(code.list_key()) orelse return 0;
        return @intFromFloat(@ceil(@max(scroll[1], 0) / row_height));
    }

    /// One key for Vim. Unused if it has nothing for it, and the window may do something else.
    pub fn press_vim(code: *Code, context: *Context, vim: *Vim, key: u32) Vim.Done {
        const model = code.data.model;
        const content = model.document_info().content;
        const is_letter = key >= 0x20 and key < c.BLK_VIM_KEY_ESCAPE;
        if (!is_letter or !vim.is_inserting(model)) model.settle_folds();
        const first = code.row_first(context);
        model.show_from(first);
        const done = vim.key(model, key, now_ms(context));
        code.after_vim(context, vim, first, content);
        return done;
    }

    fn give_vim(code: *Code, context: *Context, vim: *Vim, text: []const u8) void {
        const model = code.data.model;
        const content = model.document_info().content;
        model.settle_folds();
        const first = code.row_first(context);
        model.show_from(first);
        vim.write(model, text, now_ms(context));
        code.after_vim(context, vim, first, content);
    }

    fn after_vim(code: *Code, context: *Context, vim: *Vim, first: u32, content: u32) void {
        const model = code.data.model;
        const is_edited = model.document_info().content != content;
        if (is_edited) if (vim.state(model)) |now| {
            if (now.flags & c.BLK_VIM_STATE_ALMOST_FULL != 0) model.grow_ahead();
        };
        model.find.follow(is_edited);
        // The next key finds it open: for Vim what is folded is one line.
        _ = model.open_to_cursors();
        const shown = model.row_shown();
        code.follow(context);
        if (vim.wait_ms(now_ms(context))) |wait| {
            _ = context.timers().after(context.on(.tick_vim), wait * std.time.ns_per_ms) catch {};
        }
        if (shown == first) {
            code.reveal(context);
        } else {
            // gpuzi scrolls as little as it can, so the last row says where the first one is.
            const rows = model.view_settings().height / row_height;
            const wanted = if (shown < first) shown else shown + rows - 1;
            model.is_revealed = true;
            context.reveal_row(code.list_key(), @min(wanted, model.rows_count() -| 1));
        }
        code.redraw(context);
    }

    /// A key that could be the start of another one is on its own now.
    pub fn tick_vim(code: *Code, context: *Context) void {
        const vim = code.data.vim orelse return;
        const model = code.data.model;
        const content = model.document_info().content;
        const first = code.row_first(context);
        model.show_from(first);
        if (vim.wait_end(now_ms(context))) code.after_vim(context, vim, first, content);
    }

    /// False if the action is for the window.
    fn act_in_vim(code: *Code, context: *Context, vim: *Vim, action: Action) bool {
        const held = context.modifiers();
        const key = vim_zig.key_of(action, .{ .shift = held.shift, .ctrl = held.ctrl, .alt = held.alt }) orelse return false;
        const help = &code.data.model.help;
        const was_inserting = vim.is_inserting(code.data.model);
        if (action == .escape) {
            if (help.is_open()) c.blk_completion_cancel(help.completion);
            if (help.arguments.state().count > 0) c.blk_signatures_cancel(help.arguments.signatures);
            const is_normal = if (vim.state(code.data.model)) |now| now.mode == c.BLK_VIM_NORMAL and now.keys.text_bytes == 0 else true;
            if (is_normal and (help.is_telling or code.data.model.guess.is_open() or code.data.model.find.is_open)) return false;
        }
        if (code.press_vim(context, vim, key) == .used) return true;
        // Out of Insert mode nothing else writes.
        return !was_inserting and switch (action) {
            .enter, .tab, .outdent, .delete_left, .delete_right, .delete_word_left, .cut, .paste => true,
            else => false,
        };
    }

    /// The first key of a text. The others go after what that one asked of the window, as folding, so they do
    /// the same as if they came one by one.
    fn write_in_vim(code: *Code, context: *Context, vim: *Vim, text: []const u8) void {
        if (text.len == 0 or !std.unicode.utf8ValidateSlice(text)) return;
        const size = std.unicode.utf8ByteSequenceLength(text[0]) catch unreachable;
        var end: usize = size;
        // A command, as `r`, takes one of several code points whole, as an emoji with its tone of skin.
        if (!vim.is_writing(code.data.model)) {
            while (end < text.len and text[end] >= 0x80) end += 1;
        }
        if (end > size) {
            code.give_vim(context, vim, text[0..end]);
        } else _ = code.press_vim(context, vim, std.unicode.utf8Decode(text[0..size]) catch unreachable);
        if (end < text.len) context.tell(context.on_with(.write, gpuzi.Typed.of(text[end..])));
    }

    /// The cursor is seen. After a long jump it is in the middle, with what is around it.
    fn reveal(code: *Code, context: *Context) void {
        const model = code.data.model;
        const row = model.cursor_row();
        const size = context.size_of(code.list_key()) orelse model.size_known();
        const scroll = context.scroll_of(code.list_key()) orelse .{ 0, 0 };
        const first: u32 = @intFromFloat(@max(scroll[1], 0) / row_height);
        const rows: u32 = @intFromFloat(size[1] / row_height);
        const half = rows / 2;
        const last = model.rows_count() -| 1;
        // The lines that stay at the top would hide it.
        const covered = model.sticky_count;
        const wanted = if (row + half < first)
            row -| half
        else if (row > first + rows + half) row + half else if (row < first + covered) row -| covered else row;
        model.is_revealed = true;
        context.reveal_row(code.list_key(), @min(wanted, last));
    }

    pub fn tick(code: *Code, context: *Context) void {
        if (code.data.model.help.tick(code.data.model)) {
            _ = context.timers().after(context.on(.tick), quick_ns) catch {};
        }
        code.redraw(context);
    }

    /// Only the last one that was asked for, as each letter starts it again.
    pub fn tick_arguments(code: *Code, context: *Context, turn: u32) void {
        const arguments = &code.data.model.help.arguments;
        if (arguments.state().turn != turn) return;
        c.blk_signatures_tick(arguments.signatures);
        arguments.ask(code.data.model);
        if (code.data.model.help.server) |server| server.again();
        code.redraw(context);
    }

    /// Another file.
    pub fn show(code: *Code, model: *Model, context: *Context) void {
        // Without the size of the window nobody knows in which row its cursor is.
        model.resize_as(code.data.model);
        code.data.model = model;
        code.state.presses = 0;
        code.drag_end();
        if (context.lease(code.state.popup)) |lease| {
            defer lease.release();
            lease.value.data.model = model;
        }
        code.changed(context);
    }

    /// The servers said something.
    pub fn hear(code: *Code, listen_to: *Files, context: *Context) void {
        const before = code.data.model.selected()[0];
        const content = code.data.model.document_info().content;
        listen_to.listen();
        // It may have gone to a definition, or written an import.
        const is_same = code.data.model.document_info().content == content;
        if (is_same and std.meta.eql(before, code.data.model.selected()[0])) return code.redraw(context);
        if (code.data.vim) |vim| vim.follow(code.data.model, true);
        code.changed(context);
    }

    pub fn choose(code: *Code, context: *Context, at: u32) void {
        const content = code.data.model.document_info().content;
        if (!code.data.model.help.accept(code.data.model, at)) return;
        code.data.model.find.follow(code.data.model.document_info().content != content);
        code.changed(context);
    }

    /// Whether a key was for the proposals or for a snippet that is open.
    fn is_for_proposals(code: *Code, context: *Context, action: Action) bool {
        const model = code.data.model;
        const state = model.help.completion_state();
        if (model.help.is_open()) {
            const go: ?u32 = switch (action) {
                .down, .vim_n => c.BLK_COMPLETION_NEXT,
                .up => c.BLK_COMPLETION_PREVIOUS,
                .page_down => c.BLK_COMPLETION_LAST,
                .page_up => c.BLK_COMPLETION_FIRST,
                else => null,
            };
            if (go) |where| {
                _ = c.blk_completion_select(model.help.completion, where);
                model.help.ask_proposals(model);
                code.redraw(context);
                return true;
            }
            const accepts = action == .tab or (action == .enter and state.is_enter == 1);
            if (accepts and state.selected != c.BLK_COMPLETION_NONE) {
                code.choose(context, state.selected);
                return true;
            }
        }
        if (action == .tab and code.take_guess(context)) return true;
        const arguments = &model.help.arguments;
        if ((action == .up or action == .down) and arguments.state().count > 1) {
            c.blk_signatures_select(arguments.signatures, @intFromBool(action == .down));
            code.redraw(context);
            return true;
        }
        if (action != .tab and action != .outdent) return false;
        var snippet = std.mem.zeroes(c.blk_snippet_state);
        snippet.size = @sizeOf(c.blk_snippet_state);
        _ = c.blk_editor_snippet_state(model.editor, &snippet);
        if (action == .tab and snippet.has_next == 1) {
            code.do(context, c.BLK_DO_SNIPPET_NEXT, .{});
        } else if (action == .outdent and snippet.has_previous == 1) {
            code.do(context, c.BLK_DO_SNIPPET_PREVIOUS, .{});
        } else return false;
        return true;
    }

    /// Far from here, as a definition.
    fn go_to(code: *Code, context: *Context, place: u64) void {
        _ = code.data.model.run(c.BLK_DO_MOVE_TO, .{ .place = place });
        code.data.model.find.follow(false);
        if (code.data.vim) |vim| vim.follow(code.data.model, true);
        code.changed(context);
    }

    /// The box over the text is a view of its own, so it is told too.
    pub fn draw_help(code: *Code, context: *Context) void {
        context.notify();
        var popup = context.lease(code.state.popup) orelse return;
        defer popup.release();
        popup.context.notify();
    }

    /// The box with a list comes over the text, or goes away.
    pub fn cover(code: *Code, context: *Context, is_covered: bool) void {
        code.state.is_covered = is_covered;
        if (!is_covered or !code.data.model.help.is_telling) return;
        code.data.model.help.stop_telling();
        code.draw_help(context);
    }

    fn redraw(code: *Code, context: *Context) void {
        code.state.edits +%= 1;
        code.draw_help(context);
        if (code.state.on_change) |handler| context.tell(handler);
    }

    /// What is open goes first, as in Monaco: the box of find, the other cursors, the selection.
    fn escape(code: *Code, context: *Context) void {
        const model = code.data.model;
        if (model.help.is_open()) {
            c.blk_completion_cancel(model.help.completion);
            code.redraw(context);
        } else if (model.help.is_telling) {
            model.help.stop_telling();
            code.redraw(context);
        } else if (model.help.arguments.state().count > 0) {
            c.blk_signatures_cancel(model.help.arguments.signatures);
            code.redraw(context);
        } else if (model.guess.reject()) {
            code.redraw(context);
        } else if (model.find.is_open) {
            if (code.state.on_escape) |handler| context.tell(handler);
        } else if (model.selected().len > 1) {
            code.do(context, c.BLK_DO_ONE_CURSOR, .{});
        } else code.do(context, c.BLK_DO_CANCEL, .{});
    }

    pub fn act(code: *Code, context: *Context, action: Action) void {
        if (code.state.box) |box| return give_action(context, box, action);
        if (code.data.vim) |vim| {
            if (vim.is_inserting(code.data.model) and code.is_for_proposals(context, action)) return;
            // In the other modes too, where Tab has nothing better to do than to go there.
            if (action == .tab and code.take_guess(context)) return;
            if (code.act_in_vim(context, vim, action)) return;
        } else if (code.is_for_proposals(context, action)) return;
        if (action_zig.command_of(action)) |command| {
            var how = command[1];
            const moves = @backingInt(action) <= @backingInt(Action.word_right);
            if (moves and context.modifiers().shift) how.flags |= c.BLK_HOW_SELECTING;
            return code.do(context, command[0], how);
        }
        switch (action) {
            .copy, .cut => {
                const text = code.data.model.copy() orelse {
                    code.data.model.help.message = "Too long for the clipboard";
                    return code.redraw(context);
                };
                context.copy(text);
                if (action == .cut) code.do(context, c.BLK_DO_CUT, .{});
            },
            .paste => {
                code.state.paste_number = code.data.model.number;
                context.ask_paste(context.on(.pasted));
            },
            .escape => code.escape(context),
            .propose => {
                code.data.model.help.invoke(code.data.model);
                code.redraw(context);
            },
            .show_signature => {
                c.blk_signatures_ask(code.data.model.help.arguments.signatures);
                code.changed(context);
            },
            .show_words, .definition => {
                const help = &code.data.model.help;
                const place = code.data.model.selected()[0].cursor;
                const is_asked = if (action == .definition) help.ask_definition(code.data.model, place) else help.ask_words(place);
                if (!is_asked) help.message = "No language server for this";
                code.redraw(context);
            },
            .problem_next, .problem_previous => {
                const place = code.data.model.selected()[0].cursor;
                if (code.data.model.help.problem_from(place, action == .problem_next)) |found| {
                    code.go_to(context, found);
                }
            },
            .fold, .unfold => {
                const kind: u32 = if (action == .fold) c.BLK_FOLDS_DO_FOLD else c.BLK_FOLDS_DO_UNFOLD;
                code.fold(context, kind);
            },
            .vim_b, .vim_e, .vim_i, .vim_n, .vim_o, .vim_r, .vim_bracket, .vim_bracket_end => {},
            // The editor did all the others.
            else => unreachable,
        }
    }

    pub fn fold(code: *Code, context: *Context, kind: u32) void {
        if (code.data.model.fold(kind)) code.changed(context);
    }

    pub fn pasted(code: *Code, context: *Context, answer: gpuzi.PasteAnswer) void {
        // The other program may take some seconds, and the person may be in another file.
        if (answer != .pasted or code.state.paste_number != code.data.model.number) return;
        _ = code.data.model.paste(context.told());
        code.data.model.find.follow(true);
        code.changed(context);
    }

    fn give_action(context: *Context, box: gpuzi.Entity(gpuzi.TextField), action: Action) void {
        const same: gpuzi.TextAction = switch (action) {
            .enter => .submit,
            .delete_left => .delete_left,
            .left => .left,
            .right => .right,
            .paste => .paste,
            .select_all => .select_all,
            else => return,
        };
        var field = context.lease(box) orelse return;
        defer field.release();
        field.value.act(&field.context, same);
    }

    pub fn write(code: *Code, context: *Context, typed: gpuzi.Typed) void {
        if (code.state.box) |box| {
            var field = context.lease(box) orelse return;
            defer field.release();
            return field.value.write(&field.context, typed);
        }
        var room: [gpuzi.Typed.size_max]u8 = undefined;
        if (code.data.vim) |vim| return code.write_in_vim(context, vim, typed.slice(&room));
        code.do(context, c.BLK_DO_TYPE, .{ .flags = c.BLK_HOW_KEYBOARD, .text = typed.slice(&room) });
    }

    pub fn point(code: *Code, context: *Context, dragged: gpuzi.Dragged) void {
        if (dragged.what == .release) return code.drag_end();
        const size = context.size_of(code.list_key()) orelse return;
        const scroll = context.scroll_of(code.list_key()) orelse return;
        const is_drag = dragged.what == .drag;
        // One that started in the arrow of a fold, or in another file, selects nothing.
        if (is_drag and !code.state.is_dragging) return;
        const x = dragged.fraction_x() * size[0];
        var y = dragged.fraction_y() * size[1];
        // Up to a row that is seen: not under the last one, nor behind the lines that stay at the top.
        if (is_drag) y = @max(@min(y, size[1] - 1), code.sticky_height());
        const hit = code.data.model.hit(x - gutter, scroll[1] + y);
        code.state.box = null;
        if (!is_drag) if (code.state.on_press) |handler| context.tell(handler);
        if (is_drag) code.drag_look(context, dragged) else {
            code.drag_end();
            if (x >= arrow_left and x < gutter and code.data.model.press_fold(hit.line)) {
                return code.redraw(context);
            }
            // The numbers of the lines select them whole.
            if (x < arrow_left) code.state.presses = 3 else code.count_press(context, hit.place);
            code.state.is_dragging = true;
        }
        const modifiers = context.modifiers();
        if (!is_drag and modifiers.ctrl) {
            code.go_to(context, hit.place);
            _ = code.data.model.help.ask_definition(code.data.model, hit.place);
            return;
        }
        const kind = kind_of_press(code.state.presses, is_drag, modifiers.alt);
        const selecting: u32 = if (is_drag or modifiers.shift) c.BLK_HOW_SELECTING else 0;
        code.do(context, kind, .{ .flags = selecting, .place = hit.place, .aside = hit.aside });
    }

    /// The height of the lines that stay at the top.
    fn sticky_height(code: *const Code) f32 {
        return @floatFromInt(code.data.model.sticky_count * row_height);
    }

    fn drag_end(code: *Code) void {
        code.state.is_dragging = false;
        code.state.drag_out = null;
        code.state.drag_turn +%= 1;
    }

    /// gpuzi says the place inside of the text, or the nearest one of its sides, and nothing while the
    /// mouse is still: then the time takes the text along.
    fn drag_look(code: *Code, context: *Context, dragged: gpuzi.Dragged) void {
        const is_out = dragged.y == 0 or dragged.y == gpuzi.Dragged.whole;
        const was_out = code.state.drag_out != null;
        code.state.drag_out = if (is_out) dragged else null;
        if (is_out and !was_out) {
            code.state.drag_turn +%= 1;
            code.drag_wait(context);
        }
    }

    fn drag_wait(code: *Code, context: *Context) void {
        const size = context.size_of(code.list_key()) orelse return;
        const rows: u64 = @intFromFloat(@max(size[1] / row_height, drag_rows_least));
        const handler = context.on_with(.tick_drag, code.state.drag_turn);
        // Without a timer free, the next move of the mouse tries again.
        _ = context.timers().after(handler, std.time.ns_per_s / rows) catch {
            code.state.drag_out = null;
        };
    }

    /// Selects one row more than the ones that are seen, and the screen goes with the cursor.
    pub fn tick_drag(code: *Code, context: *Context, turn: u32) void {
        if (turn != code.state.drag_turn) return;
        const dragged = code.state.drag_out orelse return;
        const model = code.data.model;
        const size = context.size_of(code.list_key()) orelse return code.drag_end();
        const scroll = context.scroll_of(code.list_key()) orelse return code.drag_end();
        const is_down = dragged.y != 0;
        // Of the first row that is not seen whole at that side.
        const row = if (is_down)
            @floor((scroll[1] + size[1]) / row_height)
        else
            @ceil((scroll[1] + code.sticky_height()) / row_height) - 1;
        if (row >= 0 and row < @as(f64, @floatFromInt(model.rows_count()))) {
            const x = dragged.fraction_x() * size[0];
            const hit = model.hit(x - gutter, row * row_height + row_height / 2);
            const kind = kind_of_press(code.state.presses, true, false);
            code.do(context, kind, .{ .flags = c.BLK_HOW_SELECTING, .place = hit.place, .aside = hit.aside });
        }
        code.drag_wait(context);
    }

    /// gpuzi says nothing when a list is scrolled. But then another row is under the mouse, and with
    /// this the lines that stay at the top and the boxes over the text go where they have to.
    pub fn over_row(code: *Code, context: *Context, hovered: gpuzi.Hovered) void {
        if (!hovered.is_over) return;
        code.state.hover_row = hovered.tag;
        context.notify();
        _ = context.timers().after(context.on(.look_again), settle_ns) catch {};
    }

    /// The names of the row are on the screen now. gpuzi only looks at what is under the mouse when
    /// something happens, and this is something.
    pub fn look_again(_: *Code, _: *Context) void {}

    /// The tag is where the name starts, in pixels.
    pub fn over_word(code: *Code, context: *Context, hovered: gpuzi.Hovered) void {
        code.state.hover_turn +%= 1;
        const help = &code.data.model.help;
        if (help.is_by_mouse) {
            help.stop_telling();
            code.draw_help(context);
        }
        if (!hovered.is_over) return;
        code.state.hover_x = hovered.tag;
        const handler = context.on_with(.tick_hover, code.state.hover_turn);
        _ = context.timers().after(handler, hover_ns) catch {};
    }

    pub fn tick_hover(code: *Code, context: *Context, turn: u32) void {
        const model = code.data.model;
        if (turn != code.state.hover_turn or model.help.is_open() or code.state.is_covered) return;
        const row = code.state.hover_row orelse return;
        if (row >= model.rows_count()) return;
        const x = @as(f32, @floatFromInt(code.state.hover_x)) + model.letter / 4;
        const hit = model.hit(x, @as(f64, @floatFromInt(row)) * row_height + row_height / 2);
        _ = model.help.ask_words(hit.place);
        model.help.is_by_mouse = true;
        code.draw_help(context);
    }

    fn count_press(code: *Code, context: *Context, place: u64) void {
        const now = context.now_ns();
        const is_again = now -| code.state.press_ns < click_ns and code.state.press_place == place;
        code.state.presses = if (is_again) code.state.presses % 3 + 1 else 1;
        code.state.press_ns = now;
        code.state.press_place = place;
    }

    /// With alt, only the last cursor changes. A drag is of that one too, also if alt is up by then.
    fn kind_of_press(presses: u32, is_drag: bool, is_alt: bool) u32 {
        const is_last = is_drag or is_alt;
        return switch (presses) {
            2 => if (is_last) c.BLK_DO_LAST_WORD_SELECT else c.BLK_DO_WORD_SELECT,
            3 => if (is_last) c.BLK_DO_LAST_LINE_SELECT else c.BLK_DO_LINE_SELECT,
            else => if (is_drag)
                c.BLK_DO_LAST_MOVE_TO
            else if (is_alt) c.BLK_DO_CREATE_CURSOR else c.BLK_DO_MOVE_TO,
        };
    }

    pub fn describe(code: *const Code, context: *const Context, builder: *gpuzi.Builder) !void {
        const model = code.data.model;
        const size = context.size_of(code.list_key()) orelse model.size_known();
        try builder.open(.{ .fill = look.base, .clips = true, .style = .{
            .grow = 1,
            .basis = .{ .points = 0 },
            .min_height = .{ .points = 0 },
        } });
        if (context.size_of(ruler_key)) |measured| model.letter = measured[0] / ruler_letters;
        // Until the font is measured nobody knows where a letter goes.
        if (model.letter == 0) try add_ruler(builder);
        // Rows that are counted for another size would be the guess for this one.
        const is_ready = size[0] > 0 and model.letter > 0;
        if (!is_ready) context.next_frame();
        const letter = if (model.letter > 0) model.letter else 0.6 * look.font_size;
        const width: u32 = @intFromFloat(@max(size[0] - gutter, 1));
        if (is_ready) model.resize(width, @intFromFloat(@floor(size[1] / row_height)), letter);
        const count = if (is_ready) model.rows_count() else 0;
        // The rows that nobody saw are counted between frames.
        if (is_ready and !model.count_rows()) context.next_frame();
        // So are the folds after an edit, and the rest of a search.
        if (model.step_folds()) context.next_frame();
        if (model.step_brackets()) context.next_frame();
        const was_finding = model.find.is_busy;
        if (model.find.step()) context.next_frame();
        if (was_finding and !model.find.is_busy and model.open_to_cursors()) context.next_frame();
        if (model.is_revealed) context.next_frame();
        model.is_revealed = false;
        // gpuzi runs out of steps while compiling if all of them are in its list.
        var answers = context.answers(Action, &.{.left}, .act);
        answers.actions = (1 << @typeInfo(Action).@"enum".field_names.len) - 1;
        const range = try builder.open_rows(.{
            .key = code.list_key(),
            .style = .{
                .grow = 1,
                .basis = .{ .points = 0 },
                .min_height = .{ .points = 0 },
            },
            .pointer = .text,
            .keys = &.{
                .takes_focus = true,
                .measures_size = true,
                .on_text = context.on(.write),
                .on_drag = context.on(.point),
                .answers = answers,
            },
            .scroll = &.{ .thumb = quiet },
        }, .{ .count = count, .row_height = row_height });
        var marks_room: [vim_zig.matches_max]vim_zig.Mark = undefined;
        const caret = code.caret_of_vim();
        const marks = code.marks_of_vim(@intCast(range.first), @intCast(range.end), &marks_room);
        // The list describes some rows more than the ones that are seen. All of them are in one frame
        // unless they are too many for it.
        var next: u32 = @intCast(range.first);
        var is_late = false;
        while (next < range.end) {
            const frame = model.frame(next, @intCast(range.end)) orelse break;
            const guides = model.guides_of(&frame);
            var row: Row = .{ .model = model, .frame = &frame, .letter = letter, .guides = guides };
            row.composed = builder.composed(code.list_key());
            row.context = context;
            row.hover_row = code.state.hover_row;
            row.caret = caret;
            row.marks = marks;
            const start = next;
            for (frame.rows[0..frame.rows_count], 0..) |*one, index| {
                if (one.row < start or one.row != next or one.row >= range.end) continue;
                row.index = @intCast(index);
                row.put_letters(model.letters_of(one.*) orelse break);
                try row.add(builder, rows_key + one.row);
                next += 1;
            }
            is_late = is_late or frame.is_late != 0;
            if (next == start) break;
        }
        if (model.go_on_colours() or is_late) context.next_frame();
        // The rows that are gone since the list was asked.
        while (next < range.end) : (next += 1) {
            try builder.leaf(.{ .key = rows_key + next, .style = .{ .height = .{ .points = row_height } } });
            context.next_frame();
        }
        builder.close();
        if (is_ready) try code.add_guess(context, builder, size);
        if (is_ready) try code.add_sticky(context, builder);
        if (is_ready) try code.add_popup(context, builder, size);
        if (is_ready) try code.add_arguments(context, builder);
        builder.close();
    }

    fn caret_of_vim(code: *const Code) ?Caret {
        const vim = code.data.vim orelse return null;
        const now = vim.state(code.data.model) orelse return null;
        return .{ .place = now.cursor, .box = code.data.model.box_of(now.cursor), .shape = now.cursor_shape, .mode = now.mode };
    }

    /// What the search of Vim found in some rows.
    fn marks_of_vim(code: *const Code, first: u32, end: u32, room: *[vim_zig.matches_max]vim_zig.Mark) []const vim_zig.Mark {
        const vim = code.data.vim orelse return &.{};
        const model = code.data.model;
        if (first >= end) return &.{};
        // A row from right to left starts at the other side.
        const side: f32 = @floatFromInt(model.view_settings().width);
        const top: f64 = @floatFromInt(first * row_height);
        const bottom: f64 = @floatFromInt((end - 1) * row_height);
        const place_first = @min(model.hit(0, top).place, model.hit(side, top).place);
        const place_last = @max(model.hit(0, bottom).place, model.hit(side, bottom).place);
        var found_room: [vim_zig.matches_max]c.blk_vim_match = undefined;
        var count: usize = 0;
        for (vim.matches(model, place_first, place_last + 1, &found_room)) |one| {
            if (one.end <= one.start) continue;
            const from = model.box_of(one.start);
            const to = model.box_of(one.end);
            room[count] = .{
                .start = one.start,
                .end = one.end,
                .row_first = from.row,
                .row_last = to.row,
                .left = @floatFromInt(from.left),
                .right = @floatFromInt(to.left),
                .is_current = one.is_current == 1,
            };
            count += 1;
        }
        return room[0..count];
    }

    /// The lines that stay at the top. Each one goes over the ones after it.
    fn add_sticky(code: *const Code, context: *const Context, builder: *gpuzi.Builder) !void {
        const model = code.data.model;
        const scroll = context.scroll_of(code.list_key()) orelse return;
        const top: u64 = @intFromFloat(@max(scroll[1], 0));
        const frame = model.sticky_frame(top) orelse return;
        var row: Row = .{ .model = model, .frame = &frame, .letter = model.letter };
        var index = frame.rows_count;
        while (index > 0) {
            index -= 1;
            const one = frame.rows[index];
            row.index = index;
            row.put_letters(model.sticky_letters_of(one) orelse return);
            const y: f32 = @floatFromInt(@as(i64, @intCast(one.top)) - @as(i64, @intCast(frame.scroll_top)));
            try builder.open(.{
                .key = sticky_key + one.line,
                .fill = look.panel,
                .clips = true,
                .pointer = .pointer,
                .on_click = context.on_with(.go_to_line, one.line),
                .style = .{ .position = .absolute, .inset = .{
                    .left = .{ .points = 0 },
                    .right = .{ .points = 0 },
                    .top = .{ .points = y },
                } },
            });
            try row.add(builder, sticky_row_key + one.line);
            builder.close();
        }
    }

    pub fn go_to_line(code: *Code, context: *Context, line: u32) void {
        code.go_to(context, code.line_start(line));
    }

    fn line_start(code: *const Code, line: u32) u64 {
        var start: u64 = 0;
        const text = c.blk_document_text(code.data.model.document);
        const position: c.blk_position = .{ .line = line, .column = 0 };
        _ = c.blk_text_position_find(text, position, c.BLK_ENCODING_UTF8, &start);
        return start;
    }

    /// The edit that is suggested, over the rows: each box where Blinky says, in its order.
    fn add_guess(code: *const Code, context: *const Context, builder: *gpuzi.Builder, size: [2]f32) !void {
        const model = code.data.model;
        const scroll = context.scroll_of(code.list_key()) orelse return;
        const top: u64 = @intFromFloat(@max(scroll[1], 0));
        // It may be far below what was coloured for the screen.
        if (model.guess.is_open() and !model.step_colours()) context.next_frame();
        const shown = model.guess.show(model, top) orelse return;
        if (model.guess.make_room(model, &shown)) context.next_frame();
        if (shown.way == c.BLK_WAY_HIDDEN) return;
        for (shown.boxes[0..shown.boxes_count]) |*box| {
            const y: f32 = @floatCast(@as(f64, @floatFromInt(box.top)) - scroll[1]);
            if (y >= size[1] or y + @as(f32, @floatFromInt(box.height)) <= 0) continue;
            if (box.text_bytes > 0) try code.add_guess_text(builder, &shown, box, y) else try add_guess_box(builder, box, y);
        }
        try code.add_guess_sign(builder, &shown, scroll[1], size[1]);
    }

    fn add_guess_text(code: *const Code, builder: *gpuzi.Builder, shown: *const c.blk_next_edit_shown, box: *const c.blk_next_edit_box, y: f32) !void {
        const model = code.data.model;
        var room: [from_right.len + guess_bytes_max]u8 = undefined;
        if (box.text_bytes > guess_bytes_max) return;
        @memcpy(room[0..from_right.len], from_right);
        const bytes = room[from_right.len..][0..box.text_bytes];
        const is_to_left = box.kind == c.BLK_BOX_TEXT_FROM_RIGHT or box.kind == c.BLK_BOX_TEXT_OLD_FROM_RIGHT;
        var parts: [parts_max]gpuzi.Text.Part = undefined;
        var count: usize = 0;
        if (box.kind == c.BLK_BOX_TEXT or box.kind == c.BLK_BOX_TEXT_FROM_RIGHT) {
            @memcpy(bytes, shown.text[box.text..][0..box.text_bytes]);
            var start: u32 = 0;
            const colours = if (box.colours_count > 0) shown.colours[box.colours_first..][0..box.colours_count] else &.{};
            for (colours) |one| {
                const end = @min(one.end -| box.text, box.text_bytes);
                if (end <= start) continue;
                if (count == parts.len) break;
                parts[count] = .{ .start = start, .end = end, .color = look.color_of(model.type_name(one.type)) };
                count += 1;
                start = end;
            }
        } else {
            var read: u64 = 0;
            const text = c.blk_document_text(model.document);
            if (c.blk_text_read(text, box.text, bytes.ptr, bytes.len, &read) != c.BLK_OK) return;
            // It may be a blank.
            std.mem.replaceScalar(u8, bytes, '\t', ' ');
        }
        if (is_to_left) {
            for (parts[0..count]) |*part| {
                part.start += from_right.len;
                part.end += from_right.len;
            }
            const corner: [2]f32 = .{ gutter + @as(f32, @floatFromInt(box.left)), y };
            return add_text_to_left(builder, corner, @floatFromInt(box.width), room[0 .. from_right.len + bytes.len], parts[0..count]);
        }
        try builder.leaf(.{
            .style = .{ .position = .absolute, .inset = .{
                .left = .{ .points = gutter + @as(f32, @floatFromInt(box.left)) },
                .top = .{ .points = y },
            } },
            .text = .{ .bytes = bytes, .style = text_style(ink), .parts = parts[0..count] },
        });
    }

    fn add_guess_box(builder: *gpuzi.Builder, box: *const c.blk_next_edit_box, y: f32) !void {
        const width: f32 = @floatFromInt(box.width);
        const place: gpuzi.Style = .{
            .position = .absolute,
            .inset = .{
                .left = .{ .points = gutter + @as(f32, @floatFromInt(box.left)) },
                .top = .{ .points = y },
            },
            .width = .{ .points = if (box.kind == c.BLK_BOX_PLACE) 2 else width },
            .height = .{ .points = @floatFromInt(box.height) },
        };
        switch (box.kind) {
            c.BLK_BOX_OLD => try builder.leaf(.{ .fill = look.old_color, .radius = 3, .style = place }),
            c.BLK_BOX_OLD_LETTERS => try builder.leaf(.{ .fill = look.old_letters_color, .style = place }),
            c.BLK_BOX_NEW => try builder.leaf(.{ .fill = look.new_color, .radius = 3, .style = place }),
            c.BLK_BOX_NEW_LETTERS => try builder.leaf(.{ .fill = look.new_letters_color, .style = place }),
            c.BLK_BOX_COVER => try builder.leaf(.{ .fill = look.base, .style = place }),
            c.BLK_BOX_ARROW, c.BLK_BOX_ARROW_FROM_RIGHT => try builder.leaf(.{
                .style = place,
                .text = .{
                    .bytes = if (box.kind == c.BLK_BOX_ARROW) "→" else "←",
                    .style = text_style(look.accent),
                },
            }),
            c.BLK_BOX_FAR => try builder.leaf(.{
                .fill = look.panel,
                .radius = 4,
                .border_width = 1,
                .border_color = look.accent,
                .style = place,
            }),
            else => try builder.leaf(.{ .fill = look.accent, .style = place }),
        }
    }

    /// Beside the numbers: the line that changes, or where it is if it is out of the screen.
    fn add_guess_sign(code: *const Code, builder: *gpuzi.Builder, shown: *const c.blk_next_edit_shown, scroll: f64, height: f32) !void {
        const sign: []const u8, const y: f32 = switch (shown.side) {
            c.BLK_SIDE_ABOVE => .{ "↑", 0 },
            c.BLK_SIDE_BELOW => .{ "↓", height - row_height },
            else => .{ "→", @floatCast(@as(f64, @floatFromInt(code.data.model.box_of(code.line_start(shown.line)).top)) - scroll) },
        };
        try builder.leaf(.{
            .style = .{ .position = .absolute, .inset = .{ .left = .{ .points = sign_left }, .top = .{ .points = y } } },
            .text = .{ .bytes = sign, .style = text_style(look.accent) },
        });
    }

    /// Below the cursor, or above it if it does not fit there.
    fn add_popup(code: *const Code, context: *const Context, builder: *gpuzi.Builder, size: [2]f32) !void {
        const model = code.data.model;
        const high = Popup.height(model);
        if (high == 0) return;
        const scroll = context.scroll_of(code.list_key()) orelse return;
        const is_words = !model.help.is_open();
        const box = model.box_of(if (is_words) model.help.words_place else model.selected()[0].cursor);
        const top: f32 = @floatCast(@as(f64, @floatFromInt(box.top)) - scroll[1]);
        if (top < 0 or top >= size[1]) return;
        const below = top + row_height;
        const fits = below + high <= size[1] or top < high;
        try builder.leaf(.{
            .style = .{ .position = .absolute, .inset = .{
                .left = .{ .points = gutter + @as(f32, @floatFromInt(box.left)) },
                .top = .{ .points = if (fits) below else top - high },
            } },
            .view = code.state.popup.view(),
            .floats = true,
        });
    }

    /// Above the line of the cursor, where the proposals do not go.
    fn add_arguments(code: *const Code, context: *const Context, builder: *gpuzi.Builder) !void {
        const model = code.data.model;
        const arguments = &model.help.arguments;
        const state = arguments.state();
        if (state.count == 0 or state.active >= arguments.ends.items.len) return;
        const scroll = context.scroll_of(code.list_key()) orelse return;
        const box = model.box_of(model.selected()[0].cursor);
        const top: f32 = @floatCast(@as(f64, @floatFromInt(box.top)) - scroll[1]);
        const high = row_height + 8;
        const is_above = top >= high;
        // Without room above there is only one place, and it is for the proposals.
        if (!is_above and model.help.is_open()) return;
        try builder.open(.{
            .fill = look.panel,
            .radius = 6,
            .border_width = 1,
            .border_color = look.border,
            .floats = true,
            .style = .{
                .position = .absolute,
                .direction = .row,
                .gap = 12,
                .padding = .all(4),
                .inset = .{
                    .left = .{ .points = gutter + @as(f32, @floatFromInt(box.left)) },
                    .top = .{ .points = if (is_above) top - high else top + row_height },
                },
            },
        });
        if (state.count > 1) {
            var room: [32]u8 = undefined;
            const which = std.fmt.bufPrint(&room, "{d}/{d}", .{ state.active + 1, state.count }) catch "";
            try builder.leaf(.{ .text = .{ .bytes = which, .style = text_style(quiet) } });
        }
        const now = arguments.now;
        const has_part = state.active == arguments.best and now[1] > now[0];
        const part: gpuzi.Text.Part = .{ .start = now[0], .end = now[1], .color = look.accent };
        try builder.leaf(.{ .text = .{
            .bytes = arguments.way(state.active),
            .style = text_style(ink),
            .parts = if (has_part) &.{part} else &.{},
        } });
        builder.close();
    }

    /// A text that nobody sees, to know how wide a letter is.
    fn add_ruler(builder: *gpuzi.Builder) !void {
        try builder.leaf(.{
            .key = ruler_key,
            .opacity = 0,
            .style = .{ .position = .absolute },
            .keys = &.{ .measures_size = true },
            .text = .{ .bytes = &ruler, .style = text_style(ink) },
        });
    }
};

/// The cursor of Vim, which may be over a letter.
const Caret = struct { place: u64, box: c.blk_view_box, shape: u32, mode: u32 };

/// What goes before letters that the view put from right to left. A text of gpuzi has no direction: it
/// looks for its first strong letter, so a bracket alone would go to the right, and its own side would
/// be painted. A mark that goes to the left, and an order to do the same with all that comes after it,
/// say it. Nobody sees them.
const from_right = "\u{200F}\u{202E}";
/// Bytes of letters that are joined, as the ones of a word in Arabic.
const joined_max = 256;

/// A row of a frame. Letters of ASCII go together in one text, and each other one has its own place.
const Row = struct {
    model: *Model,
    frame: *const c.blk_frame,
    letter: f32,
    index: u32 = 0,
    letters: []const c.blk_row_letter = &.{},
    /// In the order of the text. None in a row whose letters all go to the right.
    runs: []const c.blk_row_run = &.{},
    guides: []const c.blk_guide = &.{},
    /// Null for a line that stays at the top.
    context: ?*const gpuzi.Context(Code) = null,
    hover_row: ?u32 = null,
    caret: ?Caret = null,
    marks: []const vim_zig.Mark = &.{},
    /// What an input method is writing at the cursor.
    composed: ?@typeInfo(@typeInfo(@TypeOf(gpuzi.Builder.composed)).@"fn".return_type.?).optional.child = null,

    fn own(row: *const Row) c.blk_frame_row {
        return row.frame.rows[row.index];
    }

    fn put_letters(row: *Row, kept: anytype) void {
        row.letters = kept.room.items;
        row.runs = kept.runs.items;
    }

    fn is_ordered(row: *const Row) bool {
        return row.own().flags & c.BLK_FRAME_ROW_IS_ORDERED != 0;
    }

    fn is_from_right(row: *const Row) bool {
        return row.own().flags & c.BLK_FRAME_ROW_FROM_RIGHT != 0;
    }

    fn text(row: *const Row) []const u8 {
        return row.frame.text[row.own().text..][0..row.own().bytes];
    }

    fn add(row: *const Row, builder: *gpuzi.Builder, key: u64) !void {
        const number_of = row.own().row;
        try builder.open(.{
            .key = key,
            .style = .{ .height = .{ .points = row_height } },
            .keys = if (row.context) |context| &.{ .on_hover = context.on_hover(.over_row, number_of) } else &.{},
        });
        if (row.own().row_in_line == 0) {
            var room: [16]u8 = undefined;
            const number = std.fmt.bufPrint(&room, "{d: >5}", .{row.own().line + 1}) catch unreachable;
            try add_text(builder, 0, number, &.{}, quiet);
            if (row.model.fold_at(row.own().line)) |fold| {
                const arrow = if (fold.is_collapsed == 1) "›" else "⌄";
                try add_text(builder, arrow_left, arrow, &.{}, if (fold.is_collapsed == 1) ink else quiet);
            }
        }
        try row.add_guides(builder);
        try row.add_marks(builder);
        try row.add_marks_of_vim(builder);
        try row.add_selections(builder);
        try row.add_caret(builder);
        try row.add_letters(builder);
        try row.add_problems(builder);
        for (row.frame.cursors[0..row.frame.cursors_count]) |cursor| {
            if (cursor.row != row.index) continue;
            if (row.caret) |caret| {
                const is_own = cursor.selection == 0 or caret.mode == c.BLK_VIM_VISUAL_BLOCK;
                const is_typing = caret.shape == c.BLK_VIM_CURSOR_BAR;
                if (is_own and !(is_typing and row.composed != null)) continue;
            }
            const x = row.caret_x(cursor.at);
            const is_composing = cursor.selection == 0 and row.composed != null;
            if (is_composing) try row.add_composed(builder, x) else try add_box(builder, x, 2, look.caret_color);
        }
        if (row.hover_row == number_of) try row.add_names(builder);
        builder.close();
    }

    fn add_marks_of_vim(row: *const Row, builder: *gpuzi.Builder) !void {
        for (row.marks) |mark| {
            const number = row.own().row;
            if (number < mark.row_first or number > mark.row_last) continue;
            if (row.is_ordered()) {
                const start = row.model.row_start(row.own());
                const from = @min(mark.start -| start, row.own().bytes);
                const to = @min(mark.end -| start, row.own().bytes);
                var places = row.places_of(@intCast(from), @intCast(to));
                const color = if (mark.is_current) look.current_color else look.match_color;
                while (places.next()) |one| {
                    if (one[1] > one[0]) try add_box(builder, one[0], one[1] - one[0], color);
                }
                continue;
            }
            const start = if (number == mark.row_first) mark.left else Model.pixels(row.own().start_width);
            const end = if (number == mark.row_last) mark.right else Model.pixels(row.own().width);
            const color = if (mark.is_current) look.current_color else look.match_color;
            if (end > start) try add_box(builder, start, end - start, color);
        }
    }

    fn add_caret(row: *const Row, builder: *gpuzi.Builder) !void {
        const caret = row.caret orelse return;
        if (caret.box.row != row.own().row or row.context == null) return;
        var left: f32 = @floatFromInt(caret.box.left);
        var width = row.width_at(left);
        if (row.is_ordered()) {
            const at: u32 = @intCast(@min(caret.place -| row.model.row_start(row.own()), row.own().bytes));
            const is_bar = caret.shape == c.BLK_VIM_CURSOR_BAR;
            width = row.letter;
            // One as wide as a letter goes over it, and not from the side where it starts.
            if (is_bar) left = row.caret_x(at) else if (at < row.own().bytes) {
                const over = row.letters[row.letter_at(at)];
                left = Model.pixels(over.left);
                width = @max(Model.pixels(over.right) - left, row.letter / 2);
            } else if (row.is_from_right()) left -= width;
        }
        switch (caret.shape) {
            c.BLK_VIM_CURSOR_BAR => if (row.composed == null) try add_box(builder, left, 2, look.caret_color),
            c.BLK_VIM_CURSOR_BLOCK => try add_box(builder, left, width, look.caret_block_color),
            c.BLK_VIM_CURSOR_HIDDEN => {},
            else => try add_low_box(builder, left, width, if (caret.shape == c.BLK_VIM_CURSOR_HALF) row_height / 2 else 3),
        }
    }

    /// Of the letter that starts there. After the last one it is the usual one.
    fn width_at(row: *const Row, left: f32) f32 {
        for (row.letters) |one| {
            if (@abs(Model.pixels(one.left) - left) >= 1) continue;
            return @max(Model.pixels(one.right) - left, row.letter / 2);
        }
        return row.letter;
    }

    /// Boxes that nobody sees, which say when the mouse comes over a name.
    fn add_names(row: *const Row, builder: *gpuzi.Builder) !void {
        const letters = row.text();
        const context = row.context orelse return;
        var at: u32 = 0;
        for (0..names_max) |_| {
            while (at < letters.len and !guess_zig.is_of_name(letters[at])) at += 1;
            const start = at;
            while (at < letters.len and guess_zig.is_of_name(letters[at])) at += 1;
            if (start == at) return;
            var places = row.places_of(start, at);
            while (places.next()) |one| {
                const x: u32 = @intFromFloat(one[0]);
                try builder.leaf(.{
                    .key = name_key | @as(u64, row.own().row) << 24 | (x & 0xFF_FFFF),
                    .keys = &.{ .on_hover = context.on_hover(.over_word, x) },
                    .style = .{
                        .position = .absolute,
                        .inset = .{ .left = .{ .points = gutter + one[0] }, .top = .{ .points = 0 } },
                        .width = .{ .points = one[1] - one[0] },
                        .height = .{ .points = row_height },
                    },
                });
            }
        }
    }

    /// Over the letters that are after it, which are still there.
    fn add_composed(row: *const Row, builder: *gpuzi.Builder, x: f32) !void {
        const composed = row.composed.?;
        try builder.open(.{ .fill = look.border, .style = .{
            .position = .absolute,
            .inset = .{ .left = .{ .points = gutter + x }, .top = .{ .points = 0 } },
            .height = .{ .points = row_height },
        } });
        try builder.leaf(.{ .text = .{ .bytes = composed.text, .style = text_style(look.accent) } });
        builder.close();
    }

    fn add_guides(row: *const Row, builder: *gpuzi.Builder) !void {
        for (row.guides) |guide| {
            const is_down = guide.kind == c.BLK_GUIDE_INDENT or guide.kind == c.BLK_GUIDE_PAIR;
            if (guide.row != row.own().row or !is_down) continue;
            const color = if (guide.is_active == 1) look.guide_active_color else look.guide_color;
            try add_box(builder, Model.pixels(guide.x), 1, color);
        }
    }

    fn add_selections(row: *const Row, builder: *gpuzi.Builder) !void {
        for (row.frame.selections[0..row.frame.selections_count]) |one| {
            if (one.row != row.index) continue;
            // The line break is selected too, which is where the line ends.
            const more = if (one.row_flags & c.BLK_ROW_ENDS == 0) row.letter else 0;
            const is_apart = row.is_ordered();
            var places = row.places_of(one.range.start, one.range.end);
            while (places.next()) |place| {
                const end = if (is_apart) place[1] else place[1] + more;
                if (end > place[0]) try add_box(builder, place[0], end - place[0], look.selection_color);
            }
            if (!is_apart or more == 0) continue;
            const own_row = row.own();
            const x = if (row.is_from_right()) Model.pixels(own_row.start_width) - more else Model.pixels(own_row.width);
            try add_box(builder, x, more, look.selection_color);
        }
    }

    /// What find found, behind the letters.
    fn add_marks(row: *const Row, builder: *gpuzi.Builder) !void {
        const own_row = row.own();
        const marks = row.frame.decorations[own_row.decorations..][0..own_row.decorations_count];
        for (marks) |one| {
            const color = switch (one.decoration.look) {
                find_zig.look_match => look.match_color,
                find_zig.look_current => look.current_color,
                find_zig.look_scope => look.scope_color,
                model_zig.look_match => look.pair_color,
                else => continue,
            };
            var places = row.places_of(one.range.start, one.range.end);
            while (places.next()) |place| {
                if (place[1] > place[0]) try add_box(builder, place[0], place[1] - place[0], color);
            }
        }
    }

    /// A line under what is wrong.
    fn add_problems(row: *const Row, builder: *gpuzi.Builder) !void {
        const own_row = row.own();
        const marks = row.frame.decorations[own_row.decorations..][0..own_row.decorations_count];
        for (marks) |one| {
            const color = switch (one.decoration.look) {
                help_zig.look_error => look.error_color,
                help_zig.look_warning => look.warning_color,
                else => continue,
            };
            var places = row.places_of(one.range.start, one.range.end);
            while (places.next()) |place| try builder.leaf(.{ .fill = color, .style = .{
                .position = .absolute,
                .inset = .{ .left = .{ .points = gutter + place[0] }, .top = .{ .points = row_height - 3 } },
                .width = .{ .points = @max(place[1] - place[0], row.letter / 2) },
                .height = .{ .points = 2 },
            } });
        }
    }

    fn add_letters(row: *const Row, builder: *gpuzi.Builder) !void {
        var piece: u32 = 0;
        if (row.runs.len == 0) return row.add_to_right(builder, 0, row.own().bytes, &piece);
        for (row.runs) |run| {
            const range = run.range;
            if (run.level % 2 == 0) {
                try row.add_to_right(builder, range.start, range.end, &piece);
            } else try row.add_to_left(builder, range.start, range.end, &piece);
        }
    }

    /// Each letter has its own place here too, but the ones that change beside others: a word of them
    /// goes whole to the font, against the side where it starts.
    fn add_to_left(row: *const Row, builder: *gpuzi.Builder, start: u32, stop: u32, piece: *u32) !void {
        const letters = row.text();
        var parts: [parts_max]gpuzi.Text.Part = undefined;
        var room: [from_right.len + joined_max]u8 = undefined;
        @memcpy(room[0..from_right.len], from_right);
        const hole = row.room_at();
        var at = start;
        while (at < stop) {
            const first = at;
            at = row.letter_end(at);
            while (at < stop and at != hole and changes_beside(letters[first..]) and changes_beside(letters[at..])) {
                const next = row.letter_end(at);
                if (next - first > joined_max) break;
                at = next;
            }
            if (at - first > joined_max or letters[first] == '\t' or letters[first] == ' ') continue;
            var places = row.places_of(first, at);
            const place = places.next() orelse continue;
            const count = row.parts_of(first, at, piece, &parts);
            for (parts[0..count]) |*part| {
                part.start += from_right.len;
                part.end += from_right.len;
            }
            @memcpy(room[from_right.len..][0 .. at - first], letters[first..at]);
            try add_text_to_left(builder, .{ gutter + place[0], 0 }, place[1] - place[0], room[0 .. from_right.len + at - first], parts[0..count]);
        }
    }

    /// Whether a text starts with a letter that has another form beside others, as in Arabic.
    fn changes_beside(letters: []const u8) bool {
        const size = std.unicode.utf8ByteSequenceLength(letters[0]) catch return false;
        if (size > letters.len) return false;
        return switch (std.unicode.utf8Decode(letters[0..size]) catch return false) {
            // Arabic, Syriac, N'Ko, Mandaic and the rest of Arabic, without the signs and the digits.
            0x620...0x65F, 0x66E...0x6D3, 0x6D5...0x6EF, 0x6FA...0x6FF => true,
            0x710...0x77F, 0x7CA...0x7F5, 0x840...0x85B, 0x860...0x8FF => true,
            0xFB50...0xFDFF, 0xFE70...0xFEFC, 0x200D => true,
            else => false,
        };
    }

    fn add_to_right(row: *const Row, builder: *gpuzi.Builder, start: u32, stop: u32, piece: *u32) !void {
        const letters = row.text();
        var run_start = start;
        var parts: [parts_max]gpuzi.Text.Part = undefined;
        const room = row.room_at();
        while (run_start < stop) {
            var end = run_start;
            while (end < stop and is_plain(letters, end) and (end != room or end == run_start)) end += 1;
            // A tab, or a letter with all that is joined to it.
            if (end == run_start) end = row.letter_end(end);
            if (letters[run_start] != '\t') {
                const count = row.parts_of(run_start, end, piece, &parts);
                try add_text(builder, gutter + row.x_of(run_start), letters[run_start..end], parts[0..count], ink);
            }
            run_start = end;
        }
    }

    /// Whether it is a letter of ASCII with nothing joined to it, which goes with the ones beside it.
    fn is_plain(letters: []const u8, at: u32) bool {
        if (letters[at] == '\t' or letters[at] >= 0x80) return false;
        return at + 1 == letters.len or letters[at + 1] < 0x80;
    }

    fn letter_end(row: *const Row, at: u32) u32 {
        return row.letters[row.letter_at(at)].range.end;
    }

    /// The colours of some letters. The ones of a row are asked for in the order of the text.
    fn parts_of(row: *const Row, start: u32, end: u32, piece: *u32, room: *[parts_max]gpuzi.Text.Part) usize {
        std.debug.assert(start < end);
        const pieces = row.frame.pieces[row.own().pieces..][0..row.own().pieces_count];
        var count: usize = 0;
        while (piece.* < pieces.len and count < room.len) {
            const one = pieces[piece.*];
            if (one.range.start >= end) break;
            const from = @max(one.range.start, start);
            const to = @min(one.range.end, end);
            const color = row.color_of(one);
            const before = if (count > 0) &room[count - 1] else null;
            const is_joined = before != null and before.?.end == from - start and
                std.meta.eql(before.?.color, @as(@TypeOf(before.?.color), color));
            // The colour of the whole text needs no part, and the same one goes on.
            if (from < to and is_joined) {
                before.?.end = to - start;
            } else if (from < to and !std.meta.eql(color, ink)) {
                room[count] = .{
                    .start = from - start,
                    .end = to - start,
                    .color = color,
                };
                count += 1;
            }
            // The rest of it is in the next run.
            if (one.range.end > end) break;
            piece.* += 1;
        }
        return count;
    }

    fn color_of(row: *const Row, piece: c.blk_row_piece) gpuzi.Color {
        for (row.frame.looks[piece.looks..][0..piece.looks_count]) |one| {
            if (one >= model_zig.look_pair and one - model_zig.look_pair < look.pair_colors.len) {
                return look.pair_colors[one - model_zig.look_pair];
            }
        }
        return look.color_of(row.model.type_name(piece.token));
    }

    fn x_of(row: *const Row, at: u32) f32 {
        if (at >= row.own().bytes) return Model.pixels(row.own().width);
        return Model.pixels(row.letters[row.letter_at(at)].left);
    }

    /// The byte that the room for the letters of a suggestion goes before, if the row has it.
    fn room_at(row: *const Row) ?u32 {
        if (row.model.guess.room == null) return null;
        for (row.letters) |one| if (one.range.start == one.range.end) return one.range.start;
        return null;
    }

    /// The places of some letters: more than one if they go to both sides.
    const Places = struct {
        letters: []const c.blk_row_letter,
        at: usize = 0,
        end: u32,
        /// In a row whose letters all go to the right.
        whole: ?[2]f32 = null,

        fn next(places: *Places) ?[2]f32 {
            if (places.whole) |whole| {
                places.whole = null;
                return whole;
            }
            if (places.at >= places.letters.len or places.letters[places.at].range.start >= places.end) return null;
            var left = places.letters[places.at].left;
            var right = places.letters[places.at].right;
            places.at += 1;
            while (places.at < places.letters.len) : (places.at += 1) {
                const one = places.letters[places.at];
                if (one.range.start >= places.end) break;
                if (one.left == right) right = one.right else if (one.right == left) left = one.left else break;
            }
            return .{ Model.pixels(left), Model.pixels(right) };
        }
    };

    fn places_of(row: *const Row, start: u32, end: u32) Places {
        if (!row.is_ordered()) return .{ .letters = &.{}, .end = end, .whole = .{ row.x_of(start), row.x_of(end) } };
        if (start >= end or start >= row.own().bytes) {
            const x = row.caret_in_order(@min(start, row.own().bytes));
            return .{ .letters = &.{}, .end = end, .whole = .{ x, x } };
        }
        return .{ .letters = row.letters, .at = row.letter_at(start), .end = end };
    }

    /// Where a cursor is in a row that goes to both sides. Where they meet only the view knows it. At a
    /// side of the row it would speak of the row beside.
    fn caret_in_order(row: *const Row, at: u32) f32 {
        const own_row = row.own();
        const side = Model.pixels(own_row.width);
        var x = side;
        if (row.runs.len > 0 and at > 0 and at < own_row.bytes) {
            x = @floatFromInt(row.model.box_of(row.model.row_start(own_row) + at).left);
        } else if (row.runs.len > 0) {
            const is_start = at == 0;
            const run = row.runs[if (is_start) 0 else row.runs.len - 1];
            x = Model.pixels(if ((run.level % 2 == 1) == is_start) run.right else run.left);
        }
        // The start of a line from right to left is the side of the window, where it would not be seen.
        return if (row.is_from_right() and x >= side) side - 2 else x;
    }

    /// Where a cursor is: before that room, and not after it.
    fn caret_x(row: *const Row, at: u32) f32 {
        if (row.is_ordered()) return row.caret_in_order(at);
        if (row.room_at() != at) return row.x_of(at);
        for (row.letters) |one| if (one.range.start == at) return Model.pixels(one.left);
        return row.x_of(at);
    }

    /// The letter that has a byte of the row.
    fn letter_at(row: *const Row, at: u32) usize {
        std.debug.assert(at < row.own().bytes);
        var low: usize = 0;
        var high = row.letters.len;
        while (high - low > 1) {
            const middle = low + (high - low) / 2;
            if (row.letters[middle].range.start <= at) low = middle else high = middle;
        }
        return low;
    }
};

fn add_text(
    builder: *gpuzi.Builder,
    x: f32,
    bytes: []const u8,
    parts: []const gpuzi.Text.Part,
    color: gpuzi.Color,
) !void {
    try builder.leaf(.{
        .style = .{ .position = .absolute, .inset = .{ .left = .{ .points = x } } },
        .text = .{ .bytes = bytes, .style = text_style(color), .parts = parts },
    });
}

/// Letters that start with `from_right`, in a place that they may not fill.
fn add_text_to_left(
    builder: *gpuzi.Builder,
    corner: [2]f32,
    width: f32,
    bytes: []const u8,
    parts: []const gpuzi.Text.Part,
) !void {
    try builder.leaf(.{
        .style = .{
            .position = .absolute,
            .inset = .{ .left = .{ .points = corner[0] }, .top = .{ .points = corner[1] } },
            .width = .{ .points = width },
        },
        .text = .{ .bytes = bytes, .style = text_style(ink), .parts = parts },
    });
}

fn add_low_box(builder: *gpuzi.Builder, x: f32, width: f32, height: f32) !void {
    try builder.leaf(.{ .fill = look.caret_block_color, .style = .{
        .position = .absolute,
        .inset = .{ .left = .{ .points = gutter + x }, .top = .{ .points = row_height - height } },
        .width = .{ .points = width },
        .height = .{ .points = height },
    } });
}

fn add_box(builder: *gpuzi.Builder, x: f32, width: f32, color: gpuzi.Color) !void {
    try builder.leaf(.{ .fill = color, .style = .{
        .position = .absolute,
        .inset = .{ .left = .{ .points = gutter + x }, .top = .{ .points = 0 } },
        .width = .{ .points = width },
        .height = .{ .points = row_height },
    } });
}

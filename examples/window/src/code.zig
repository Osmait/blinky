//! The view of the text: its rows, its cursors, its folds, the keyboard and the mouse.
const std = @import("std");
const gpuzi = @import("gpuzi");
const c = @import("blinky");
const action_zig = @import("action.zig");
const Action = action_zig.Action;
const find_zig = @import("find.zig");
const look = @import("look.zig");
const help_zig = @import("help.zig");
const Files = @import("files.zig").Files;
const Model = @import("model.zig").Model;
const Popup = @import("popup.zig").Popup;
const row_height = @import("model.zig").row_height;
const ink = look.ink;
const quiet = look.quiet;
const text_style = look.text_style;

pub const gutter = 64;
/// Where the arrow of a fold is, before the letters.
const arrow_left = 48;
const ruler_letters = 100;
const ruler: [ruler_letters]u8 = @splat('0');
const parts_max = 256;
/// Between the presses of a double click.
const click_ns = 500 * std.time.ns_per_ms;
/// After a letter, before asking for proposals: as Monaco.
const quick_ns = 10 * std.time.ns_per_ms;

pub const Code = struct {
    const Context = gpuzi.Context(Code);
    /// Of the first file. Each one has its own, so gpuzi knows that it is another list.
    const list_key_first: u64 = 1 << 40;
    const ruler_key = 2;
    const rows_key = 16;

    state: State,
    data: struct { model: *Model },

    const State = struct {
        popup: gpuzi.Entity(Popup),
        edits: u32 = 0,
        /// The last press of the button: a second one soon after it, in the same place, is of a
        /// word, and a third one of a line.
        press_ns: u64 = 0,
        press_place: u64 = 0,
        presses: u32 = 0,
        /// The text or the cursors changed.
        on_change: ?gpuzi.Handler = null,
        /// An action of the page, such as closing the box of find.
        on_ask: ?gpuzi.HandlerOf(Action) = null,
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

    fn do(code: *Code, context: *Context, kind: u32, how: Model.How) void {
        const content = code.data.model.document_info().content;
        _ = code.data.model.run(kind, how);
        code.data.model.find.follow(code.data.model.document_info().content != content);
        code.changed(context);
    }

    /// Something changed the text, the cursors or the folds.
    pub fn changed(code: *Code, context: *Context) void {
        code.data.model.help.follow(code.data.model);
        if (code.data.model.help.completion_state().is_quick == 1) {
            // Without a timer free, somebody asks with the keys.
            _ = context.timers().after(context.on(.tick), quick_ns) catch {};
        }
        code.reveal(context);
        code.redraw(context);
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
        const wanted = if (row + half < first) row -| half else if (row > first + rows + half) row + half else row;
        context.reveal_row(code.list_key(), @min(wanted, last));
    }

    pub fn tick(code: *Code, context: *Context) void {
        if (code.data.model.help.tick(code.data.model)) {
            _ = context.timers().after(context.on(.tick), quick_ns) catch {};
        }
        code.redraw(context);
    }

    /// Another file.
    pub fn show(code: *Code, model: *Model, context: *Context) void {
        // Without the size of the window nobody knows in which row its cursor is.
        model.resize_as(code.data.model);
        code.data.model = model;
        code.state.presses = 0;
        if (context.lease(code.state.popup)) |lease| {
            defer lease.release();
            lease.value.data.model = model;
        }
        code.changed(context);
    }

    /// The servers said something.
    pub fn hear(code: *Code, listen_to: *Files, context: *Context) void {
        const before = code.data.model.selected()[0];
        listen_to.listen();
        // It may have gone to a definition.
        if (std.meta.eql(before, code.data.model.selected()[0])) code.redraw(context) else code.changed(context);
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
                .down => c.BLK_COMPLETION_NEXT,
                .up => c.BLK_COMPLETION_PREVIOUS,
                .page_down => c.BLK_COMPLETION_LAST,
                .page_up => c.BLK_COMPLETION_FIRST,
                else => null,
            };
            if (go) |where| {
                _ = c.blk_completion_select(model.help.completion, where);
                code.redraw(context);
                return true;
            }
            const accepts = action == .tab or (action == .enter and state.is_enter == 1);
            if (accepts and state.selected != c.BLK_COMPLETION_NONE) {
                code.choose(context, state.selected);
                return true;
            }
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

    fn go_to(code: *Code, context: *Context, place: u64) void {
        code.do(context, c.BLK_DO_MOVE_TO, .{ .place = place });
    }

    fn redraw(code: *Code, context: *Context) void {
        code.state.edits +%= 1;
        context.notify();
        if (code.state.on_change) |handler| context.tell(handler);
    }

    /// What is open goes first, as in Monaco: the box of find, the other cursors, the selection.
    fn escape(code: *Code, context: *Context) void {
        const model = code.data.model;
        if (model.help.is_open()) {
            c.blk_completion_cancel(model.help.completion);
            code.redraw(context);
        } else if (model.help.words.items.len > 0) {
            model.help.words.clearRetainingCapacity();
            code.redraw(context);
        } else if (model.find.is_open) {
            if (code.state.on_ask) |handler| context.tell(handler.with(.escape));
        } else if (model.selected().len > 1) {
            code.do(context, c.BLK_DO_ONE_CURSOR, .{});
        } else code.do(context, c.BLK_DO_CANCEL, .{});
    }

    pub fn act(code: *Code, context: *Context, action: Action) void {
        if (code.is_for_proposals(context, action)) return;
        if (action_zig.command_of(action)) |command| {
            var how = command[1];
            const moves = @backingInt(action) <= @backingInt(Action.word_right);
            if (moves and context.modifiers().shift) how.flags |= c.BLK_HOW_SELECTING;
            return code.do(context, command[0], how);
        }
        switch (action) {
            .copy, .cut => {
                const text = code.data.model.copy() orelse {
                    std.log.warn("nothing was copied: it is too long", .{});
                    return;
                };
                context.copy(text);
                if (action == .cut) code.do(context, c.BLK_DO_CUT, .{});
            },
            .paste => context.ask_paste(context.on(.pasted)),
            .escape => code.escape(context),
            .propose => {
                code.data.model.help.invoke(code.data.model);
                code.redraw(context);
            },
            .show_words, .definition => {
                const help = &code.data.model.help;
                const place = code.data.model.selected()[0].cursor;
                const is_asked = if (action == .definition) help.ask_definition(place) else help.ask_words(place);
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
                if (code.data.model.fold(kind)) code.changed(context);
            },
            else => if (code.state.on_ask) |handler| context.tell(handler.with(action)),
        }
    }

    pub fn pasted(code: *Code, context: *Context, answer: gpuzi.PasteAnswer) void {
        if (answer != .pasted) return;
        _ = code.data.model.paste(context.told());
        code.data.model.find.follow(true);
        code.changed(context);
    }

    pub fn write(code: *Code, context: *Context, typed: gpuzi.Typed) void {
        var room: [gpuzi.Typed.size_max]u8 = undefined;
        code.do(context, c.BLK_DO_TYPE, .{ .flags = c.BLK_HOW_KEYBOARD, .text = typed.slice(&room) });
    }

    pub fn point(code: *Code, context: *Context, dragged: gpuzi.Dragged) void {
        if (dragged.what == .release) return;
        const size = context.size_of(code.list_key()) orelse return;
        const scroll = context.scroll_of(code.list_key()) orelse return;
        const x = dragged.fraction_x() * size[0];
        const y = scroll[1] + dragged.fraction_y() * size[1];
        const hit = code.data.model.hit(x - gutter, y);
        const is_drag = dragged.what == .drag;
        if (!is_drag) {
            if (x >= arrow_left and x < gutter and code.data.model.press_fold(hit.line)) {
                return code.redraw(context);
            }
            // The numbers of the lines select them whole.
            if (x < arrow_left) code.state.presses = 3 else code.count_press(context, hit.place);
        }
        const modifiers = context.modifiers();
        if (!is_drag and modifiers.ctrl) {
            code.go_to(context, hit.place);
            _ = code.data.model.help.ask_definition(hit.place);
            return;
        }
        const kind = kind_of_press(code.state.presses, is_drag, modifiers.alt);
        const selecting: u32 = if (is_drag or modifiers.shift) c.BLK_HOW_SELECTING else 0;
        code.do(context, kind, .{ .flags = selecting, .place = hit.place, .aside = hit.aside });
    }

    fn count_press(code: *Code, context: *Context, place: u64) void {
        const now = context.now_ns();
        const is_again = now -| code.state.press_ns < click_ns and code.state.press_place == place;
        code.state.presses = if (is_again) code.state.presses % 3 + 1 else 1;
        code.state.press_ns = now;
        code.state.press_place = place;
    }

    /// With alt, only the last cursor changes.
    fn kind_of_press(presses: u32, is_drag: bool, is_last: bool) u32 {
        return switch (presses) {
            2 => if (is_last) c.BLK_DO_LAST_WORD_SELECT else c.BLK_DO_WORD_SELECT,
            3 => if (is_last) c.BLK_DO_LAST_LINE_SELECT else c.BLK_DO_LINE_SELECT,
            else => if (is_drag)
                c.BLK_DO_LAST_MOVE_TO
            else if (is_last) c.BLK_DO_CREATE_CURSOR else c.BLK_DO_MOVE_TO,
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
        if (model.find.step()) context.next_frame();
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
        // The list describes some rows more than the ones that are seen, so there may be two
        // screens.
        var next: u32 = @intCast(range.first);
        while (next < range.end) {
            const frame = model.frame(next) orelse break;
            var row: Row = .{ .model = model, .frame = &frame, .letter = letter };
            const start = next;
            for (frame.rows[0..frame.rows_count], 0..) |*one, index| {
                if (one.row < start or one.row != next or one.row >= range.end) continue;
                row.index = @intCast(index);
                row.letters = model.letters_of(one.*) orelse break;
                try row.add(builder, rows_key + one.row);
                next += 1;
            }
            if (frame.is_late != 0) context.next_frame();
            if (next == start) break;
        }
        // The rows that are gone since the list was asked.
        while (next < range.end) : (next += 1) {
            try builder.leaf(.{ .key = rows_key + next, .style = .{ .height = .{ .points = row_height } } });
            context.next_frame();
        }
        builder.close();
        if (is_ready) try code.add_popup(context, builder, size);
        builder.close();
    }

    /// Below the cursor, or above it if it does not fit there.
    fn add_popup(code: *const Code, context: *const Context, builder: *gpuzi.Builder, size: [2]f32) !void {
        const model = code.data.model;
        const high = Popup.height(model);
        if (high == 0) return;
        const scroll = context.scroll_of(code.list_key()) orelse return;
        const box = model.box_of(model.selected()[0].cursor);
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

/// A row of a frame. Letters of ASCII go together in one text, and each other one has its own place.
const Row = struct {
    model: *Model,
    frame: *const c.blk_frame,
    letter: f32,
    index: u32 = 0,
    letters: []const c.blk_row_letter = &.{},

    fn own(row: *const Row) c.blk_frame_row {
        return row.frame.rows[row.index];
    }

    fn text(row: *const Row) []const u8 {
        return row.frame.text[row.own().text..][0..row.own().bytes];
    }

    fn add(row: *const Row, builder: *gpuzi.Builder, key: u64) !void {
        try builder.open(.{ .key = key, .style = .{ .height = .{ .points = row_height } } });
        if (row.own().row_in_line == 0) {
            var room: [16]u8 = undefined;
            const number = std.fmt.bufPrint(&room, "{d: >5}", .{row.own().line + 1}) catch unreachable;
            try add_text(builder, 0, number, &.{}, quiet);
            if (row.model.fold_at(row.own().line)) |fold| {
                const arrow = if (fold.is_collapsed == 1) "›" else "⌄";
                try add_text(builder, arrow_left, arrow, &.{}, if (fold.is_collapsed == 1) ink else quiet);
            }
        }
        try row.add_marks(builder);
        try row.add_selections(builder);
        try row.add_letters(builder);
        try row.add_problems(builder);
        for (row.frame.cursors[0..row.frame.cursors_count]) |cursor| {
            if (cursor.row == row.index) try add_box(builder, row.x_of(cursor.at), 2, look.caret_color);
        }
        builder.close();
    }

    fn add_selections(row: *const Row, builder: *gpuzi.Builder) !void {
        for (row.frame.selections[0..row.frame.selections_count]) |one| {
            if (one.row != row.index) continue;
            const start = row.x_of(one.range.start);
            var end = row.x_of(one.range.end);
            // The line break is selected too.
            if (one.row_flags & c.BLK_ROW_ENDS == 0) end += row.letter;
            if (end > start) try add_box(builder, start, end - start, look.selection_color);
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
                else => continue,
            };
            const start = row.x_of(one.range.start);
            const end = row.x_of(one.range.end);
            if (end > start) try add_box(builder, start, end - start, color);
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
            const start = row.x_of(one.range.start);
            const width = @max(row.x_of(one.range.end) - start, row.letter / 2);
            try builder.leaf(.{ .fill = color, .style = .{
                .position = .absolute,
                .inset = .{ .left = .{ .points = gutter + start }, .top = .{ .points = row_height - 3 } },
                .width = .{ .points = width },
                .height = .{ .points = 2 },
            } });
        }
    }

    fn add_letters(row: *const Row, builder: *gpuzi.Builder) !void {
        const letters = row.text();
        var piece: u32 = 0;
        var run_start: u32 = 0;
        var parts: [parts_max]gpuzi.Text.Part = undefined;
        while (run_start < letters.len) {
            var end = run_start;
            while (end < letters.len and is_plain(letters, end)) end += 1;
            // A tab, or a letter with all that is joined to it.
            if (end == run_start) end = row.letter_end(end);
            if (letters[run_start] != '\t') {
                try row.add_run(builder, row.x_of(run_start), run_start, end, &piece, &parts);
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

    fn add_run(
        row: *const Row,
        builder: *gpuzi.Builder,
        x: f32,
        start: u32,
        end: u32,
        piece: *u32,
        room: *[parts_max]gpuzi.Text.Part,
    ) !void {
        if (start == end) return;
        const pieces = row.frame.pieces[row.own().pieces..][0..row.own().pieces_count];
        var count: usize = 0;
        while (piece.* < pieces.len and count < room.len) {
            const one = pieces[piece.*];
            if (one.range.start >= end) break;
            const from = @max(one.range.start, start);
            const to = @min(one.range.end, end);
            if (from < to) {
                room[count] = .{
                    .start = from - start,
                    .end = to - start,
                    .color = look.color_of(row.model.type_name(one.token)),
                };
                count += 1;
            }
            // The rest of it is in the next run.
            if (one.range.end > end) break;
            piece.* += 1;
        }
        try add_text(builder, gutter + x, row.text()[start..end], room[0..count], ink);
    }

    fn x_of(row: *const Row, at: u32) f32 {
        if (at >= row.own().bytes) return Model.pixels(row.own().width);
        return Model.pixels(row.letters[row.letter_at(at)].left);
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

fn add_box(builder: *gpuzi.Builder, x: f32, width: f32, color: gpuzi.Color) !void {
    try builder.leaf(.{ .fill = color, .style = .{
        .position = .absolute,
        .inset = .{ .left = .{ .points = gutter + x }, .top = .{ .points = 0 } },
        .width = .{ .points = width },
        .height = .{ .points = row_height },
    } });
}


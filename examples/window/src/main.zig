//! An editor in a window: Blinky says what is in each row, and gpuzi draws it with a real font.
//!
//! blinky_window FILE
const std = @import("std");
const gpuzi = @import("gpuzi");
const c = @import("blinky");
const model_zig = @import("model.zig");
const Model = model_zig.Model;
const row_height = model_zig.row_height;

const font_size = 15;
pub const gutter = 64;
const ruler_letters = 100;
const ruler: [ruler_letters]u8 = @splat('0');
const parts_max = 256;

fn rgb(value: u24) gpuzi.Color {
    return .{ .red = @truncate(value >> 16), .green = @truncate(value >> 8), .blue = @truncate(value) };
}

// Catppuccin Mocha, by the start of the name of a type.
const ink = rgb(0xCDD6F4);
const quiet = rgb(0x585B70);
const base = rgb(0x1E1E2E);
const selection_color = rgb(0x45475A);
pub const caret_color = rgb(0xF5E0DC);
const colors = [_]struct { []const u8, gpuzi.Color }{
    .{ "comment", rgb(0x6C7086) },        .{ "string.escape", rgb(0xF5C2E7) },
    .{ "string", rgb(0xA6E3A1) },         .{ "keyword", rgb(0xCBA6F7) },
    .{ "number", rgb(0xFAB387) },         .{ "constant", rgb(0xFAB387) },
    .{ "type", rgb(0xF9E2AF) },           .{ "regexp", rgb(0xF5C2E7) },
    .{ "annotation", rgb(0xF9E2AF) },     .{ "tag", rgb(0x89B4FA) },
    .{ "attribute.name", rgb(0x94E2D5) }, .{ "attribute.value", rgb(0xA6E3A1) },
    .{ "metatag", rgb(0xF2CDCD) },        .{ "variable", rgb(0xF2CDCD) },
    .{ "delimiter", rgb(0x9399B2) },      .{ "operator", rgb(0x89DCEB) },
    .{ "predefined", rgb(0x89B4FA) },     .{ "invalid", rgb(0xF38BA8) },
};

fn color_of(name: []const u8) gpuzi.Color {
    var found: gpuzi.Color = ink;
    var found_bytes: usize = 0;
    for (colors) |one| {
        if (one[0].len <= found_bytes or !std.mem.startsWith(u8, name, one[0])) continue;
        found = one[1];
        found_bytes = one[0].len;
    }
    return found;
}

/// With shift, the ones that move select too.
const Action = enum {
    left,
    right,
    up,
    down,
    home,
    end,
    top,
    bottom,
    page_up,
    page_down,
    word_left,
    word_right,
    select_all,
    delete_left,
    delete_right,
    delete_word_left,
    enter,
    tab,
    outdent,
    undo,
    redo,
    copy,
    cut,
    paste,
    next_match,
    add_up,
    add_down,
    comment,
    one_cursor,
};

const shortcuts = gpuzi.shortcuts(Action, .{
    .{ "left", .left },                 .{ "right", .right },
    .{ "up", .up },                     .{ "down", .down },
    .{ "home", .home },                 .{ "end", .end },
    .{ "ctrl+home", .top },             .{ "ctrl+end", .bottom },
    .{ "page_up", .page_up },           .{ "page_down", .page_down },
    .{ "ctrl+left", .word_left },       .{ "ctrl+right", .word_right },
    .{ "shift+left", .left },           .{ "shift+right", .right },
    .{ "shift+up", .up },               .{ "shift+down", .down },
    .{ "shift+home", .home },           .{ "shift+end", .end },
    .{ "ctrl+shift+left", .word_left }, .{ "ctrl+shift+right", .word_right },
    .{ "ctrl+a", .select_all },         .{ "backspace", .delete_left },
    .{ "delete", .delete_right },       .{ "ctrl+backspace", .delete_word_left },
    .{ "enter", .enter },               .{ "tab", .tab },
    .{ "shift+tab", .outdent },         .{ "ctrl+z", .undo },
    .{ "ctrl+y", .redo },               .{ "ctrl+c", .copy },
    .{ "ctrl+x", .cut },                .{ "ctrl+v", .paste },
    .{ "ctrl+d", .next_match },         .{ "ctrl+alt+up", .add_up },
    .{ "ctrl+alt+down", .add_down },    .{ "ctrl+/", .comment },
    .{ "escape", .one_cursor },
});

/// What an action asks of the editor. Null for what the window does.
fn command_of(action: Action) ?struct { u32, Model.How } {
    return switch (action) {
        .left => .{ c.BLK_DO_LEFT, .{} },
        .right => .{ c.BLK_DO_RIGHT, .{} },
        .up => .{ c.BLK_DO_UP, .{} },
        .down => .{ c.BLK_DO_DOWN, .{} },
        .home => .{ c.BLK_DO_HOME, .{} },
        .end => .{ c.BLK_DO_END, .{} },
        .top => .{ c.BLK_DO_TOP, .{} },
        .bottom => .{ c.BLK_DO_BOTTOM, .{} },
        .page_up => .{ c.BLK_DO_UP, .{ .flags = c.BLK_HOW_PAGED } },
        .page_down => .{ c.BLK_DO_DOWN, .{ .flags = c.BLK_HOW_PAGED } },
        .word_left => .{ c.BLK_DO_WORD_LEFT, .{ .way = c.BLK_WORD_START } },
        .word_right => .{ c.BLK_DO_WORD_RIGHT, .{ .way = c.BLK_WORD_END } },
        .select_all => .{ c.BLK_DO_SELECT_ALL, .{} },
        .delete_left => .{ c.BLK_DO_DELETE_LEFT, .{} },
        .delete_right => .{ c.BLK_DO_DELETE_RIGHT, .{} },
        .delete_word_left => .{ c.BLK_DO_WORD_DELETE_LEFT, .{ .way = c.BLK_WORD_START } },
        .enter => .{ c.BLK_DO_TYPE, .{ .flags = c.BLK_HOW_KEYBOARD, .text = "\n" } },
        .tab => .{ c.BLK_DO_TAB, .{} },
        .outdent => .{ c.BLK_DO_OUTDENT, .{} },
        .undo => .{ c.BLK_DO_UNDO, .{} },
        .redo => .{ c.BLK_DO_REDO, .{} },
        .next_match => .{ c.BLK_DO_ADD_NEXT_MATCH, .{} },
        .add_up => .{ c.BLK_DO_ADD_UP, .{} },
        .add_down => .{ c.BLK_DO_ADD_DOWN, .{} },
        .comment => .{ c.BLK_DO_LINE_COMMENT, .{ .way = c.BLK_COMMENT_TOGGLE } },
        .one_cursor => .{ c.BLK_DO_ONE_CURSOR, .{} },
        .copy, .cut, .paste => null,
    };
}

pub const Code = struct {
    const Context = gpuzi.Context(Code);
    pub const list_key = 1;
    const ruler_key = 2;
    const rows_key = 16;

    state: struct { edits: u32 = 0 } = .{},
    data: struct { model: *Model },

    pub fn deinit(_: *Code) void {
        // The model belongs to `main`.
    }

    fn do(code: *Code, context: *Context, kind: u32, how: Model.How) void {
        _ = code.data.model.run(kind, how);
        code.changed(context);
    }

    fn changed(code: *Code, context: *Context) void {
        context.reveal_row(list_key, code.data.model.cursor_row());
        code.state.edits +%= 1;
        context.notify();
    }

    pub fn act(code: *Code, context: *Context, action: Action) void {
        if (command_of(action)) |command| {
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
            else => unreachable,
        }
    }

    pub fn pasted(code: *Code, context: *Context, answer: gpuzi.PasteAnswer) void {
        if (answer != .pasted) return;
        _ = code.data.model.paste(context.told());
        code.changed(context);
    }

    pub fn write(code: *Code, context: *Context, typed: gpuzi.Typed) void {
        var room: [gpuzi.Typed.size_max]u8 = undefined;
        code.do(context, c.BLK_DO_TYPE, .{ .flags = c.BLK_HOW_KEYBOARD, .text = typed.slice(&room) });
    }

    pub fn point(code: *Code, context: *Context, dragged: gpuzi.Dragged) void {
        if (dragged.what == .release) return;
        const size = context.size_of(list_key) orelse return;
        const scroll = context.scroll_of(list_key) orelse return;
        const y = scroll[1] + dragged.fraction_y() * size[1];
        const hit = code.data.model.hit(dragged.fraction_x() * size[0] - gutter, y);
        const is_drag = dragged.what == .drag;
        const modifiers = context.modifiers();
        const kind: u32 = if (is_drag)
            c.BLK_DO_LAST_MOVE_TO
        else if (modifiers.alt) c.BLK_DO_CREATE_CURSOR else c.BLK_DO_MOVE_TO;
        const selecting: u32 = if (is_drag or modifiers.shift) c.BLK_HOW_SELECTING else 0;
        code.do(context, kind, .{ .flags = selecting, .place = hit.place, .aside = hit.aside });
    }

    pub fn describe(code: *const Code, context: *const Context, builder: *gpuzi.Builder) !void {
        const model = code.data.model;
        const size = context.size_of(list_key) orelse .{ 0, 0 };
        try builder.open(.{ .fill = base, .clips = true });
        if (context.size_of(ruler_key)) |measured| model.letter = measured[0] / ruler_letters;
        // Until the font is measured nobody knows where a letter goes.
        if (model.letter == 0) try add_ruler(builder);
        // Rows that are counted for another size would be the guess for this one.
        const is_ready = size[0] > 0 and model.letter > 0;
        if (!is_ready) context.next_frame();
        const letter = if (model.letter > 0) model.letter else 0.6 * font_size;
        const width: u32 = @intFromFloat(@max(size[0] - gutter, 1));
        if (is_ready) model.resize(width, @intFromFloat(@floor(size[1] / row_height)), letter);
        const count = if (is_ready) model.rows_count() else 0;
        // The rows that nobody saw are counted between frames.
        if (is_ready and !model.count_rows()) context.next_frame();
        // gpuzi runs out of steps while compiling if all of them are in its list.
        var answers = context.answers(Action, &.{.left}, .act);
        answers.actions = (1 << @typeInfo(Action).@"enum".field_names.len) - 1;
        const range = try builder.open_rows(.{
            .key = list_key,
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

fn text_style(color: gpuzi.Color) gpuzi.Text.Style {
    return .{ .size = font_size, .color = color, .wraps = false };
}

/// A row of a frame. Letters of ASCII go together in one text, and each other one has its own place.
const Row = struct {
    model: *Model,
    frame: *const c.blk_frame,
    letter: f32,
    index: u32 = 0,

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
        }
        try row.add_selections(builder);
        try row.add_letters(builder);
        for (row.frame.cursors[0..row.frame.cursors_count]) |cursor| {
            if (cursor.row == row.index) try add_box(builder, row.x_of(cursor.at), 2, caret_color);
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
            if (end > start) try add_box(builder, start, end - start, selection_color);
        }
    }

    fn add_letters(row: *const Row, builder: *gpuzi.Builder) !void {
        var letters = row.walk();
        var piece: u32 = 0;
        var run_start: u32 = 0;
        var run_x: f32 = 0;
        var parts: [parts_max]gpuzi.Text.Part = undefined;
        while (true) {
            const x = letters.x();
            const at = letters.at;
            const step = letters.next() orelse {
                try row.add_run(builder, run_x, run_start, at, &piece, &parts);
                return;
            };
            if (step == .plain) {
                if (run_start == at) run_x = x;
                continue;
            }
            if (at > run_start) try row.add_run(builder, run_x, run_start, at, &piece, &parts);
            if (step == .other) try row.add_run(builder, x, at, letters.at, &piece, &parts);
            run_start = letters.at;
            run_x = letters.x();
        }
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
                    .color = color_of(row.model.type_name(one.token)),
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
        var steps = row.walk();
        while (steps.at < at) _ = steps.next() orelse break;
        return steps.x();
    }

    fn walk(row: *const Row) Walk {
        const narrow = row.model.settings.narrow;
        return .{
            .text = row.text(),
            .letter = row.letter,
            .before = @intCast(row.own().width_before / narrow),
            .cells = @intCast(row.own().start_width / narrow),
            .start = @intCast(row.own().start_width / narrow),
        };
    }
};

/// Goes over the letters of a row, and knows the column of each one.
const Walk = struct {
    text: []const u8,
    letter: f32,
    before: u32,
    start: u32,
    cells: u32,
    at: u32 = 0,

    const Step = enum { plain, tab, other };

    fn x(steps: *const Walk) f32 {
        return @as(f32, @floatFromInt(steps.cells)) * steps.letter;
    }

    fn next(steps: *Walk) ?Step {
        if (steps.at >= steps.text.len) return null;
        const first = steps.text[steps.at];
        if (first == '\t') {
            const column = steps.before + steps.cells - steps.start;
            steps.cells += 4 - column % 4;
            steps.at += 1;
            return .tab;
        }
        if (first < 0x80) {
            steps.cells += 1;
            steps.at += 1;
            return .plain;
        }
        const from = steps.at;
        steps.take();
        steps.cells += model_zig.cells_of(steps.text[from..]);
        // What is joined to it: marks, and what comes after U+200D.
        while (steps.point()) |following| {
            if (!model_zig.is_mark(following)) break;
            steps.take();
            if (following == 0x200D and steps.point() != null) steps.take();
        }
        return .other;
    }

    fn take(steps: *Walk) void {
        const size = std.unicode.utf8ByteSequenceLength(steps.text[steps.at]) catch 1;
        steps.at = @min(steps.at + size, @as(u32, @intCast(steps.text.len)));
    }

    fn point(steps: *const Walk) ?u21 {
        if (steps.at >= steps.text.len) return null;
        const size = std.unicode.utf8ByteSequenceLength(steps.text[steps.at]) catch return null;
        if (steps.at + size > steps.text.len) return null;
        return std.unicode.utf8Decode(steps.text[steps.at..][0..size]) catch null;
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

pub const ui_options: gpuzi.Ui.Options = .{
    .entities = &.{.of(Code, 1)},
    .fonts = .{ .families = &.{.{ .name = "JetBrains Mono" }} },
    .shortcuts = shortcuts,
};

pub fn main(init: std.process.Init) !void {
    const arguments = try init.minimal.args.toSlice(init.arena.allocator());
    if (arguments.len != 2) {
        std.debug.print("usage: blinky_window FILE\n", .{});
        std.process.exit(2);
    }
    const path = arguments[1];
    const text = try std.Io.Dir.cwd().readFileAlloc(init.io, path, init.gpa, .limited(1 << 30));
    defer init.gpa.free(text);
    const model = try init.gpa.create(Model);
    defer init.gpa.destroy(model);
    model.* = .{};
    defer model.close();
    try model.open(path, text);

    var ui: gpuzi.Ui = try .init(init.gpa, ui_options);
    defer ui.deinit(init.gpa);
    const code = try ui.create(Code, .{ .data = .{ .model = model } });
    ui.show(code);
    ui.ask_focus(code, Code.list_key);
    var app: gpuzi.App = undefined;
    try app.init(init.gpa, .{
        .title = "Blinky",
        .app_id = "org.example.blinky",
        .limits = .{ .clipboard_bytes_max = model_zig.copied_bytes_max },
    }, ui.view());
    defer app.deinit();
    try app.run();
}

test {
    _ = @import("window_test.zig");
}

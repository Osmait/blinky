//! The window: the text, the box of find above it and a line below it that says how things are.
const std = @import("std");
const gpuzi = @import("gpuzi");
const c = @import("blinky");
const action_zig = @import("action.zig");
const find_zig = @import("find.zig");
const look = @import("look.zig");
const quick_zig = @import("quick.zig");
const Action = action_zig.Action;
const Code = @import("code.zig").Code;
const Files = @import("files.zig").Files;
const Model = @import("model.zig").Model;
const Popup = @import("popup.zig").Popup;
const Quick = quick_zig.Quick;

/// The actions that the page answers, wherever the focus is.
const page_actions = blk: {
    var bits: u64 = 0;
    for (std.enums.values(Action)) |action| {
        const is_of_quick = action == .up or action == .down;
        if (action.is_of_page() or action == .escape or is_of_quick) bits |= 1 << @backingInt(action);
    }
    break :blk bits;
};

/// Between two looks at whether somebody else wrote the file.
pub const look_ns = 2 * std.time.ns_per_s;

fn create_field(gpa: std.mem.Allocator, ui: *gpuzi.Ui, placeholder: []const u8, bytes_max: u32) !gpuzi.Entity(gpuzi.TextField) {
    var field: gpuzi.TextField = try .init(gpa, .{
        .bytes_max = bytes_max,
        .placeholder = placeholder,
        .text = look.text_style(look.ink),
        .caret_color = look.caret_color,
        .border_focused = look.accent,
        .box = .{
            .style = .{ .padding = .all(4) },
            .fill = look.base,
            .radius = 4,
            .border_width = 1,
            .border_color = look.border,
        },
    });
    errdefer field.deinit();
    return ui.create(gpuzi.TextField, field);
}

/// Makes the window over some open files, and gives the focus to the text of the current one.
pub fn show(gpa: std.mem.Allocator, ui: *gpuzi.Ui, files: *Files) !gpuzi.Entity(Page) {
    const model = &files.current().model;
    const popup = try ui.create(Popup, .{ .data = .{ .model = model } });
    const code = try ui.create(Code, .{
        .state = .{ .popup = popup },
        .data = .{ .model = model },
    });
    const find = try create_field(gpa, ui, "Find", find_zig.bytes_max);
    const replace = try create_field(gpa, ui, "Replace", find_zig.bytes_max);
    const quick = try create_field(gpa, ui, "A file, or :12 for a line", quick_zig.bytes_max);
    const page = try ui.create(Page, .{
        .state = .{ .code = code, .find = find, .replace = replace, .quick = quick },
        .data = .{ .files = files },
    });
    // They are made before the page, so each one hears of it here.
    var popup_lease = ui.lease(popup).?;
    defer popup_lease.release();
    popup_lease.value.state.on_choose = code.on(.choose);
    var code_lease = ui.lease(code).?;
    defer code_lease.release();
    code_lease.value.state.on_change = page.on(.follow);
    code_lease.value.state.on_ask = page.on(.act);
    var find_lease = ui.lease(find).?;
    defer find_lease.release();
    find_lease.value.state.on_change = page.on(.written);
    find_lease.value.state.on_submit = page.on(.submit);
    var replace_lease = ui.lease(replace).?;
    defer replace_lease.release();
    replace_lease.value.state.on_change = page.on(.written);
    replace_lease.value.state.on_submit = page.on(.submit_replace);
    var quick_lease = ui.lease(quick).?;
    defer quick_lease.release();
    quick_lease.value.state.on_change = page.on(.write_quick);
    quick_lease.value.state.on_submit = page.on(.submit_quick);
    ui.show(page);
    ui.ask_focus(code, Code.key_of(model));
    return page;
}

pub const Page = struct {
    const Context = gpuzi.Context(Page);
    const page_key = 1;

    state: State,
    data: Data,

    pub const State = struct {
        code: gpuzi.Entity(Code),
        find: gpuzi.Entity(gpuzi.TextField),
        replace: gpuzi.Entity(gpuzi.TextField),
        quick: gpuzi.Entity(gpuzi.TextField),
        has_replace: bool = false,
    };

    pub const Data = struct {
        files: *Files,
        quick: Quick = .{},
        /// The file that somebody wants to close with changes: the second time it is closed.
        closing: ?*const anyopaque = null,
        message: []const u8 = "",
        message_room: [128]u8 = undefined,
    };

    pub fn deinit(page: *Page) void {
        page.data.quick.close(page.data.files.gpa);
        // The files belong to `main`.
    }

    fn model_of(page: *const Page) *Model {
        return &page.data.files.current().model;
    }

    pub fn act(page: *Page, context: *Context, action: Action) void {
        page.data.message = "";
        switch (action) {
            .save => page.save(),
            .find, .replace => page.open_find(context, action == .replace),
            .find_next => page.go(context, c.BLK_FINDING_NEXT),
            .find_previous => page.go(context, c.BLK_FINDING_PREVIOUS),
            .replace_all => page.go(context, c.BLK_FINDING_REPLACE_ALL),
            .find_case => page.flip(context, c.BLK_FINDING_MATCHING_CASE),
            .find_word => page.flip(context, c.BLK_FINDING_WHOLE_WORD),
            .find_regex => page.flip(context, c.BLK_FINDING_REGEX),
            .find_scope => {
                page.model_of().find.scope();
                page.found(context);
            },
            .quick_open => page.open_quick(context, ""),
            .quick_line => page.open_quick(context, ":"),
            .next_file, .previous_file => {
                page.data.files.step(action == .next_file);
                page.show_file(context);
            },
            .close_file => page.close_file(context),
            .go_back => if (page.data.files.go_back()) page.show_file(context),
            .up, .down => page.data.quick.move(action == .down),
            .escape => if (page.data.quick.is_open) page.close_quick(context) else page.close_find(context),
            else => {},
        }
        context.notify();
    }

    fn say(page: *Page, comptime format: []const u8, values: anytype) void {
        const text = std.fmt.bufPrint(&page.data.message_room, format, values);
        page.data.message = text catch &page.data.message_room;
    }

    fn save(page: *Page) void {
        page.data.files.save() catch |failure| return switch (failure) {
            error.Changed => page.say("Somebody else wrote the file. Save again to write over it", .{}),
            else => page.say("Cannot save: {t}", .{failure}),
        };
        page.say("Saved", .{});
    }

    // Files ---------------------------------------------------------------------------------------

    /// The current one may be another.
    fn show_file(page: *Page, context: *Context) void {
        page.data.closing = null;
        const model = page.model_of();
        var code = context.lease(page.state.code) orelse return;
        defer code.release();
        code.value.show(model, &code.context);
        context.ask_focus_of(page.state.code, Code.key_of(page.model_of()));
        context.notify();
    }

    fn close_file(page: *Page, context: *Context) void {
        const files = page.data.files;
        const one = files.current();
        if (files.list.items.len == 1) return page.say("It is the only file", .{});
        if (one.is_changed() and page.data.closing != @as(?*const anyopaque, one)) {
            page.data.closing = one;
            return page.say("{s} has changes. Again to close it without them", .{one.name});
        }
        // The text looks at another one before this one goes.
        const at = files.at;
        files.step(at > 0);
        files.at = if (at > 0) at - 1 else 1;
        page.show_file(context);
        files.remove(at);
    }

    pub fn press_file(page: *Page, context: *Context, at: u32) void {
        if (at >= page.data.files.list.items.len) return;
        page.data.files.at = at;
        page.show_file(context);
    }

    fn open_quick(page: *Page, context: *Context, text: []const u8) void {
        page.data.quick.open(page.data.files);
        var field = context.lease(page.state.quick) orelse return;
        defer field.release();
        field.value.set_text(&field.context, text) catch {};
        field.context.notify();
        context.ask_focus_of(page.state.quick, gpuzi.TextField.key);
    }

    fn close_quick(page: *Page, context: *Context) void {
        page.data.quick.close(page.data.files.gpa);
        context.ask_focus_of(page.state.code, Code.key_of(page.model_of()));
    }

    pub fn write_quick(page: *Page, context: *Context) void {
        page.data.quick.ask(context.read(page.state.quick).?.text());
        context.notify();
    }

    pub fn submit_quick(page: *Page, context: *Context) void {
        const letters = context.read(page.state.quick).?.text();
        if (quick_zig.line_of(letters)) |line| {
            page.close_quick(context);
            page.data.files.leave_mark();
            page.data.files.go_to_position(@max(line, 1) - 1, 0, c.BLK_ENCODING_UTF8);
            return page.show_file(context);
        }
        page.choose_file(context, page.data.quick.selected);
    }

    pub fn choose_file(page: *Page, context: *Context, row: u32) void {
        context.notify();
        const files = page.data.files;
        const name = page.data.quick.name_at(row) orelse return;
        var room: [std.Io.Dir.max_path_bytes]u8 = undefined;
        const path = std.fmt.bufPrint(&room, "{s}/{s}", .{ files.folder, name }) catch return;
        files.leave_mark();
        const result = files.open(path);
        page.close_quick(context);
        result catch |failure| return page.say("Cannot open it: {t}", .{failure});
        page.show_file(context);
    }

    /// From time to time, whether somebody else wrote the file.
    pub fn look_at_disk(page: *Page, context: *Context) void {
        _ = context.timers().after(context.on(.look_at_disk), look_ns) catch {};
        switch (page.data.files.look()) {
            .nothing => return,
            .read => page.say("Read again: somebody else wrote it", .{}),
            .conflict => page.say("Somebody else wrote the file, and it has changes here", .{}),
        }
        page.found(context);
        context.notify();
    }

    // Find ----------------------------------------------------------------------------------------

    /// Going on to replace keeps what the box has.
    fn open_find(page: *Page, context: *Context, has_replace: bool) void {
        const model = page.model_of();
        const was_open = model.find.is_open;
        if (!model.find.open(model)) return page.say("Cannot find", .{});
        page.state.has_replace = has_replace;
        if (!has_replace or !was_open) {
            var room: [find_zig.bytes_max]u8 = undefined;
            if (model.find.seed(model, &room)) |text| {
                var field = context.lease(page.state.find) orelse return;
                defer field.release();
                field.value.set_text(&field.context, text) catch {};
                field.context.notify();
            }
        }
        page.ask(context, false);
        const field = if (has_replace and was_open) page.state.replace else page.state.find;
        context.ask_focus_of(field, gpuzi.TextField.key);
    }

    fn close_find(page: *Page, context: *Context) void {
        page.model_of().find.close();
        page.state.has_replace = false;
        context.ask_focus_of(page.state.code, Code.key_of(page.model_of()));
        page.found(context);
    }

    pub fn written(page: *Page, context: *Context) void {
        page.ask(context, true);
        context.notify();
    }

    pub fn submit(page: *Page, context: *Context) void {
        const is_back = context.modifiers().shift;
        page.go(context, if (is_back) c.BLK_FINDING_PREVIOUS else c.BLK_FINDING_NEXT);
        context.notify();
    }

    pub fn submit_replace(page: *Page, context: *Context) void {
        page.go(context, c.BLK_FINDING_REPLACE);
        context.notify();
    }

    fn ask(page: *Page, context: *Context, is_moving: bool) void {
        const text = context.read(page.state.find).?.text();
        const replacement = context.read(page.state.replace).?.text();
        page.model_of().find.ask(text, replacement, is_moving);
        page.found(context);
    }

    fn flip(page: *Page, context: *Context, flag: u32) void {
        page.model_of().find.flags ^= flag;
        page.ask(context, true);
    }

    fn go(page: *Page, context: *Context, command: u32) void {
        if (!page.model_of().find.is_open) page.open_find(context, false);
        _ = page.model_of().find.do(page.model_of(), command);
        page.found(context);
    }

    /// The text shows what find did.
    fn found(page: *Page, context: *Context) void {
        var code = context.lease(page.state.code) orelse return;
        defer code.release();
        code.value.changed(&code.context);
    }

    /// The thread says that the server has something.
    pub fn wake_up(page: *Page, context: *Context, news: gpuzi.ChannelNews) void {
        if (news == .closed) return;
        {
            var code = context.lease(page.state.code) orelse return;
            defer code.release();
            code.value.hear(page.data.files, &code.context);
        }
        const went = page.data.files.follow_elsewhere() catch |failure| blk: {
            page.say("Cannot open where it is defined: {t}", .{failure});
            break :blk false;
        };
        if (went) page.show_file(context);
        context.notify();
    }

    /// The code says that something changed.
    pub fn follow(_: *Page, context: *Context) void {
        context.notify();
    }

    // Drawing -------------------------------------------------------------------------------------

    pub fn describe(page: *const Page, context: *const Context, builder: *gpuzi.Builder) !void {
        var answers = context.answers(Action, &.{.save}, .act);
        answers.actions = page_actions;
        try builder.open(.{
            .key = page_key,
            .fill = look.base,
            .style = .{ .grow = 1 },
            .keys = &.{ .answers = answers },
        });
        if (page.data.files.list.items.len > 1) try page.add_names(context, builder);
        if (page.model_of().find.is_open) try page.add_find(context, builder);
        try builder.leaf(.{
            .style = .{ .grow = 1, .basis = .{ .points = 0 }, .min_height = .{ .points = 0 } },
            .view = page.state.code.view(),
        });
        try page.add_state(builder);
        if (page.data.quick.is_open) {
            try page.data.quick.describe(context, builder, page.state.quick.view());
        }
        builder.close();
    }

    /// The open files, if there are several.
    fn add_names(page: *const Page, context: *const Context, builder: *gpuzi.Builder) !void {
        try builder.open(.{ .fill = look.panel, .clips = true, .style = .{
            .direction = .row,
            .padding = .{ .left = 8, .top = 4, .right = 8 },
            .gap = 4,
        } });
        for (page.data.files.list.items, 0..) |one, index| {
            const is_current = index == page.data.files.at;
            var room: [256]u8 = undefined;
            const mark = if (one.is_changed()) " ●" else "";
            const name = std.fs.path.basename(one.name);
            const text = std.fmt.bufPrint(&room, "{s}{s}", .{ name, mark }) catch name;
            try builder.leaf(.{
                .key = 128 + index,
                .radius = 4,
                .pointer = .pointer,
                .fill = if (is_current) look.base else .transparent,
                .on_click = context.on_with(.press_file, @as(u32, @intCast(index))),
                .style = .{ .padding = .{ .left = 10, .top = 4, .right = 10, .bottom = 4 }, .shrink = 0 },
                .text = .{
                    .bytes = text,
                    .style = look.text_style(if (is_current) look.ink else look.quiet),
                },
            });
        }
        builder.close();
    }

    fn add_find(page: *const Page, context: *const Context, builder: *gpuzi.Builder) !void {
        const find = &page.model_of().find;
        // It goes on in the frames of the text, and what it says is here.
        if (find.is_busy or find.is_stale) context.next_frame();
        try builder.open(.{ .fill = look.panel, .style = .{
            .direction = .row,
            .padding = .all(8),
            .gap = 12,
            .align_items = .center,
        } });
        try builder.leaf(.{
            .style = .{ .grow = 1, .basis = .{ .points = 0 }, .min_width = .{ .points = 0 } },
            .view = page.state.find.view(),
        });
        if (page.state.has_replace) try builder.leaf(.{
            .style = .{ .grow = 1, .basis = .{ .points = 0 }, .min_width = .{ .points = 0 } },
            .view = page.state.replace.view(),
        });
        const flags = [_]struct { []const u8, u32, Action }{
            .{ "Aa", c.BLK_FINDING_MATCHING_CASE, .find_case },
            .{ "ab", c.BLK_FINDING_WHOLE_WORD, .find_word },
            .{ ".*", c.BLK_FINDING_REGEX, .find_regex },
        };
        for (flags, 0..) |one, index| try builder.leaf(.{
            .key = 16 + index,
            .pointer = .pointer,
            .on_click = context.on_with(.act, one[2]),
            .text = .{
                .bytes = one[0],
                .style = look.text_style(if (find.has(one[1])) look.accent else look.quiet),
            },
        });
        var room: [64]u8 = undefined;
        try builder.leaf(.{ .text = .{
            .bytes = matches_text(find.state(), &room),
            .style = look.text_style(look.ink),
        } });
        builder.close();
    }

    fn matches_text(state: c.blk_finding_state, room: []u8) []const u8 {
        if (state.pattern != c.BLK_PATTERN_GOOD) return "Wrong pattern";
        if (state.count == 0) return "No results";
        const more = if (state.flags & c.BLK_FINDING_IS_CUT != 0) "+" else "";
        return std.fmt.bufPrint(room, "{d} of {d}{s}", .{ state.at, state.count, more }) catch "";
    }

    /// What the page says, or the problem at the cursor.
    fn words_below(page: *const Page) []const u8 {
        const model = page.model_of();
        if (page.data.message.len > 0) return page.data.message;
        if (model.help.problem_at(model.selected()[0].cursor)) |problem| {
            const end = std.mem.findScalar(u8, problem.message, '\n');
            return problem.message[0 .. end orelse problem.message.len];
        }
        return model.help.message;
    }

    fn add_state(page: *const Page, builder: *gpuzi.Builder) !void {
        const one = page.data.files.current();
        const model = &one.model;
        try builder.open(.{ .fill = look.panel, .style = .{
            .direction = .row,
            .padding = .{ .left = 12, .top = 4, .right = 12, .bottom = 4 },
            .gap = 16,
        } });
        var name_room: [512]u8 = undefined;
        const mark = if (one.is_changed()) " ●" else "";
        const name = std.fmt.bufPrint(&name_room, "{s}{s}", .{ one.name, mark });
        try builder.leaf(.{ .text = .{
            .bytes = name catch one.name,
            .style = look.text_style(look.ink),
        } });
        try builder.leaf(.{
            .style = .{ .grow = 1, .basis = .{ .points = 0 }, .min_width = .{ .points = 0 } },
            .clips = true,
            .text = .{ .bytes = page.words_below(), .style = look.text_style(look.accent) },
        });
        var room: [96]u8 = undefined;
        const at = model.cursor_position();
        const count = model.selected().len;
        const where = if (count > 1)
            std.fmt.bufPrint(&room, "{d} cursors", .{count})
        else
            std.fmt.bufPrint(&room, "Ln {d}, Col {d}", .{ at.line + 1, at.column + 1 });
        try builder.leaf(.{ .text = .{
            .bytes = where catch "",
            .style = look.text_style(look.quiet),
        } });
        builder.close();
    }
};

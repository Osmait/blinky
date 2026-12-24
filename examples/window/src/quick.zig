//! The box that opens a file by some letters of its name, or goes to a line with `:12`.
const std = @import("std");
const gpuzi = @import("gpuzi");
const look = @import("look.zig");
const project = @import("project.zig");
const Files = @import("files.zig").Files;

pub const rows_max = 12;
pub const bytes_max = 256;

pub const Quick = struct {
    is_open: bool = false,
    /// All of them in one text, each one with a zero after it.
    text: []u8 = "",
    names: std.ArrayList([]const u8) = .empty,
    /// The best ones for what is written, and how good they are.
    found: [rows_max]u32 = undefined,
    scores: [rows_max]i32 = undefined,
    count: u32 = 0,
    selected: u32 = 0,

    pub fn open(quick: *Quick, files: *const Files) void {
        quick.close(files.gpa);
        quick.is_open = true;
        quick.text = project.list(files.io, files.gpa, files.folder) catch return quick.ask("");
        var names = std.mem.tokenizeScalar(u8, quick.text, 0);
        while (names.next()) |name| quick.names.append(files.gpa, name) catch break;
        quick.ask("");
    }

    pub fn close(quick: *Quick, gpa: std.mem.Allocator) void {
        quick.names.deinit(gpa);
        gpa.free(quick.text);
        quick.* = .{};
    }

    pub fn ask(quick: *Quick, written: []const u8) void {
        quick.count = 0;
        quick.selected = 0;
        if (line_of(written) != null) return;
        for (quick.names.items, 0..) |name, index| {
            const score = score_of(name, written) orelse continue;
            var at = quick.count;
            while (at > 0 and quick.scores[at - 1] < score) at -= 1;
            if (at == rows_max) continue;
            quick.count = @min(quick.count + 1, rows_max);
            var last = quick.count - 1;
            while (last > at) : (last -= 1) {
                quick.found[last] = quick.found[last - 1];
                quick.scores[last] = quick.scores[last - 1];
            }
            quick.found[at] = @intCast(index);
            quick.scores[at] = score;
        }
    }

    pub fn move(quick: *Quick, is_down: bool) void {
        if (quick.count == 0) return;
        quick.selected = (quick.selected + if (is_down) 1 else quick.count - 1) % quick.count;
    }

    pub fn name_at(quick: *const Quick, row: u32) ?[]const u8 {
        return if (row < quick.count) quick.names.items[quick.found[row]] else null;
    }

    pub fn describe(quick: *const Quick, context: anytype, builder: *gpuzi.Builder, field: anytype) !void {
        try builder.open(.{
            .fill = look.panel,
            .radius = 8,
            .border_width = 1,
            .border_color = look.border,
            .shadow = .{ .y = 8, .blur = 24, .color = look.shadow },
            .style = .{
                .position = .absolute,
                .inset = .{ .left = .{ .points = 160 }, .right = .{ .points = 160 }, .top = .{ .points = 40 } },
                .padding = .all(8),
                .gap = 4,
            },
        });
        try builder.leaf(.{ .view = field });
        for (0..quick.count) |row| {
            const at: u32 = @intCast(row);
            try builder.leaf(.{
                .key = 64 + row,
                .radius = 4,
                .pointer = .pointer,
                .fill = if (at == quick.selected) look.selection_color else .transparent,
                .on_click = context.on_with(.choose_file, at),
                .clips = true,
                .style = .{ .padding = .{ .left = 6, .top = 2, .right = 6, .bottom = 2 } },
                .text = .{ .bytes = quick.name_at(at).?, .style = look.text_style(look.ink) },
            });
        }
        builder.close();
    }
};

/// The line of `:12`, from one. Null if it is not that.
pub fn line_of(written: []const u8) ?u32 {
    if (written.len == 0 or written[0] != ':') return null;
    return std.fmt.parseInt(u32, written[1..], 10) catch 0;
}

/// Null if the name does not have all the letters, in their order. The ones that go together, or
/// that start a word, are worth more, and so are the ones of the name of the file.
pub fn score_of(name: []const u8, written: []const u8) ?i32 {
    const slash = if (std.mem.findScalarLast(u8, name, '/')) |at| at + 1 else 0;
    // Often the letters are of the name of the file, although its folders have them too.
    const own = score_from(name, written, slash);
    const all = if (own == null) score_from(name, written, 0) else null;
    const score = own orelse all orelse return null;
    return score - @as(i32, @intCast(@min(name.len, 1000) / 8));
}

fn score_from(name: []const u8, written: []const u8, start: usize) ?i32 {
    var score: i32 = if (start > 0) 6 else 0;
    var at = start;
    var last: ?usize = null;
    for (written) |letter| {
        if (letter == ' ') continue;
        while (at < name.len and std.ascii.toLower(name[at]) != std.ascii.toLower(letter)) at += 1;
        if (at == name.len) return null;
        score += 1;
        if (last != null and last.? + 1 == at) score += 6;
        if (at == start or is_edge(name[at - 1], name[at])) score += 5;
        last = at;
        at += 1;
    }
    return score;
}

fn is_edge(before: u8, letter: u8) bool {
    if (!std.ascii.isAlphanumeric(before)) return true;
    return std.ascii.isLower(before) and std.ascii.isUpper(letter);
}

test "the file that somebody means goes first" {
    const names = [_][]const u8{ "docs/editing.md", "src/edit/editor.c", "tests/edit/editor_test.c", "src/edit/editor.h" };
    var best: usize = 0;
    for (names, 0..) |name, index| {
        if (score_of(name, "editor.c") orelse -1000 > score_of(names[best], "editor.c") orelse -1000) best = index;
    }
    try std.testing.expectEqual(1, best);
    try std.testing.expectEqual(null, score_of("src/a.c", "z"));
    try std.testing.expect(score_of("src/text/room.c", "tr").? > score_of("src/other.c", "tr").?);
    try std.testing.expectEqual(12, line_of(":12").?);
    try std.testing.expectEqual(null, line_of("a:12"));
}

//! The window without a screen: what somebody does, and what the graphics card would draw.
const std = @import("std");
const gpuzi = @import("gpuzi");
const c = @import("blinky");
const main = @import("main.zig");
const code_zig = @import("code.zig");
const look = @import("look.zig");
const page_zig = @import("page.zig");
const model_zig = @import("model.zig");
const Model = model_zig.Model;

/// A text many times, and then another one. It is for `free`.
fn repeated(text: []const u8, times: usize, last: []const u8) ![]u8 {
    const made = try std.testing.allocator.alloc(u8, text.len * times + last.len);
    for (0..times) |index| @memcpy(made[index * text.len ..][0..text.len], text);
    @memcpy(made[times * text.len ..], last);
    return made;
}

fn expect_text(model: *const Model, expected: []const u8) !void {
    const gpa = std.testing.allocator;
    const text = c.blk_document_text(model.document);
    const size = c.blk_text_end(text).byte;
    const found = try gpa.alloc(u8, size);
    defer gpa.free(found);
    var at: u64 = 0;
    while (at < size) {
        var bytes: [*c]const u8 = null;
        var count_now: u64 = 0;
        try std.testing.expectEqual(c.BLK_OK, c.blk_text_chunk(text, at, &bytes, &count_now));
        @memcpy(found[at..][0..count_now], bytes[0..count_now]);
        at += count_now;
    }
    try std.testing.expectEqualStrings(expected, found);
}

const Stage = struct {
    model: Model,
    ui: gpuzi.Ui,
    page: gpuzi.Entity(page_zig.Page),
    app: gpuzi.testing.HeadlessApp,
    time_ns: u64,

    fn open(stage: *Stage, path: []const u8, text: []const u8) !void {
        const gpa = std.testing.allocator;
        stage.model = .{};
        stage.time_ns = 1;
        try stage.model.open(path, text);
        stage.ui = try .init(gpa, main.ui_options);
        stage.page = try page_zig.show(gpa, &stage.ui, std.testing.io, path, &stage.model);
        stage.app = try .init(gpa, .{});
        try stage.run(&.{});
    }

    fn close(stage: *Stage) void {
        stage.app.deinit(std.testing.allocator);
        stage.ui.deinit(std.testing.allocator);
        stage.model.close();
    }

    /// Each run is a window of its own, which has the focus only after `focus_gained`. In one of the
    /// empty moments after each input it draws what changed.
    fn run(stage: *Stage, inputs: []const gpuzi.testing.Input) !void {
        var moments: [64]gpuzi.testing.Moment = undefined;
        var count_of: u32 = 0;
        for (0..inputs.len + 1) |index| {
            const input = if (index == 0) .focus_gained else inputs[index - 1];
            for (0..6) |later| {
                stage.time_ns += std.time.ns_per_ms;
                moments[count_of] = .{ .time_ns = stage.time_ns };
                if (later == 1) moments[count_of].event = .{ .input = input };
                count_of += 1;
            }
        }
        try stage.app.run(stage.ui.view(), moments[0..count_of]);
    }

    fn count(stage: *const Stage, kind: gpuzi.testing.PrimitiveKind) u32 {
        var found: u32 = 0;
        for (stage.app.shown()) |shape| found += @intFromBool(shape.kind == kind and stage.is_of_text(shape));
        return found;
    }

    /// Below the rows of the text is the line that says how things are.
    fn is_of_text(stage: *const Stage, shape: anytype) bool {
        return shape.bounds[1] < @as(f32, @floatFromInt(stage.model.settings.height));
    }

    fn press(stage: *Stage, comptime name: []const u8) !void {
        const key: gpuzi.testing.Key = @fromBackingInt(1);
        const stroke = gpuzi.testing.stroke(name);
        try stage.run(&.{
            .{ .modifiers_changed = stroke.modifiers },
            .{ .key_pressed = .{ .key = key, .stroke = stroke } },
            .{ .key_released = key },
        });
    }

    fn write(stage: *Stage, text: []const u8) !void {
        const key: gpuzi.testing.Key = @fromBackingInt(1);
        try stage.run(&.{
            .{ .key_pressed = .{ .key = key, .text = gpuzi.testing.KeyText.of(text).? } },
            .{ .key_released = key },
        });
    }

    fn has_caret(stage: *const Stage) bool {
        return stage.caret_x() != null;
    }

    /// From the start of the text.
    fn caret_x(stage: *const Stage) ?f32 {
        for (stage.app.shown()) |shape| {
            if (std.meta.eql(shape.color, look.caret_color)) return shape.bounds[0] - code_zig.gutter;
        }
        return null;
    }

    /// How many colours the letters have.
    fn colors(stage: *const Stage) u32 {
        var seen: [32]gpuzi.Color = undefined;
        var found: u32 = 0;
        for (stage.app.shown()) |shape| {
            if (shape.kind != .letter or !stage.is_of_text(shape)) continue;
            for (seen[0..found]) |one| {
                if (std.meta.eql(one, shape.color)) break;
            } else {
                seen[found] = shape.color;
                found += 1;
            }
        }
        return found;
    }

    fn letter_x(stage: *const Stage, index: u32) f32 {
        var found: u32 = 0;
        for (stage.app.shown()) |shape| {
            if (shape.kind != .letter or !stage.is_of_text(shape)) continue;
            if (found == index) return shape.bounds[0];
            found += 1;
        }
        unreachable;
    }
};

test "a file in colours" {
    var stage: Stage = undefined;
    try stage.open("a.c", "int main(void) {\n\treturn 42; // 中文\n}\n");
    defer stage.close();
    // Four numbers of lines, the arrow of the fold, and the letters without the blanks.
    try std.testing.expectEqual(4 + 1 + 13 + 13 + 1, stage.count(.letter));
    try std.testing.expect(stage.colors() >= 5);
}

test "what is typed is seen" {
    var stage: Stage = undefined;
    try stage.open("a.txt", "b");
    defer stage.close();
    try std.testing.expectEqual(2, stage.count(.letter));
    try stage.write("xyz");
    try std.testing.expectEqual(5, stage.count(.letter));
}

test "each letter is where the font puts it" {
    var stage: Stage = undefined;
    // The letters after the tab, the Chinese ones and the emoji are in texts of their own.
    try stage.open("a.txt", "0\t0000中文0👍0");
    defer stage.close();
    const letter = stage.model.letter;
    try std.testing.expect(letter > 5);
    // The first one is the number of the line. The same letter is drawn at the same distance.
    const start = stage.letter_x(1);
    try std.testing.expectApproxEqAbs(start + 4 * letter, stage.letter_x(2), 0.51);
    try std.testing.expectApproxEqAbs(start + 7 * letter, stage.letter_x(5), 0.51);
}

test "what is not one letter for each code point is where the view says" {
    const samples = [_]struct { []const u8, u32 }{
        .{ "go 🇩🇴 x", 7 },
        .{ "नमस्ते दुनिया", 7 },
        .{ "ภาษาไทยที่นี่", 9 },
        .{ "كَتَبَتْ", 4 },
        .{ "שָׁלוֹם", 4 },
        .{ "e\u{301}\u{301}中👨‍👩‍👧\u{301}", 5 },
        .{ "a\t\u{301}é\t中", 10 },
    };
    for (samples) |sample| {
        errdefer std.debug.print("in {s}\n", .{sample[0]});
        // The same letter after it, and at the start of the next line.
        var room: [128]u8 = undefined;
        var stage: Stage = undefined;
        try stage.open("a.txt", try std.fmt.bufPrint(&room, "{s}x\nx", .{sample[0]}));
        defer stage.close();
        const letter = stage.model.letter;
        const wanted = @as(f32, @floatFromInt(sample[1])) * letter;
        const letters = stage.count(.letter);
        // Before the last one goes the number of its line.
        const start = stage.letter_x(letters - 1);
        try std.testing.expectApproxEqAbs(start + wanted, stage.letter_x(letters - 3), 1.01);
        try stage.press("end");
        try stage.press("left");
        try std.testing.expectApproxEqAbs(wanted, stage.caret_x().?, 0.51);
        // A click there goes to the letter that is painted there.
        const place = stage.model.selected()[0].cursor;
        try std.testing.expectEqual(sample[0].len, place);
        try stage.press("home");
        const at: gpuzi.testing.Point = .{ .x = code_zig.gutter + wanted + 0.1 * letter, .y = 11 };
        try stage.run(&.{ .{ .pointer_entered = at }, .{ .button_pressed = .left }, .{ .button_released = .left } });
        try std.testing.expectEqual(place, stage.model.selected()[0].cursor);
    }
}

test "a row that wraps starts where the view says" {
    var stage: Stage = undefined;
    // More than one row of wide letters, under its own indentation.
    const text = try repeated("中é", 80, "");
    defer std.testing.allocator.free(text);
    @memcpy(text[0..5], "    z");
    try stage.open("a.txt", text);
    defer stage.close();
    const letter = stage.model.letter;
    try stage.press("end");
    const row_end = stage.caret_x().?;
    try std.testing.expect(row_end > 60 * letter);
    try stage.press("right");
    try std.testing.expectEqual(1, stage.model.cursor_row());
    try std.testing.expect(stage.caret_x().? < 8 * letter);
}

test "letters that come together go in once" {
    const lines = try repeated("var a = 1;\n", 2_000, "hello()");
    defer std.testing.allocator.free(lines);
    var model: Model = .{};
    defer model.close();
    try model.open("a.js", lines[0 .. lines.len - "hello()".len]);
    // Without a frame between them, the last line has no colours yet and the bracket waits.
    try std.testing.expect(model.run(c.BLK_DO_BOTTOM, .{}));
    try std.testing.expect(model.run(c.BLK_DO_TYPE, .{ .flags = c.BLK_HOW_KEYBOARD, .text = "hello(" }));
    try expect_text(&model, lines);
}

test "undo comes back from more text than the first reserve" {
    const page = try repeated("some text of a page\n", 5_000, "");
    defer std.testing.allocator.free(page);
    var model: Model = .{};
    defer model.close();
    try model.open("a.txt", "start\n");
    for (0..60) |_| {
        try std.testing.expect(model.run(c.BLK_DO_SELECT_ALL, .{}));
        try std.testing.expect(model.run(c.BLK_DO_PASTE, .{ .text = page }));
    }
    while (model.document_info().can_undo == 1) try std.testing.expect(model.run(c.BLK_DO_UNDO, .{}));
    try expect_text(&model, "start\n");
}

test "a command changes every line of a big file" {
    const lines = try repeated("\tone\n", 40_000, "");
    defer std.testing.allocator.free(lines);
    var model: Model = .{};
    defer model.close();
    try model.open("a.txt", lines);
    try std.testing.expect(model.run(c.BLK_DO_SELECT_ALL, .{}));
    try std.testing.expect(model.run(c.BLK_DO_TAB, .{}));
    try std.testing.expect(model.run(c.BLK_DO_OUTDENT, .{}));
    try expect_text(&model, lines);
}

test "copying or cutting, and pasting over it, changes nothing" {
    for ([_][]const u8{ "copy", "cut" }) |how| {
        const is_cut = std.mem.eql(u8, how, "cut");
        var stage: Stage = undefined;
        // The first cursor is the last one of the text.
        const text = "one\ntwo\nthree";
        try stage.open("a.txt", text);
        defer stage.close();
        try stage.press("ctrl+end");
        try stage.press("ctrl+alt+up");
        try stage.press("ctrl+alt+up");
        try stage.press("shift+home");
        if (is_cut) try stage.press("ctrl+x") else try stage.press("ctrl+c");
        try expect_text(&stage.model, if (is_cut) "\n\n" else text);
        try stage.press("ctrl+v");
        try expect_text(&stage.model, text);
    }
}

test "each cursor gets its part, also if it has several lines" {
    var stage: Stage = undefined;
    const text = "a\nb\n-\na\nb";
    try stage.open("a.txt", text);
    defer stage.close();
    try stage.press("shift+down");
    try stage.press("shift+end");
    try stage.press("ctrl+d");
    try std.testing.expectEqual(2, stage.model.selected().len);
    try stage.press("ctrl+c");
    try stage.press("ctrl+v");
    try expect_text(&stage.model, text);
}

test "cutting takes out what is in the clipboard, and no more" {
    const gpa = std.testing.allocator;
    var stage: Stage = undefined;
    try stage.open("a.txt", "one\ntwo");
    defer stage.close();
    // Without a selection it is the line, which goes back above.
    try stage.press("ctrl+x");
    try expect_text(&stage.model, "two");
    try stage.press("ctrl+v");
    try expect_text(&stage.model, "one\ntwo");

    // One byte more than what is copied: it says so, and leaves everything where it is.
    std.testing.log_level = .err;
    const long = try gpa.alloc(u8, model_zig.copied_bytes_max + 1);
    defer gpa.free(long);
    for (long, 0..) |*byte, index| byte.* = if (index % 20 == 19) '\n' else 'x';
    var other: Stage = undefined;
    try other.open("a.txt", long);
    defer other.close();
    try other.press("ctrl+a");
    try other.press("ctrl+x");
    try expect_text(&other.model, long);
    // Without the last letter it fits, and all of it goes away and comes back.
    try other.press("shift+left");
    try other.press("ctrl+x");
    try expect_text(&other.model, long[long.len - 1 ..]);
    try other.press("ctrl+v");
    try expect_text(&other.model, long);
}

test "a click puts the cursor, and shift selects" {
    var stage: Stage = undefined;
    try stage.open("a.txt", "one\ntwo\nthree\n");
    defer stage.close();
    const letter = stage.model.letter;
    const at: gpuzi.testing.Point = .{ .x = code_zig.gutter + 2.1 * letter, .y = 22 + 11 };
    try stage.run(&.{ .{ .pointer_entered = at }, .{ .button_pressed = .left }, .{ .button_released = .left } });
    try std.testing.expectEqual(6, stage.model.selected()[0].cursor);
    try stage.press("shift+left");
    try stage.press("shift+left");
    const main_one = stage.model.selected()[0];
    try std.testing.expectEqual(6, main_one.anchor);
    try std.testing.expectEqual(4, main_one.cursor);
}

test "a long file is only drawn where it is seen" {
    const gpa = std.testing.allocator;
    const text = try gpa.alloc(u8, 200_000);
    defer gpa.free(text);
    for (text, 0..) |*byte, index| byte.* = if (index % 20 == 19) '\n' else 'x';
    var stage: Stage = undefined;
    try stage.open("a.txt", text);
    defer stage.close();
    try std.testing.expect(stage.count(.letter) < 2_000);
    try stage.press("ctrl+end");
    try std.testing.expectEqual(10_000, stage.model.cursor_row());
    try std.testing.expect(stage.has_caret());
}

test "a file is saved whole, with its permissions, also through a link" {
    const io = std.testing.io;
    var folder = std.testing.tmpDir(.{});
    defer folder.cleanup();
    try folder.dir.writeFile(io, .{ .sub_path = "real.txt", .data = "one\r\ntwo\r\n" });
    try folder.dir.setFilePermissions(io, "real.txt", .fromMode(0o640), .{});
    try folder.dir.symLink(io, "real.txt", "link.txt", .{});
    var room: [std.Io.Dir.max_path_bytes]u8 = undefined;
    const at = room[0..try folder.dir.realPath(io, &room)];
    var path_room: [std.Io.Dir.max_path_bytes]u8 = undefined;
    const path = try std.fmt.bufPrint(&path_room, "{s}/link.txt", .{at});
    var stage: Stage = undefined;
    try stage.open(path, "one\r\ntwo\r\n");
    defer stage.close();
    try stage.write("x");
    try stage.press("ctrl+s");
    const saved = try folder.dir.readFileAlloc(io, "real.txt", std.testing.allocator, .unlimited);
    defer std.testing.allocator.free(saved);
    try std.testing.expectEqualStrings("xone\r\ntwo\r\n", saved);
    const real = try folder.dir.statFile(io, "real.txt", .{ .follow_symlinks = false });
    try std.testing.expectEqual(0o640, real.permissions.toMode() & 0o777);
    const link = try folder.dir.statFile(io, "link.txt", .{ .follow_symlinks = false });
    try std.testing.expectEqual(.sym_link, link.kind);
}

test "find goes from one match to the next, and replaces them all" {
    var stage: Stage = undefined;
    try stage.open("a.txt", "one two\none two\none\n");
    defer stage.close();
    try stage.press("ctrl+f");
    try stage.press("ctrl+a");
    try stage.write("two");
    try std.testing.expectEqual(2, stage.model.find.state().count);
    try std.testing.expectEqual(4, stage.model.selected()[0].anchor);
    try stage.press("enter");
    try std.testing.expectEqual(12, stage.model.selected()[0].anchor);
    try stage.press("ctrl+h");
    try stage.write("2");
    try stage.press("ctrl+alt+enter");
    try expect_text(&stage.model, "one 2\none 2\none\n");
    // The keys are for the text again.
    try stage.press("escape");
    try std.testing.expect(!stage.model.find.is_open);
    try stage.press("ctrl+z");
    try expect_text(&stage.model, "one two\none two\none\n");
}

test "a fold hides its lines, and opens again" {
    var stage: Stage = undefined;
    try stage.open("a.c", "void f(void) {\n    a();\n    b();\n}\n");
    defer stage.close();
    const rows = stage.model.rows_count();
    try stage.press("ctrl+shift+[");
    try std.testing.expectEqual(rows - 2, stage.model.rows_count());
    // Its arrow, beside the number of the line.
    const at: gpuzi.testing.Point = .{ .x = code_zig.gutter - 10, .y = 11 };
    try stage.run(&.{ .{ .pointer_entered = at }, .{ .button_pressed = .left }, .{ .button_released = .left } });
    try std.testing.expectEqual(rows, stage.model.rows_count());
}

test "two clicks select a word, and three a line" {
    var stage: Stage = undefined;
    try stage.open("a.txt", "one two\nthree\n");
    defer stage.close();
    const at: gpuzi.testing.Point = .{ .x = code_zig.gutter + 5.2 * stage.model.letter, .y = 11 };
    const click = [_]gpuzi.testing.Input{ .{ .pointer_entered = at }, .{ .button_pressed = .left }, .{ .button_released = .left } };
    try stage.run(&click);
    try stage.run(&click);
    var selected = stage.model.selected()[0];
    try std.testing.expectEqual(4, selected.anchor);
    try std.testing.expectEqual(7, selected.cursor);
    try stage.run(&click);
    selected = stage.model.selected()[0];
    try std.testing.expectEqual(0, selected.anchor);
    try std.testing.expectEqual(8, selected.cursor);
}

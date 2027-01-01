//! The window without a screen: what somebody does, and what the graphics card would draw.
const std = @import("std");
const gpuzi = @import("gpuzi");
const c = @import("blinky");
const main = @import("main.zig");
const code_zig = @import("code.zig");
const look = @import("look.zig");
const page_zig = @import("page.zig");
const model_zig = @import("model.zig");
const Files = @import("files.zig").Files;
const Wake = @import("wake.zig").Wake;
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

pub const Stage = struct {
    files: Files,
    /// Of the first file.
    model: *Model,
    ui: gpuzi.Ui,
    page: gpuzi.Entity(page_zig.Page),
    app: gpuzi.testing.HeadlessApp,
    time_ns: u64,
    /// The program that has the clipboard does not answer.
    is_clipboard_slow: bool = false,

    fn open(stage: *Stage, path: []const u8, text: []const u8) !void {
        return stage.open_in(path, text, .{ .width = 900, .height = 600 });
    }

    fn open_in(stage: *Stage, path: []const u8, text: []const u8, size: anytype) !void {
        const gpa = std.testing.allocator;
        stage.time_ns = 1;
        stage.is_clipboard_slow = false;
        stage.files = try .init(gpa, std.testing.io, path);
        stage.files.has_servers = false;
        try stage.files.add(path, text);
        stage.files.current().stamp = stage.files.stamp_of(path);
        stage.model = &stage.files.current().model;
        refused = 0;
        var options = main.ui_options;
        options.on_refusal = &count_refusal;
        stage.ui = try .init(gpa, options);
        stage.page = try page_zig.show(gpa, &stage.ui, &stage.files);
        stage.app = try .init(gpa, .{
            .size = .{ .width = size.width, .height = size.height },
            .primitives_max = main.ui_options.limits.primitives,
        });
        try stage.run(&.{});
    }

    fn close(stage: *Stage) void {
        stage.app.deinit(std.testing.allocator);
        stage.ui.deinit(std.testing.allocator);
        stage.files.deinit();
    }

    /// Each run is a window of its own, which has the focus only after `focus_gained`. In one of the
    /// empty moments after each input it draws what changed.
    pub fn run(stage: *Stage, inputs: []const gpuzi.testing.Input) !void {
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
        var view = stage.ui.view();
        if (stage.is_clipboard_slow) view.clipboard = null;
        try stage.app.run(view, moments[0..count_of]);
    }

    /// It answers now.
    fn give_clipboard(stage: *Stage, text: []const u8) !void {
        stage.is_clipboard_slow = false;
        const view = stage.ui.view();
        _ = view.clipboard.?(view.context, .{ .from = .clipboard, .result = .{ .text = text } });
        try stage.run(&.{});
    }

    fn count(stage: *const Stage, kind: gpuzi.testing.PrimitiveKind) u32 {
        var found: u32 = 0;
        for (stage.app.shown()) |shape| found += @intFromBool(shape.kind == kind and stage.is_of_text(shape));
        return found;
    }

    /// Below the rows of the text is the line that says how things are.
    fn is_of_text(stage: *const Stage, shape: anytype) bool {
        return shape.bounds[1] < @as(f32, @floatFromInt(stage.model.view_settings().height));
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

    pub fn write(stage: *Stage, text: []const u8) !void {
        const key: gpuzi.testing.Key = @fromBackingInt(1);
        try stage.run(&.{
            .{ .key_pressed = .{ .key = key, .text = gpuzi.testing.KeyText.of(text).? } },
            .{ .key_released = key },
        });
    }

    /// An input method goes on with a word that is not written yet.
    pub fn compose(stage: *Stage, text: []const u8) !void {
        var moments: [12]gpuzi.testing.Moment = undefined;
        for (&moments, 0..) |*moment, index| {
            stage.time_ns += std.time.ns_per_ms;
            moment.* = .{ .time_ns = stage.time_ns };
            if (index == 1) moment.event = .{ .input = .focus_gained };
            if (index == 7) moment.event = .{ .composed = .{ .text = text } };
        }
        try stage.app.run(stage.ui.view(), &moments);
    }

    /// As when a server says something, which in a window is `wake_up`.
    fn draw_again(stage: *Stage) !void {
        {
            var page = stage.ui.lease(stage.page).?;
            defer page.release();
            var code = page.context.lease(page.value.state.code).?;
            defer code.release();
            code.value.draw_help(&code.context);
        }
        try stage.run(&.{});
    }

    /// The mouse goes there and stays for half a second.
    pub fn rest(stage: *Stage, at: gpuzi.testing.Point) !void {
        var moments: [60]gpuzi.testing.Moment = undefined;
        for (&moments, 0..) |*moment, index| {
            stage.time_ns += 10 * std.time.ns_per_ms;
            moment.* = .{ .time_ns = stage.time_ns };
            if (index == 0) moment.event = .{ .input = .focus_gained };
            if (index == 3) moment.event = .{ .input = .{ .pointer_entered = at } };
        }
        try stage.app.run(stage.ui.view(), &moments);
    }

    /// Nobody touches anything for almost half a second.
    pub fn wait(stage: *Stage) !void {
        var moments: [40]gpuzi.testing.Moment = undefined;
        for (&moments, 0..) |*moment, index| {
            stage.time_ns += 10 * std.time.ns_per_ms;
            moment.* = .{ .time_ns = stage.time_ns };
            if (index == 1) moment.event = .{ .input = .focus_gained };
        }
        try stage.app.run(stage.ui.view(), &moments);
    }

    pub fn start_guesses(stage: *Stage) !void {
        try stage.press("ctrl+shift+p");
        try stage.write("suggest the last");
        try stage.press("enter");
        try std.testing.expect(stage.files.has_guesses);
        try std.testing.expect(stage.model.guess.next_edit != null);
    }

    /// The first letter of a colour, or null.
    fn letter_of(stage: *const Stage, color: gpuzi.Color, left_max: f32) ?[2]f32 {
        for (stage.app.shown()) |shape| {
            if (shape.kind != .letter or !std.meta.eql(shape.color, color) or shape.bounds[0] > left_max) continue;
            return .{ shape.bounds[0], shape.bounds[1] };
        }
        return null;
    }

    fn has_box(stage: *const Stage, color: gpuzi.Color) bool {
        for (stage.app.shown()) |shape| {
            if (shape.kind != .letter and std.meta.eql(shape.color, color)) return true;
        }
        return false;
    }

    fn caret_top(stage: *const Stage) f32 {
        for (stage.app.shown()) |shape| {
            if (std.meta.eql(shape.color, look.caret_color)) return shape.bounds[1];
        }
        unreachable;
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
    // Without two signs together, which some fonts draw as one.
    try stage.open("a.c", "int main(void) {\n\tputs(\"中文\"); return 42;\n}\n");
    defer stage.close();
    // Four numbers of lines, the arrow of the fold, and the letters without the blanks.
    try std.testing.expectEqual(4 + 1 + 14 + 20 + 1, stage.count(.letter));
    try std.testing.expect(stage.colors() >= 5);
}

/// The look of the first letter that has one at a byte of a row, or zero.
fn look_at(model: *Model, line: u32, byte: u32) u32 {
    const frame = model.frame(line, line + 1).?;
    for (frame.rows[0..frame.rows_count]) |*one| {
        if (one.row != line) continue;
        for (frame.pieces[one.pieces..][0..one.pieces_count]) |*piece| {
            if (byte < piece.range.start or byte >= piece.range.end) continue;
            return if (piece.looks_count == 0) 0 else frame.looks[piece.looks];
        }
    }
    return 0;
}

test "a bracket gets its pair back from below the screen" {
    const line = "  a = b;\n";
    var text: std.ArrayList(u8) = .empty;
    defer text.deinit(std.testing.allocator);
    try text.appendSlice(std.testing.allocator, "function f() {\n");
    for (0..200) |_| try text.appendSlice(std.testing.allocator, line);
    try text.appendSlice(std.testing.allocator, "}\n");
    var stage: Stage = undefined;
    try stage.open("a.ts", text.items);
    defer stage.close();
    const alone = @import("help.zig").look_error;
    const bracket = "function f() ".len;
    try std.testing.expect(look_at(stage.model, 0, bracket) != alone);
    const start = "function f() {\n".len;
    try std.testing.expect(stage.model.edit(&.{.{ .start = start, .end = start, .text = "`", .text_bytes = 1 }}));
    try stage.press("down");
    try std.testing.expectEqual(alone, look_at(stage.model, 0, bracket));
    try std.testing.expect(stage.model.edit(&.{.{ .start = start, .end = start + 1, .text = null, .text_bytes = 0 }}));
    try stage.press("down");
    try std.testing.expect(look_at(stage.model, 0, bracket) != alone);
}

test "what is typed is seen" {
    var stage: Stage = undefined;
    try stage.open("a.txt", "b");
    defer stage.close();
    try std.testing.expectEqual(2, stage.count(.letter));
    try stage.write("xyz");
    try std.testing.expectEqual(5, stage.count(.letter));
}

extern fn setenv(name: [*:0]const u8, value: [*:0]const u8, is_over: c_int) c_int;
extern fn unsetenv(name: [*:0]const u8) c_int;

test "without the font of who wrote this, each letter still has one width" {
    const io = std.testing.io;
    if (@import("builtin").os.tag != .linux) return error.SkipZigTest;
    if (std.c.getenv("FONTCONFIG_FILE") != null) return error.SkipZigTest; // Somebody chose them.
    var folder = std.testing.tmpDir(.{});
    defer folder.cleanup();
    // As a computer where nobody installed the font of the one who wrote this, with the rules that
    // Fontconfig brings and none of the person.
    try folder.dir.writeFile(io, .{ .sub_path = "fonts.conf", .data =
        \\<?xml version="1.0"?><!DOCTYPE fontconfig SYSTEM "urn:fontconfig:fonts.dtd">
        \\<fontconfig><dir>/usr/share/fonts</dir>
        \\<cachedir>/var/cache/fontconfig</cachedir><cachedir prefix="xdg">fontconfig</cachedir>
        \\<include ignore_missing="yes">/etc/fonts/conf.d/45-latin.conf</include>
        \\<include ignore_missing="yes">/etc/fonts/conf.d/49-sansserif.conf</include>
        \\<include ignore_missing="yes">/etc/fonts/conf.d/60-latin.conf</include>
        \\<selectfont><rejectfont><glob>*JetBrains*</glob></rejectfont></selectfont></fontconfig>
    });
    var room: [std.Io.Dir.max_path_bytes]u8 = undefined;
    const at = room[0..try folder.dir.realPath(io, &room)];
    var path_room: [std.Io.Dir.max_path_bytes]u8 = undefined;
    const path = try std.fmt.bufPrintSentinel(&path_room, "{s}/fonts.conf", .{at}, 0);
    try std.testing.expectEqual(0, setenv("FONTCONFIG_FILE", path, 1));
    defer _ = unsetenv("FONTCONFIG_FILE");
    for ([_][]const u8{ "iiiiiiiiiiiiiiiiiiii", "WWWWWWWWWWWWWWWWWWWW" }) |line| {
        var stage: Stage = undefined;
        try stage.open("a.txt", line);
        defer stage.close();
        try stage.press("end");
        // The first one is the number of the line.
        const wide = stage.letter_x(20) - stage.letter_x(1);
        try std.testing.expectApproxEqAbs(19 * stage.model.letter, wide, 1.01);
        try std.testing.expectApproxEqAbs(20 * stage.model.letter, stage.caret_x().?, 0.51);
    }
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

/// A letter of the text that is painted: where it is, and where its picture is, which is another one
/// for each form of a letter.
const Painted = struct {
    left: f32,
    picture: [2]f32,

    fn goes_before(_: void, one: Painted, other: Painted) bool {
        return one.left < other.left;
    }
};

/// The ones of a row, from the left.
fn letters_painted(stage: *const Stage, row: u32, room: []Painted) []const Painted {
    var count: usize = 0;
    const top: f32 = @floatFromInt(row * model_zig.row_height);
    for (stage.app.shown()) |shape| {
        const middle = shape.bounds[1] + shape.bounds[3] / 2;
        if (shape.kind != .letter or middle < top or middle >= top + model_zig.row_height) continue;
        if (shape.bounds[0] < code_zig.gutter - 1) continue;
        room[count] = .{ .left = shape.bounds[0] - code_zig.gutter, .picture = shape.parameters[0..2].* };
        count += 1;
    }
    std.mem.sort(Painted, room[0..count], {}, Painted.goes_before);
    return room[0..count];
}

test "letters from right to left are where the view says" {
    var stage: Stage = undefined;
    // The same letters in the first and in the last line, and only the view knows their order.
    try stage.open("a.txt", "ab שלם cd\nx\nשלם ab\n");
    defer stage.close();
    const letter = stage.model.letter;
    var room: [32]Painted = undefined;
    // `a` and `b`, the three of the word from its last one, and `c` and `d`.
    for ([_]f32{ 0, 1, 3, 4, 5, 7, 8 }, letters_painted(&stage, 0, &room)) |column, found| {
        try std.testing.expectApproxEqAbs(column * letter, found.left, 0.35 * letter);
    }
    // A line that starts with one of them goes to the right side of the window.
    const width: f32 = @floatFromInt(stage.model.view_settings().width);
    for ([_]f32{ 6, 5, 3, 2, 1 }, letters_painted(&stage, 2, &room)) |column, found| {
        try std.testing.expectApproxEqAbs(width - column * letter, found.left, 0.35 * letter + 1);
    }
    // To the right until the word, and inside of it to the left.
    for ([_]f32{ 1, 2, 3, 5, 4, 3, 7 }) |column| {
        try stage.press("right");
        try std.testing.expectApproxEqAbs(column * letter, stage.caret_x().?, 1);
    }
    // A click over the first letter of the word, which is its last one from the left.
    const at: gpuzi.testing.Point = .{ .x = code_zig.gutter + 5.9 * letter, .y = 11 };
    try stage.run(&.{ .{ .pointer_entered = at }, .{ .button_pressed = .left }, .{ .button_released = .left } });
    try std.testing.expectEqual(3, stage.model.selected()[0].cursor);
    // The cursor at the start of a line from right to left is still seen.
    try stage.press("down");
    try stage.press("down");
    try stage.press("home");
    try std.testing.expectApproxEqAbs(width - 2, stage.caret_x().?, 1);
}

test "letters from right to left with marks are where the view says" {
    // Where each of the four letters ends in the text, with its marks.
    const samples = [_]struct { []const u8, [4]u64 }{
        .{ "كَتَبَتْ", .{ 4, 8, 12, 16 } },
        .{ "שָׁלוֹם", .{ 6, 8, 12, 14 } },
    };
    for (samples) |sample| {
        errdefer std.debug.print("in {s}\n", .{sample[0]});
        // The same letter after it, which is at its left, and at the start of the next line.
        var text: [128]u8 = undefined;
        var stage: Stage = undefined;
        try stage.open("a.txt", try std.fmt.bufPrint(&text, "{s}x\nx", .{sample[0]}));
        defer stage.close();
        const letter = stage.model.letter;
        const width: f32 = @floatFromInt(stage.model.view_settings().width);
        var room: [2][32]Painted = undefined;
        const first = letters_painted(&stage, 0, &room[0])[0];
        const alone = letters_painted(&stage, 1, &room[1])[0];
        try std.testing.expectEqual(alone.picture, first.picture);
        try std.testing.expectApproxEqAbs(width - 5 * letter + alone.left, first.left, 1.01);
        // A click in the left half of a letter goes after it and its marks.
        for (sample[1], 1..) |end, count| {
            const x = width - (@as(f32, @floatFromInt(count)) - 0.1) * letter;
            const at: gpuzi.testing.Point = .{ .x = code_zig.gutter + x, .y = 11 };
            try stage.run(&.{ .{ .pointer_entered = at }, .{ .button_pressed = .left }, .{ .button_released = .left } });
            try std.testing.expectEqual(end, stage.model.selected()[0].cursor);
            if (end == sample[0].len) break;
            try std.testing.expectApproxEqAbs(width - @as(f32, @floatFromInt(count)) * letter, stage.caret_x().?, 0.51);
        }
    }
}

test "a selection from right to left is in two places" {
    var stage: Stage = undefined;
    try stage.open("a.txt", "ab שלם cd\nx");
    defer stage.close();
    const letter = stage.model.letter;
    // `b`, the blank and the first letter of the word.
    _ = stage.model.run(c.BLK_DO_MOVE_TO, .{ .place = 1 });
    _ = stage.model.run(c.BLK_DO_MOVE_TO, .{ .place = 5, .flags = c.BLK_HOW_SELECTING });
    try stage.draw_again();
    try expect_boxes(&stage, look.selection_color, letter, &.{ .{ 1, 2 }, .{ 5, 1 } });
}

/// The boxes of a colour, from the start of the text and in letters: where each one is, and its width.
fn expect_boxes(stage: *const Stage, color: gpuzi.Color, letter: f32, wanted: []const [2]f32) !void {
    var count: usize = 0;
    for (stage.app.shown()) |shape| {
        if (shape.kind == .letter or !std.meta.eql(shape.color, color)) continue;
        if (count < wanted.len) {
            try std.testing.expectApproxEqAbs(wanted[count][0] * letter, shape.bounds[0] - code_zig.gutter, 1);
            try std.testing.expectApproxEqAbs(wanted[count][1] * letter, shape.bounds[2], 1);
        }
        count += 1;
    }
    try std.testing.expectEqual(wanted.len, count);
}

test "Vim over letters from right to left" {
    var own: Project = undefined;
    // The second row of the same line does not start where the line does.
    const text = try repeated("ab שלם cd ", 13, "\n");
    defer std.testing.allocator.free(text);
    text["ab שלם cd".len] = '\n';
    try open_with_vim(&own, &.{.{ "one.txt", text }});
    defer own.close();
    const stage = &own.stage;
    const letter = stage.model.letter;
    try expect_boxes(stage, look.caret_block_color, letter, &.{.{ 0, 1 }});
    // Over the first letter of the word, which is the one at its right, and over the next one.
    for ("lll") |key| try stage.write(&.{key});
    try expect_boxes(stage, look.caret_block_color, letter, &.{.{ 5, 1 }});
    try stage.write("l");
    try expect_boxes(stage, look.caret_block_color, letter, &.{.{ 4, 1 }});
    // What a search finds, in every row.
    try stage.write(":");
    try stage.write("set hlsearch");
    try stage.press("enter");
    try stage.write("/");
    try stage.write("ל");
    try stage.press("enter");
    var found: u32 = 0;
    for (stage.app.shown()) |shape| {
        if (shape.kind == .letter) continue;
        const is_match = std.meta.eql(shape.color, look.match_color) or std.meta.eql(shape.color, look.current_color);
        if (!is_match) continue;
        found += 1;
        try std.testing.expectApproxEqAbs(letter, shape.bounds[2], 1);
        // The one in the middle of its word, in the columns that repeat.
        const column = (shape.bounds[0] - code_zig.gutter) / letter;
        const row = @as(u32, @intFromFloat(shape.bounds[1])) / model_zig.row_height;
        if (row < 2) try std.testing.expectApproxEqAbs(4, @mod(column, 10), 0.2);
    }
    try std.testing.expectEqual(13, found);
}

test "a search finds the first letter of the only line, from right to left" {
    var own: Project = undefined;
    try open_with_vim(&own, &.{.{ "one.txt", "שלם" }});
    defer own.close();
    const stage = &own.stage;
    const letter = stage.model.letter;
    const width: f32 = @floatFromInt(stage.model.view_settings().width);
    try stage.write(":");
    try stage.write("set hlsearch");
    try stage.press("enter");
    try stage.write("/");
    try stage.write("ש");
    try stage.press("enter");
    try expect_boxes(stage, look.current_color, letter, &.{.{ width / letter - 1, 1 }});
}

test "a suggestion in letters from right to left" {
    var stage: Stage = undefined;
    try stage.open("a.txt", "שלם ab\n\nab שלם cd\n");
    defer stage.close();
    try stage.start_guesses();
    try stage.press("ctrl+shift+right");
    try stage.write("דג");
    try stage.wait();
    const model = stage.model;
    const shown = model.guess.show(model, 0).?;
    var letters: u32 = 0;
    for (shown.boxes[0..shown.boxes_count]) |box| {
        if (box.text_bytes == 0) continue;
        letters += 1;
        try std.testing.expectEqual(c.BLK_BOX_TEXT_FROM_RIGHT, box.kind);
        // Its two letters are painted inside of its box.
        const row = @as(u32, @intCast(box.top)) / model_zig.row_height;
        var room: [64]Painted = undefined;
        var inside: u32 = 0;
        for (letters_painted(&stage, row, &room)) |one| {
            const left = one.left - @as(f32, @floatFromInt(box.left));
            if (left > -0.5 * model.letter and left < 2 * model.letter) inside += 1;
        }
        try std.testing.expect(inside >= 2);
    }
    try std.testing.expect(letters > 0);
    try stage.press("tab");
    try stage.press("tab");
    try expect_text(model, "דג ab\n\nab דג cd\n");
}

test "a bracket from right to left shows its other side, and a word in Arabic is joined" {
    var stage: Stage = undefined;
    try stage.open("a.txt", "( )\nש(ש)ש\nبيت\nب ي ت\n");
    defer stage.close();
    var rooms: [4][16]Painted = undefined;
    var rows: [4][]const Painted = undefined;
    for (&rows, &rooms, 0..) |*row, *room, index| row.* = letters_painted(&stage, @intCast(index), room);
    try std.testing.expectEqual(2, rows[0].len);
    try std.testing.expectEqual(5, rows[1].len);
    // From the left: a letter, the end of the bracket, a letter, and its start.
    try std.testing.expect(!std.meta.eql(rows[0][0].picture, rows[0][1].picture));
    try std.testing.expectEqual(rows[0][0].picture, rows[1][1].picture);
    try std.testing.expectEqual(rows[0][1].picture, rows[1][3].picture);
    // The same letters, together and apart.
    try std.testing.expectEqual(rows[3].len, rows[2].len);
    for (rows[2], rows[3]) |joined, alone| {
        try std.testing.expect(!std.meta.eql(joined.picture, alone.picture));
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
        try expect_text(stage.model, if (is_cut) "\n\n" else text);
        try stage.press("ctrl+v");
        try expect_text(stage.model, text);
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
    try expect_text(stage.model, text);
}

test "cutting takes out what is in the clipboard, and no more" {
    const gpa = std.testing.allocator;
    var stage: Stage = undefined;
    try stage.open("a.txt", "one\ntwo");
    defer stage.close();
    // Without a selection it is the line, which goes back above.
    try stage.press("ctrl+x");
    try expect_text(stage.model, "two");
    try stage.press("ctrl+v");
    try expect_text(stage.model, "one\ntwo");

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
    try expect_text(other.model, long);
    // Without the last letter it fits, and all of it goes away and comes back.
    try other.press("shift+left");
    try other.press("ctrl+x");
    try expect_text(other.model, long[long.len - 1 ..]);
    try other.press("ctrl+v");
    try expect_text(other.model, long);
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

/// What happens so many hundredths of a second after the start.
const Later = struct { u32, gpuzi.testing.Input };

/// All of it is one run, as each one is a window of its own, where no button is down.
fn run_later(stage: *Stage, inputs: []const Later, hundredths: u32) !void {
    var moments: [400]gpuzi.testing.Moment = undefined;
    for (moments[0..hundredths], 0..) |*moment, index| {
        stage.time_ns += 10 * std.time.ns_per_ms;
        moment.* = .{ .time_ns = stage.time_ns };
        for (inputs) |input| {
            if (input[0] == index) moment.event = .{ .input = input[1] };
        }
    }
    try stage.app.run(stage.ui.view(), moments[0..hundredths]);
}

const drag_lines = 400;

/// The button goes down in a row, and the mouse goes away. Where the cursor is then, and how high it is on the screen.
fn drag_away(is_from_end: bool, presses: u32, away_y: f32, more: []const Later, hundredths: u32) !struct { u32, f32 } {
    const gpa = std.testing.allocator;
    const text = try repeated("some words\n", drag_lines, "");
    defer gpa.free(text);
    var stage: Stage = undefined;
    try stage.open("a.txt", text);
    defer stage.close();
    if (is_from_end) try stage.press("ctrl+end");
    const at: gpuzi.testing.Point = .{ .x = code_zig.gutter + 2.1 * stage.model.letter, .y = 5 * 22 + 11 };
    var inputs: [20]Later = undefined;
    inputs[0] = .{ 1, .focus_gained };
    inputs[1] = .{ 4, .{ .pointer_entered = at } };
    for (0..presses) |press| {
        const when: u32 = @intCast(6 + 4 * press);
        inputs[2 + 2 * press] = .{ when, .{ .button_pressed = .left } };
        inputs[3 + 2 * press] = .{ when + 2, .{ .button_released = .left } };
    }
    const count = 1 + 2 * presses; // The last one stays down.
    inputs[count] = .{ 20, .{ .pointer_moved = .{ .x = at.x, .y = away_y } } };
    @memcpy(inputs[count + 1 ..][0..more.len], more);
    try run_later(&stage, inputs[0 .. count + 1 + more.len], hundredths);
    try std.testing.expect(stage.model.selected()[0].anchor != stage.model.selected()[0].cursor);
    return .{ stage.model.cursor_row(), stage.caret_top() };
}

test "a drag out of the text takes it along, also while the mouse is still" {
    // The window has 600 pixels, and the line that says how things are is at the bottom of it.
    for ([_]f32{ 595, 2_000 }) |away_y| {
        const half = try drag_away(false, 1, away_y, &.{}, 70);
        const whole = try drag_away(false, 1, away_y, &.{}, 120);
        // 30 rows each second, and the last one is seen.
        try std.testing.expect(whole[0] - half[0] >= 13 and whole[0] - half[0] <= 17);
        for ([_]f32{ half[1], whole[1] }) |top| try std.testing.expect(top > 20 * 22 and top < 27 * 22);
        // It ends with the button, and in the text it goes to where the mouse is.
        const up = try drag_away(false, 1, away_y, &.{.{ 70, .{ .button_released = .left } }}, 250);
        try std.testing.expect(up[0] - half[0] <= 1);
        const back = try drag_away(false, 1, away_y, &.{.{ 70, .{ .pointer_moved = .{ .x = 200, .y = 10 * 22 + 11 } } }}, 250);
        try std.testing.expect(back[0] < half[0] and back[1] > 9 * 22 and back[1] < 12 * 22);
    }
    // Up, and the two ends of the text.
    const up = try drag_away(true, 1, -50, &.{}, 120);
    try std.testing.expect(up[0] < drag_lines - 40 and up[0] > drag_lines - 70);
    try std.testing.expect(up[1] < 2 * 22);
    try std.testing.expectEqual(0, (try drag_away(false, 1, -50, &.{}, 120))[0]);
    // By words and by lines too.
    for ([_]u32{ 2, 3 }) |presses| {
        try std.testing.expect((try drag_away(false, presses, 2_000, &.{}, 120))[0] > 45);
        try std.testing.expect((try drag_away(true, presses, -50, &.{}, 120))[0] < drag_lines - 40);
    }
}

test "a drag ends when another file is shown" {
    const gpa = std.testing.allocator;
    const text = try repeated("some words\n", drag_lines, "");
    defer gpa.free(text);
    var stage: Stage = undefined;
    try stage.open("a.txt", text);
    defer stage.close();
    try stage.files.add("b.txt", text);
    const second = &stage.files.current().model;
    const first = stage.model;
    try stage.press("ctrl+tab");
    try std.testing.expect(&stage.files.current().model == first);
    const at: gpuzi.testing.Point = .{ .x = code_zig.gutter + 2.1 * first.letter, .y = 5 * 22 + 11 };
    const tab = gpuzi.testing.stroke("ctrl+tab");
    const key: gpuzi.testing.Key = @fromBackingInt(1);
    try run_later(&stage, &.{
        .{ 1, .focus_gained },
        .{ 4, .{ .pointer_entered = at } },
        .{ 6, .{ .button_pressed = .left } },
        .{ 20, .{ .pointer_moved = .{ .x = at.x, .y = 2_000 } } },
        .{ 70, .{ .modifiers_changed = tab.modifiers } },
        .{ 72, .{ .key_pressed = .{ .key = key, .stroke = tab } } },
        .{ 74, .{ .key_released = key } },
        .{ 90, .{ .pointer_moved = .{ .x = at.x, .y = 1_000 } } },
        .{ 95, .{ .pointer_moved = .{ .x = at.x, .y = 200 } } },
    }, 200);
    try std.testing.expect(&stage.files.current().model == second);
    try std.testing.expectEqual(second.selected()[0].anchor, second.selected()[0].cursor);
    const row = first.cursor_row();
    try std.testing.expect(row > 30 and row < 50);
}

test "with alt the mouse is of the last cursor, and the others stay" {
    for ([_]bool{ false, true }) |is_alt_up| {
        var stage: Stage = undefined;
        try stage.open("a.txt", "abc def ghi\nsecond line\nthird one\n");
        defer stage.close();
        const letter = stage.model.letter;
        const first: gpuzi.testing.Point = .{ .x = code_zig.gutter + 5.1 * letter, .y = 11 };
        const at: gpuzi.testing.Point = .{ .x = code_zig.gutter + 3.1 * letter, .y = 2 * 22 + 11 };
        try stage.run(&.{ .{ .pointer_entered = first }, .{ .button_pressed = .left }, .{ .button_released = .left } });
        const alt = gpuzi.testing.stroke("alt+up").modifiers;
        const none = gpuzi.testing.stroke("up").modifiers;
        // Two presses take the word, and the mouse moves before the button is up.
        try stage.run(&.{
            .{ .modifiers_changed = alt },
            .{ .pointer_entered = at },
            .{ .button_pressed = .left },
            .{ .button_released = .left },
            .{ .button_pressed = .left },
            .{ .modifiers_changed = if (is_alt_up) none else alt },
            .{ .pointer_moved = .{ .x = at.x + 1, .y = at.y } },
            .{ .button_released = .left },
        });
        try std.testing.expectEqual(2, stage.model.selected().len);
        try stage.write("#");
        try expect_text(stage.model, "abc d#ef ghi\nsecond line\n# one\n");
    }
}

test "shift is still down after a capital letter" {
    var stage: Stage = undefined;
    try stage.open("a.txt", "abc\ndef\n");
    defer stage.close();
    try stage.press("right");
    try stage.press("right");
    try stage.press("shift+backspace");
    try expect_text(stage.model, "ac\ndef\n");
    try stage.press("ctrl+shift+end");
    try std.testing.expectEqual(1, stage.model.selected()[0].anchor);
    try std.testing.expectEqual(7, stage.model.selected()[0].cursor);
    try stage.press("shift+escape");
    try std.testing.expectEqual(7, stage.model.selected()[0].anchor);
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

fn expect_file(folder: std.Io.Dir, path: []const u8, text: []const u8) !void {
    const saved = try folder.readFileAlloc(std.testing.io, path, std.testing.allocator, .unlimited);
    defer std.testing.allocator.free(saved);
    try std.testing.expectEqualStrings(text, saved);
}

test "a file with two names, or in a folder that is not for us, is written over" {
    const io = std.testing.io;
    var folder = std.testing.tmpDir(.{ .iterate = true });
    defer folder.cleanup();
    try folder.dir.writeFile(io, .{ .sub_path = "one.txt", .data = "one\ntwo\n" });
    try folder.dir.hardLink("one.txt", folder.dir, "other.txt", io, .{});
    var room: [std.Io.Dir.max_path_bytes]u8 = undefined;
    const at = room[0..try folder.dir.realPath(io, &room)];
    var path_room: [std.Io.Dir.max_path_bytes]u8 = undefined;
    const path = try std.fmt.bufPrint(&path_room, "{s}/one.txt", .{at});
    var stage: Stage = undefined;
    try stage.open(path, "one\ntwo\n");
    defer stage.close();
    try stage.press("delete");
    try stage.press("ctrl+s");
    try expect_file(folder.dir, "one.txt", "ne\ntwo\n");
    try expect_file(folder.dir, "other.txt", "ne\ntwo\n");
    try folder.dir.deleteFile(io, "other.txt");
    try folder.dir.setPermissions(io, .fromMode(0o555));
    defer folder.dir.setPermissions(io, .fromMode(0o755)) catch {};
    try stage.press("delete");
    try stage.press("ctrl+s");
    try expect_message(&stage, "Saved");
    try expect_file(folder.dir, "one.txt", "e\ntwo\n");
}

/// A disk of 64 KB over a folder, which only this process sees. False where a person may not do it.
fn mount_small_disk(folder: [*:0]const u8) bool {
    const linux = std.os.linux;
    var room: [2][64]u8 = undefined;
    const user = std.fmt.bufPrint(&room[0], "0 {d} 1", .{linux.getuid()}) catch return false;
    const group = std.fmt.bufPrint(&room[1], "0 {d} 1", .{linux.getgid()}) catch return false;
    if (linux.errno(linux.unshare(linux.CLONE.NEWUSER | linux.CLONE.NEWNS)) != .SUCCESS) return false;
    const names = [_][]const u8{ "setgroups", "uid_map", "gid_map" };
    for (names, [_][]const u8{ "deny", user, group }) |name, text| {
        var path: [32]u8 = undefined;
        const at = std.fmt.bufPrint(&path, "/proc/self/{s}", .{name}) catch return false;
        const file = std.Io.Dir.cwd().openFile(std.testing.io, at, .{ .mode = .write_only }) catch return false;
        defer file.close(std.testing.io);
        file.writeStreamingAll(std.testing.io, text) catch return false;
    }
    return linux.errno(linux.mount("none", folder, "tmpfs", 0, @intFromPtr("size=64k"))) == .SUCCESS;
}

/// Two names for one file, which cannot get another one in its place.
fn save_on_a_full_disk(folder: []const u8) !void {
    const io = std.testing.io;
    const gpa = std.testing.allocator;
    var disk = try std.Io.Dir.cwd().openDir(io, folder, .{});
    defer disk.close(io);
    const old = try repeated("one\n", 5_000, "");
    defer gpa.free(old);
    const new = try repeated("two\n", 25_000, "");
    defer gpa.free(new);
    try disk.writeFile(io, .{ .sub_path = "one.txt", .data = old });
    try disk.hardLink("one.txt", disk, "other.txt", io, .{});
    var room: [std.Io.Dir.max_path_bytes]u8 = undefined;
    const path = try std.fmt.bufPrint(&room, "{s}/one.txt", .{folder});
    var files: Files = try .init(gpa, io, path);
    defer files.deinit();
    files.has_servers = false;
    try files.open(path);
    try std.testing.expect(files.current().model.replace_text(new));
    for (0..2) |_| {
        try std.testing.expectError(error.NoSpaceLeft, files.save());
        try expect_file(disk, "one.txt", old);
        try expect_file(disk, "other.txt", old);
    }
    // And there is room for less.
    try std.testing.expect(files.current().model.replace_text("two\n"));
    try files.save();
    try expect_file(disk, "other.txt", "two\n");
}

test "a full disk takes nothing away, and nobody else is blamed" {
    const linux = std.os.linux;
    if (@import("builtin").os.tag != .linux) return error.SkipZigTest;
    var folder = std.testing.tmpDir(.{});
    defer folder.cleanup();
    var room: [std.Io.Dir.max_path_bytes + 1]u8 = undefined;
    const size = try folder.dir.realPath(std.testing.io, room[0 .. room.len - 1]);
    room[size] = 0;
    // The disk goes away with a process of its own.
    const child = std.c.fork();
    try std.testing.expect(child >= 0);
    if (child == 0) {
        if (!mount_small_disk(room[0..size :0])) std.c._exit(77);
        save_on_a_full_disk(room[0..size]) catch |failure| {
            std.debug.print("On a full disk: {t}\n", .{failure});
            std.c._exit(1);
        };
        std.c._exit(0);
    }
    var status: c_int = 0;
    try std.testing.expectEqual(child, std.c.waitpid(child, &status, 0));
    const ended: u32 = @bitCast(status);
    try std.testing.expect(linux.W.IFEXITED(ended));
    if (linux.W.EXITSTATUS(ended) == 77) return error.SkipZigTest;
    try std.testing.expectEqual(0, linux.W.EXITSTATUS(ended));
}

test "a file that is saved keeps what other programs keep with it" {
    const io = std.testing.io;
    const linux = std.os.linux;
    if (@import("builtin").os.tag != .linux) return error.SkipZigTest;
    var folder = std.testing.tmpDir(.{});
    defer folder.cleanup();
    try folder.dir.writeFile(io, .{ .sub_path = "one.txt", .data = "one\n" });
    var room: [std.Io.Dir.max_path_bytes + 1]u8 = undefined;
    const at = room[0..try folder.dir.realPath(io, &room)];
    var path_room: [std.Io.Dir.max_path_bytes]u8 = undefined;
    const path = try std.fmt.bufPrintSentinel(&path_room, "{s}/one.txt", .{at}, 0);
    // The user 1234 may read and write it, and the group only read it.
    const list = "\x02\x00\x00\x00" ++ "\x01\x00\x06\x00\xff\xff\xff\xff" ++
        "\x02\x00\x06\x00\xd2\x04\x00\x00" ++ "\x04\x00\x04\x00\xff\xff\xff\xff" ++
        "\x10\x00\x06\x00\xff\xff\xff\xff" ++ "\x20\x00\x00\x00\xff\xff\xff\xff";
    const all = [_][2][:0]const u8{ .{ "system.posix_acl_access", list }, .{ "user.note", "mine" } };
    for (all) |one| {
        const done = linux.setxattr(path, one[0], one[1].ptr, one[1].len, 0);
        if (linux.errno(done) == .OPNOTSUPP) return error.SkipZigTest;
        try std.testing.expectEqual(.SUCCESS, linux.errno(done));
    }
    var stage: Stage = undefined;
    try stage.open(path, "one\n");
    defer stage.close();
    try stage.press("delete");
    try stage.press("ctrl+s");
    try expect_file(folder.dir, "one.txt", "ne\n");
    for (all) |one| {
        var found: [128]u8 = undefined;
        const size = linux.getxattr(path, one[0], &found, found.len);
        try std.testing.expectEqual(.SUCCESS, linux.errno(size));
        try std.testing.expectEqualStrings(one[1], found[0..size]);
    }
}

test "a file that is saved is still of its group" {
    const io = std.testing.io;
    const linux = std.os.linux;
    var groups: [64]linux.gid_t = undefined;
    const count = linux.getgroups(groups.len, &groups);
    if (linux.errno(count) != .SUCCESS) return error.SkipZigTest;
    const other = for (groups[0..count]) |group| {
        if (group != linux.getegid()) break group;
    } else return error.SkipZigTest;
    var folder = std.testing.tmpDir(.{});
    defer folder.cleanup();
    try folder.dir.writeFile(io, .{ .sub_path = "one.txt", .data = "one\n" });
    const file = try folder.dir.openFile(io, "one.txt", .{});
    defer file.close(io);
    try file.setOwner(io, null, other);
    var room: [std.Io.Dir.max_path_bytes]u8 = undefined;
    const at = room[0..try folder.dir.realPath(io, &room)];
    var path_room: [std.Io.Dir.max_path_bytes]u8 = undefined;
    const path = try std.fmt.bufPrint(&path_room, "{s}/one.txt", .{at});
    var stage: Stage = undefined;
    try stage.open(path, "one\n");
    defer stage.close();
    try stage.press("delete");
    try stage.press("ctrl+s");
    try expect_file(folder.dir, "one.txt", "ne\n");
    const saved = try folder.dir.openFile(io, "one.txt", .{});
    defer saved.close(io);
    var known: linux.Statx = undefined;
    _ = linux.statx(saved.handle, "", linux.AT.EMPTY_PATH, .{ .GID = true }, &known);
    try std.testing.expectEqual(other, known.gid);
}

test "a file that needs tabs starts with them" {
    var stage: Stage = undefined;
    try stage.open("Makefile", "all:");
    defer stage.close();
    try stage.press("ctrl+end");
    try stage.press("enter");
    try stage.press("tab");
    try stage.write("x");
    try expect_text(stage.model, "all:\n\tx");
}

test "too many matches for one command are said" {
    const text = try std.testing.allocator.alloc(u8, 400_000);
    defer std.testing.allocator.free(text);
    for (text, 0..) |*letter, index| letter.* = if (index % 4 == 0) 'a' else '-';
    var stage: Stage = undefined;
    try stage.open("a.txt", text);
    defer stage.close();
    try stage.press("ctrl+h");
    try stage.press("ctrl+f");
    try stage.press("ctrl+a");
    try stage.write("a");
    try stage.press("ctrl+alt+enter");
    try expect_message(&stage, "Too many matches. Nothing was replaced");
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
    try expect_text(stage.model, "one 2\none 2\none\n");
    // The keys are for the text again.
    try stage.press("escape");
    try std.testing.expect(!stage.model.find.is_open);
    try stage.press("ctrl+z");
    try expect_text(stage.model, "one two\none two\none\n");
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

const folded_text = "a\n\tb\n\tc\n\tc2\nd\n\te";

test "what is folded opens where a cursor goes" {
    var stage: Stage = undefined;
    try stage.open("a.md", folded_text);
    defer stage.close();
    const rows = stage.model.rows_count();
    try std.testing.expect(stage.model.fold(c.BLK_FOLDS_DO_FOLD_ALL));
    try std.testing.expectEqual(rows - 4, stage.model.rows_count());
    try stage.press("ctrl+f");
    // The word where the cursor was.
    try stage.press("backspace");
    try stage.write("c2");
    try stage.press("enter");
    // The first fold is open, and the other one is not.
    try std.testing.expectEqual(rows - 1, stage.model.rows_count());
    try std.testing.expectEqual(3, stage.model.cursor_row());
    try stage.press("escape");
    try std.testing.expect(stage.model.fold(c.BLK_FOLDS_DO_FOLD_ALL));
    // Undo goes to where the text changes.
    try stage.press("ctrl+home");
    try std.testing.expectEqual(rows - 4, stage.model.rows_count());
    try std.testing.expect(stage.model.edit(&.{.{ .start = 3, .end = 4, .text = null, .text_bytes = 0 }}));
    try stage.press("ctrl+z");
    try expect_text(stage.model, folded_text);
    try std.testing.expect(!stage.model.open_to_cursors());
}

test "a fold whose lines were deleted has no arrow" {
    var model: Model = .{};
    defer model.close();
    try model.open("a.c", "void f(void) {\n    a();\n    b();\n}\n");
    var state: u32 = c.BLK_FOLDS_MORE;
    while (state == c.BLK_FOLDS_MORE) try model_zig.check(c.blk_folds_step(model.folds, &state));
    try std.testing.expect(model.fold_at(0) != null);
    try std.testing.expect(model.edit(&.{.{ .start = 13, .end = 34, .text = null, .text_bytes = 0 }}));
    try std.testing.expectEqual(null, model.fold_at(0));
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

/// A folder with some files, and the window over the first one.
pub const Project = struct {
    folder: std.testing.TmpDir,
    room: [std.Io.Dir.max_path_bytes]u8,
    at: []const u8,
    command: [std.Io.Dir.max_path_bytes + 1]u8,
    stage: Stage,

    pub fn open(own: *Project, files: []const [2][]const u8) !void {
        own.folder = std.testing.tmpDir(.{});
        errdefer own.folder.cleanup();
        for (files) |one| try own.write(one[0], one[1]);
        own.at = own.room[0..try own.folder.dir.realPath(std.testing.io, &own.room)];
        // A project of its own: without it the window would work on the repository that it is in.
        const made = try std.process.run(std.testing.allocator, std.testing.io, .{ .argv = &.{ "git", "init", "-q", own.at } });
        defer std.testing.allocator.free(made.stdout);
        defer std.testing.allocator.free(made.stderr);
        try std.testing.expectEqualStrings("", made.stderr);
        var room: [std.Io.Dir.max_path_bytes]u8 = undefined;
        try own.stage.open(try std.fmt.bufPrint(&room, "{s}/nothing", .{own.at}), "");
        own.stage.files.has_servers = true;
        // It runs in the folder of the project, so it is a whole path.
        const pretend = @import("test_paths").pretend_server;
        const size = try std.Io.Dir.cwd().realPathFile(std.testing.io, pretend, own.command[0 .. own.command.len - 1]);
        own.command[size] = 0;
        own.stage.files.command = own.command[0..size :0];
        try own.show(files[0][0]);
        try std.testing.expectEqualStrings(own.at, own.stage.files.folder);
        // The one that no file has goes away.
        own.stage.files.remove(0);
    }

    pub fn write(own: *Project, name: []const u8, text: []const u8) !void {
        try own.folder.dir.writeFile(std.testing.io, .{ .sub_path = name, .data = text });
    }

    /// Opens it and puts it in the window.
    pub fn show(own: *Project, name: []const u8) !void {
        var room: [std.Io.Dir.max_path_bytes]u8 = undefined;
        try own.stage.files.open(try std.fmt.bufPrint(&room, "{s}/{s}", .{ own.at, name }));
        own.stage.model = &own.stage.files.current().model;
        // The window goes from the one before it to it.
        own.stage.files.step(false);
        try own.stage.press("ctrl+tab");
    }

    pub fn start_vim(own: *Project) !void {
        try own.stage.press("ctrl+shift+p");
        try own.stage.write("vim");
        try own.stage.press("enter");
        try std.testing.expect(own.stage.files.vim != null);
    }

    pub fn close(own: *Project) void {
        own.stage.close();
        own.folder.cleanup();
    }
};

test "several files, each one with its text and its cursor" {
    var own: Project = undefined;
    try own.open(&.{ .{ "one.txt", "one\n" }, .{ "two.txt", "two\n" } });
    defer own.close();
    const stage = &own.stage;
    try stage.press("end");
    try own.show("two.txt");
    try stage.write("x");
    try expect_text(stage.model, "xtwo\n");
    try stage.press("ctrl+tab");
    try std.testing.expectEqual(0, stage.files.at);
    const first = &stage.files.current().model;
    try expect_text(first, "one\n");
    try std.testing.expectEqual(3, first.selected()[0].cursor);
    try stage.write("y");
    try expect_text(first, "oney\n");
    // The first time it says that there are changes, and the second one it closes.
    try stage.press("ctrl+w");
    try std.testing.expectEqual(2, stage.files.list.items.len);
    try stage.press("ctrl+w");
    try std.testing.expectEqual(1, stage.files.list.items.len);
    try expect_text(&stage.files.current().model, "xtwo\n");
    // The window always has one.
    try stage.press("ctrl+w");
    try stage.press("ctrl+w");
    try std.testing.expectEqual(1, stage.files.list.items.len);
}

test "a file whose lines end in two ways says what saving leaves" {
    var own: Project = undefined;
    try own.open(&.{.{ "one.txt", "a\r\nb\nc\r\nd\re\r\n" }});
    defer own.close();
    const stage = &own.stage;
    const leaves = "Its lines end in two ways: saving leaves only ";
    try expect_below(&own, leaves ++ "CRLF");
    try own.write("two.txt", "a\nb\nc\r\n");
    try own.show("two.txt");
    try expect_below(&own, leaves ++ "LF");
    try own.write("three.txt", "a\r\nb\r\n");
    try own.show("three.txt");
    try expect_below(&own, "");
    // Another program leaves it with both.
    try own.write("three.txt", "a\r\nb\r\nc\n");
    try std.testing.expectEqual(.read, stage.files.look());
    try expect_below(&own, leaves ++ "CRLF");
    // Until something changes, and once it is saved it is not so any more.
    try stage.write("x");
    try expect_below(&own, "");
    try stage.press("ctrl+s");
    try expect_file(own.folder.dir, "three.txt", "xa\r\nb\r\nc\r\n");
    try std.testing.expectEqual(null, stage.files.current().mixed_content);
}

test "a line that is copied in a file goes above the line of another one" {
    for ([_]bool{ false, true }) |is_cut| {
        var own: Project = undefined;
        try own.open(&.{ .{ "one.txt", "whole line\nsecond\n" }, .{ "two.txt", "one two\nthree\nfour\n" } });
        defer own.close();
        const stage = &own.stage;
        try own.show("two.txt");
        for (0..3) |_| try stage.press("right");
        try stage.press("ctrl+tab");
        if (is_cut) try stage.press("ctrl+x") else try stage.press("ctrl+c");
        try expect_text(&stage.files.current().model, if (is_cut) "second\n" else "whole line\nsecond\n");
        if (is_cut) {
            try stage.press("ctrl+tab");
        } else {
            // What was copied is there without its file.
            try stage.press("ctrl+w");
            try std.testing.expectEqual(1, stage.files.list.items.len);
        }
        try stage.press("ctrl+v");
        try expect_text(stage.model, "whole line\none two\nthree\nfour\n");
        try std.testing.expectEqual("whole line\none".len, stage.model.selected()[0].cursor);
    }
}

test "each cursor of another file gets its part, also if it has several lines" {
    var own: Project = undefined;
    try own.open(&.{ .{ "one.txt", "a\nb\n-\na\nb" }, .{ "two.txt", "x\nx" } });
    defer own.close();
    const stage = &own.stage;
    try stage.press("shift+down");
    try stage.press("shift+end");
    try stage.press("ctrl+d");
    try std.testing.expectEqual(2, stage.model.selected().len);
    try stage.press("ctrl+c");
    try own.show("two.txt");
    try stage.press("shift+right");
    try stage.press("ctrl+d");
    try std.testing.expectEqual(2, stage.model.selected().len);
    try stage.press("ctrl+v");
    try expect_text(stage.model, "a\nb\na\nb");
    // The text of another program is not a line, whatever was copied before.
    try own.show("one.txt");
    try stage.press("escape");
    try stage.press("ctrl+c");
    try own.show("two.txt");
    try stage.press("escape");
    try stage.press("ctrl+end");
    stage.is_clipboard_slow = true;
    try stage.press("ctrl+v");
    try stage.give_clipboard("z\n");
    try expect_text(stage.model, "a\nb\na\nbz\n");
}

test "another file is shown where its cursor is" {
    const text = try repeated("some words that go on for a while\n", 900, "");
    defer std.testing.allocator.free(text);
    var own: Project = undefined;
    try own.open(&.{ .{ "one.txt", "one\n" }, .{ "two.txt", text } });
    defer own.close();
    try own.stage.files.open(own.stage.files.current().path);
    var room: [std.Io.Dir.max_path_bytes]u8 = undefined;
    try own.stage.files.open(try std.fmt.bufPrint(&room, "{s}/two.txt", .{own.at}));
    own.stage.files.go_to_position(400, 3, c.BLK_ENCODING_UTF8);
    try own.stage.press("ctrl+tab");
    try std.testing.expect(own.stage.has_caret());
    try own.stage.press("ctrl+tab");
    try std.testing.expectEqual(400, own.stage.files.current().model.cursor_row());
    try std.testing.expect(own.stage.has_caret());
}

test "a line by its number, and back" {
    var stage: Stage = undefined;
    const text = try repeated("some words\n", 500, "");
    defer std.testing.allocator.free(text);
    try stage.open("a.txt", text);
    defer stage.close();
    try stage.press("right");
    try stage.press("ctrl+g");
    try stage.write("321");
    try stage.press("enter");
    try std.testing.expectEqual(320 * 11, stage.model.selected()[0].cursor);
    try std.testing.expect(stage.has_caret());
    // It is in the middle, and not in the last row.
    var top: f32 = 0;
    for (stage.app.shown()) |shape| {
        if (std.meta.eql(shape.color, look.caret_color)) top = shape.bounds[1];
    }
    const height: f32 = @floatFromInt(stage.model.view_settings().height);
    try std.testing.expectApproxEqAbs(height / 2, top, 3 * model_zig.row_height);
    // The keys are for the text again.
    try stage.write("z");
    try std.testing.expectEqual(320 * 11 + 1, stage.model.selected()[0].cursor);
}

test "what somebody else writes is read, and is not lost" {
    var own: Project = undefined;
    try own.open(&.{.{ "one.txt", "one\ntwo\nthree\n" }});
    defer own.close();
    const files = &own.stage.files;
    try std.testing.expectEqual(.nothing, files.look());
    try own.stage.press("ctrl+end");
    try own.write("one.txt", "one\r\n2 and more\r\nthree\r\n");
    try std.testing.expectEqual(.read, files.look());
    try expect_text(own.stage.model, "one\n2 and more\nthree\n");
    try std.testing.expect(!files.current().is_changed());
    // The cursor goes with its text, and what was there comes back with undo.
    try std.testing.expectEqual(21, own.stage.model.selected()[0].cursor);
    try own.stage.press("ctrl+z");
    try expect_text(own.stage.model, "one\ntwo\nthree\n");
    // Now it has changes here, so neither of them is thrown away without saying it.
    try own.write("one.txt", "other");
    try std.testing.expectEqual(.conflict, files.look());
    try std.testing.expectEqual(.nothing, files.look());
    try std.testing.expectError(error.Changed, files.save());
    try files.save();
    const saved = try own.folder.dir.readFileAlloc(std.testing.io, "one.txt", std.testing.allocator, .unlimited);
    defer std.testing.allocator.free(saved);
    try std.testing.expectEqualStrings("one\ntwo\nthree\n", saved);
}

/// Until something is so, because the server is another process.
fn wait_for(own: *Project, comptime is_so: fn (*Project) bool) !void {
    for (0..500) |_| {
        own.stage.files.listen();
        if (is_so(own)) return;
        try std.testing.io.sleep(.fromMilliseconds(10), .awake);
    }
    return error.TooLate;
}

fn has_problem(own: *Project) bool {
    return own.stage.files.current().model.help.problems.items.len == 1;
}

fn has_proposals(own: *Project) bool {
    return own.stage.files.current().model.help.is_open();
}

test "a kept text that a window read is of no other window" {
    var own: Project = undefined;
    try own.open(&.{.{ "one.txt", "one\n" }});
    defer own.close();
    var room: [std.Io.Dir.max_path_bytes]u8 = undefined;
    const files = &own.stage.files;
    files.kept = try std.fmt.bufPrint(&room, "{s}/kept", .{own.at});
    const path = files.current().path;
    try own.stage.write("a");
    try std.testing.expectEqual(1, files.keep_unsaved());
    var second = try open_later(&own, files.kept, path);
    defer second.deinit();
    try std.testing.expect(second.current().restored == .yes);
    // It is still open, and wrote nothing yet.
    var third = try open_later(&own, files.kept, path);
    defer third.deinit();
    try std.testing.expect(third.current().restored == .no);
    // It gives it back when it ends, however it does.
    second.release(second.current());
    var fourth = try open_later(&own, files.kept, path);
    defer fourth.deinit();
    try expect_text(&fourth.current().model, "aone\n");
}

/// Three windows on one file that are opened, closed and killed, and what has to be in the folder of
/// the kept texts. No two texts are the same.
const Session = struct {
    const Seat = struct { files: Files, kept: ?u32 = null, text: ?u32 = null };

    own: *Project,
    kept: []const u8,
    path: []const u8,
    seats: [3]?Seat = @splat(null),
    /// The numbers of the texts that wait for a window.
    waiting: std.ArrayList(u32) = .empty,
    last: u32 = 0,

    fn end(session: *Session) void {
        for (&session.seats) |*seat| if (seat.*) |*some| some.files.deinit();
        session.waiting.deinit(std.testing.allocator);
    }

    fn number_of(files: *Files) !?u32 {
        var read: u64 = 0;
        var room: [32]u8 = undefined;
        const text = c.blk_document_text(files.current().model.document);
        const size = c.blk_text_end(text).byte;
        try std.testing.expect(size <= room.len);
        try std.testing.expectEqual(c.BLK_OK, c.blk_text_read(text, 0, &room, room.len, &read));
        if (!std.mem.startsWith(u8, room[0..size], "text ")) return null;
        return try std.fmt.parseInt(u32, room[5..size], 10);
    }

    fn open(session: *Session, seat: *?Seat) !void {
        const files = try open_later(session.own, session.kept, session.path);
        seat.* = .{ .files = files };
        const own = &seat.*.?;
        const file = own.files.current();
        if (file.restored != .yes) return std.testing.expectEqual(0, session.waiting.items.len);
        own.text = try number_of(&own.files);
        own.kept = own.text;
        // One that waited, and that nobody else has.
        const at = std.mem.findScalar(u32, session.waiting.items, own.text.?) orelse return error.TakenTwice;
        _ = session.waiting.swapRemove(at);
    }

    fn close(session: *Session, seat: *?Seat, is_killed: bool) !void {
        const own = &seat.*.?;
        const is_changed = own.files.current().is_changed();
        if (!is_killed) try std.testing.expectEqual(@as(u32, @intFromBool(is_changed)), own.files.keep_unsaved());
        const left = if (is_killed) own.kept else if (is_changed) own.text else null;
        if (left) |text| try session.waiting.append(std.testing.allocator, text);
        own.files.deinit();
        seat.* = null;
    }

    fn step(session: *Session, random: std.Random) !void {
        const seat = &session.seats[random.uintLessThan(usize, session.seats.len)];
        if (seat.* == null) return session.open(seat);
        const own = &seat.*.?;
        const file = own.files.current();
        var room: [32]u8 = undefined;
        switch (random.uintLessThan(u32, 16)) {
            0...4 => {
                session.last += 1;
                try std.testing.expect(file.model.replace_text(try std.fmt.bufPrint(&room, "text {d}", .{session.last})));
            },
            5, 6 => _ = file.model.run(c.BLK_DO_UNDO, .{}),
            7...9 => own.files.keep_quiet(),
            // The first time it may only say that somebody else wrote it.
            10 => own.files.save() catch |failure| try std.testing.expectEqual(error.Changed, failure),
            11 => try session.own.write("one.txt", try std.fmt.bufPrint(&room, "outside {d}", .{random.int(u16)})),
            12, 13 => return session.close(seat, false),
            else => return session.close(seat, true),
        }
        own.text = try number_of(&own.files);
        if (file.kept == null) own.kept = null;
        if (file.kept != null and file.kept_content == file.model.document_info().content) own.kept = own.text;
    }
};

test "three windows on one file lose nothing that is not saved" {
    var own: Project = undefined;
    try own.open(&.{.{ "one.txt", "one\n" }});
    defer own.close();
    for (0..40) |seed| {
        errdefer std.debug.print("in the session {d}\n", .{seed});
        var room: [std.Io.Dir.max_path_bytes]u8 = undefined;
        const kept = try std.fmt.bufPrint(&room, "{s}/kept-{d}", .{ own.at, seed });
        try own.write("one.txt", "one\n");
        var session: Session = .{ .own = &own, .kept = kept, .path = own.stage.files.current().path };
        defer session.end();
        var prng: std.Random.DefaultPrng = .init(seed);
        for (0..100) |_| try session.step(prng.random());
    }
}

fn has_words(own: *Project) bool {
    return own.stage.files.current().model.help.words.items.len > 0;
}

fn has_place(own: *Project) bool {
    return own.stage.files.current().model.help.elsewhere != null;
}

test "what was not saved is there the next time" {
    const io = std.testing.io;
    var own: Project = undefined;
    try own.open(&.{ .{ "one.txt", "one\r\ntwo\r\n" }, .{ "two.txt", "same\n" } });
    defer own.close();
    var room: [std.Io.Dir.max_path_bytes]u8 = undefined;
    const kept = try std.fmt.bufPrint(&room, "{s}/kept/here", .{own.at});
    own.stage.files.kept = kept;
    try own.show("two.txt");
    try own.show("one.txt");
    try own.stage.write("a");
    try std.testing.expectEqual(1, own.stage.files.keep_unsaved());
    const path = own.stage.files.current().path;

    var later: Files = try .init(std.testing.allocator, io, path);
    defer later.deinit();
    later.has_servers = false;
    later.kept = kept;
    try later.open(path);
    try expect_text(&later.current().model, "aone\ntwo\n");
    try std.testing.expect(later.current().is_changed());
    try std.testing.expect(later.current().restored == .yes);
    // The file is as it was, and somebody writes it before this one is saved.
    try own.write("one.txt", "one\r\ntwo\r\nthree\r\n");
    try std.testing.expectError(error.Changed, later.save());
    try later.save();
    const saved = try own.folder.dir.readFileAlloc(io, "one.txt", std.testing.allocator, .unlimited);
    defer std.testing.allocator.free(saved);
    try std.testing.expectEqualStrings("aone\r\ntwo\r\n", saved);
    // Now nothing waits for the next time.
    try std.testing.expectEqual(0, later.keep_unsaved());
    var last: Files = try .init(std.testing.allocator, io, path);
    defer last.deinit();
    last.has_servers = false;
    last.kept = kept;
    try last.open(path);
    try std.testing.expect(!last.current().is_changed());
}

/// Another window over the same files, without servers.
fn open_later(own: *Project, kept: ?[]const u8, path: []const u8) !Files {
    _ = own;
    var later: Files = try .init(std.testing.allocator, std.testing.io, path);
    errdefer later.deinit();
    later.has_servers = false;
    later.kept = kept;
    try later.open(path);
    return later;
}

test "two windows with changes in the same file keep both" {
    var own: Project = undefined;
    try own.open(&.{.{ "one.txt", "one\n" }});
    defer own.close();
    var room: [std.Io.Dir.max_path_bytes]u8 = undefined;
    const kept = try std.fmt.bufPrint(&room, "{s}/kept", .{own.at});
    const files = &own.stage.files;
    files.kept = kept;
    const path = files.current().path;
    var second = try open_later(&own, kept, path);
    defer second.deinit();
    try own.stage.write("a");
    try std.testing.expect(second.current().model.replace_text("bone\n"));
    try std.testing.expectEqual(1, files.keep_unsaved());
    try std.testing.expectEqual(1, second.keep_unsaved());
    var third = try open_later(&own, kept, path);
    defer third.deinit();
    try expect_text(&third.current().model, "aone\n");
    // The one that it read goes away when it is saved, and the other one waits for the next window.
    try third.save();
    var fourth = try open_later(&own, kept, path);
    defer fourth.deinit();
    try expect_text(&fourth.current().model, "bone\n");
    // Another window keeps its own in the same place, and this one does not delete it.
    try std.testing.expect(fourth.current().model.replace_text("four\n"));
    try std.testing.expectEqual(1, fourth.keep_unsaved());
    second.forget(second.current());
    // A window whose text was never kept deletes nobody's.
    var fifth = try open_later(&own, null, path);
    defer fifth.deinit();
    fifth.kept = kept;
    fifth.forget(fifth.current());
    var sixth = try open_later(&own, kept, path);
    defer sixth.deinit();
    try std.testing.expect(sixth.current().restored == .yes);
}

test "what is not saved is kept while the window is open, and no other window takes it" {
    var own: Project = undefined;
    try own.open(&.{.{ "one.txt", "one\n" }});
    defer own.close();
    var room: [std.Io.Dir.max_path_bytes]u8 = undefined;
    const files = &own.stage.files;
    const path = files.current().path;
    // Nobody can make a folder there, and it is said once.
    files.kept = try std.fmt.bufPrint(&room, "{s}/inside", .{path});
    try own.stage.write("a");
    try later_in_page(&own, .look_at_disk);
    try expect_said(&own, "What is not saved will be lost when the window closes");
    files.kept = try std.fmt.bufPrint(&room, "{s}/kept", .{own.at});
    try std.testing.expect(files.can_keep());
    files.keep_quiet();
    files.keep_quiet();
    {
        var second = try open_later(&own, files.kept, path);
        defer second.deinit();
        try std.testing.expect(second.current().restored == .no);
    }
    // The window ends as when the computer does.
    files.current().guard.?.close(std.testing.io);
    files.current().guard = null;
    {
        var second = try open_later(&own, files.kept, path);
        defer second.deinit();
        try expect_text(&second.current().model, "aone\n");
    }
    // Without changes nothing is kept.
    try own.stage.press("ctrl+z");
    files.keep_quiet();
    var third = try open_later(&own, files.kept, path);
    defer third.deinit();
    try std.testing.expect(third.current().restored == .no);
}

test "a kept text says of which version of the file it is" {
    const io = std.testing.io;
    var own: Project = undefined;
    try own.open(&.{.{ "one.txt", "one\n" }});
    defer own.close();
    var room: [std.Io.Dir.max_path_bytes]u8 = undefined;
    const kept = try std.fmt.bufPrint(&room, "{s}/kept", .{own.at});
    const files = &own.stage.files;
    files.kept = kept;
    try own.stage.write("a");
    // Somebody writes the file before the window closes, and nobody looks at it.
    try io.sleep(.fromMilliseconds(20), .awake);
    try own.write("one.txt", "other\n");
    try std.testing.expectEqual(1, files.keep_unsaved());
    var later = try open_later(&own, kept, files.current().path);
    defer later.deinit();
    try std.testing.expectError(error.Changed, later.save());
}

test "saving again writes over what was told, and over nothing newer" {
    const io = std.testing.io;
    var own: Project = undefined;
    try own.open(&.{.{ "one.txt", "one\n" }});
    defer own.close();
    const files = &own.stage.files;
    try own.stage.write("a");
    try own.write("one.txt", "second\n");
    try std.testing.expectError(error.Changed, files.save());
    try io.sleep(.fromMilliseconds(20), .awake);
    try own.write("one.txt", "the third\n");
    try std.testing.expectEqual(.conflict, files.look());
    try std.testing.expectError(error.Changed, files.save());
    try files.save();
    var saved: [64]u8 = undefined;
    try std.testing.expectEqualStrings("aone\n", try own.folder.dir.readFile(io, "one.txt", &saved));
}

test "closing with changes asks for each text" {
    var own: Project = undefined;
    try own.open(&.{ .{ "one.txt", "one\n" }, .{ "two.txt", "two\n" } });
    defer own.close();
    const files = &own.stage.files;
    try own.show("two.txt");
    try own.stage.write("x");
    try own.stage.press("ctrl+w");
    // It goes on being edited, so it is another text.
    try own.stage.write("y");
    try own.stage.press("ctrl+w");
    try std.testing.expectEqual(2, files.list.items.len);
    try own.stage.press("ctrl+w");
    try std.testing.expectEqual(1, files.list.items.len);
}

test "what is read again has its own line ends, mark and encoding" {
    const io = std.testing.io;
    var own: Project = undefined;
    try own.open(&.{.{ "one.txt", "one\ntwo\n" }});
    defer own.close();
    const files = &own.stage.files;
    var room: [64]u8 = undefined;
    for ([_][2][]const u8{
        .{ "\u{FEFF}1\r\n2\r\n", "\u{FEFF}x1\r\n2\r\n" },
        .{ "3\n4\n5\n", "x3\n4\n5\n" },
    }) |sample| {
        try own.write("one.txt", sample[0]);
        try std.testing.expectEqual(.read, files.look());
        try std.testing.expect(!files.current().is_changed());
        try own.stage.press("ctrl+home");
        try own.stage.write("x");
        try files.save();
        try std.testing.expectEqualStrings(sample[1], try own.folder.dir.readFile(io, "one.txt", &room));
    }
    try own.write("one.txt", "caf\xE9 and more\n");
    try std.testing.expectEqual(.read, files.look());
    try expect_text(own.stage.model, "caf\u{FFFD} and more\n");
    try own.stage.write("x");
    try std.testing.expectError(error.NotUtf8, files.save());
}

/// Each letter is a key, as they come from a keyboard.
fn type_keys(stage: *Stage, letters: []const u8) !void {
    for (letters) |letter| try stage.write(&.{letter});
}

fn vim_mode(own: *Project) u32 {
    return own.stage.files.vim.?.state(own.stage.model).?.mode;
}

fn open_with_vim(own: *Project, files: []const [2][]const u8) !void {
    try own.open(files);
    errdefer own.close();
    try own.show(files[0][0]);
    try own.start_vim();
}

test "with the keys of Vim, letters are commands until one inserts" {
    var own: Project = undefined;
    try open_with_vim(&own, &.{.{ "one.zig", "const one = 1;\nconst two = 2;\nconst three = 3;\n" }});
    defer own.close();
    const model = own.stage.model;
    try std.testing.expectEqual(c.BLK_VIM_NORMAL, vim_mode(&own));
    try type_keys(&own.stage, "jwciwfour");
    try std.testing.expectEqual(c.BLK_VIM_INSERT, vim_mode(&own));
    try expect_text(model, "const one = 1;\nconst four = 2;\nconst three = 3;\n");
    try own.stage.press("escape");
    try std.testing.expectEqual(c.BLK_VIM_NORMAL, vim_mode(&own));
    try type_keys(&own.stage, "jb.");
    try expect_text(model, "const one = 1;\nconst four = 2;\nconst four = 3;\n");
    try type_keys(&own.stage, "uu");
    try expect_text(model, "const one = 1;\nconst two = 2;\nconst three = 3;\n");
    try own.stage.press("ctrl+r");
    try expect_text(model, "const one = 1;\nconst four = 2;\nconst three = 3;\n");
    // Enter goes down, and does not write a line.
    try type_keys(&own.stage, "gg");
    try own.stage.press("enter");
    try own.stage.press("tab");
    try expect_text(model, "const one = 1;\nconst four = 2;\nconst three = 3;\n");
    // Macros, and what a click does.
    try type_keys(&own.stage, "ggqqA!");
    try own.stage.press("escape");
    try type_keys(&own.stage, "jq2@q");
    try expect_text(model, "const one = 1;!\nconst four = 2;!\nconst three = 3;!\n");
    // A letter of two code points is one for `r`.
    try type_keys(&own.stage, "gg0r");
    try own.stage.write("e\u{301}");
    try expect_text(model, "e\u{301}onst one = 1;!\nconst four = 2;!\nconst three = 3;!\n");
}

test "a `:set` of Vim is drawn, and the cursor of `j` stays under it" {
    var own: Project = undefined;
    try open_with_vim(&own, &.{.{ "one.txt", "\t\treturn 1;\n0123456789012345678901\n" }});
    defer own.close();
    const stage = &own.stage;
    const letter = stage.model.letter;
    for ([_]struct { []const u8, f32 }{ .{ "set ts=8", 16 }, .{ "set ts=2", 4 }, .{ "set ts=200", 4 } }) |one| {
        try type_keys(stage, "gg0:");
        try stage.write(one[0]);
        try stage.press("enter");
        try type_keys(stage, "w");
        try expect_boxes(stage, look.caret_block_color, letter, &.{.{ one[1], 1 }});
        try type_keys(stage, "j");
        try expect_boxes(stage, look.caret_block_color, letter, &.{.{ one[1], 1 }});
    }
}

test "a new line of Vim has the indentation of the language and of the file" {
    var own: Project = undefined;
    try open_with_vim(&own, &.{.{ "one.py", "def one():\n  a\n  b\n" }});
    defer own.close();
    const model = own.stage.model;
    try std.testing.expectEqual(2, model.tab_size);
    try type_keys(&own.stage, "jjoif a:");
    try own.stage.press("enter");
    try type_keys(&own.stage, "b");
    try own.stage.press("escape");
    try type_keys(&own.stage, ">>");
    try expect_text(model, "def one():\n  a\n  b\n  if a:\n      b\n");
}

test "a clipboard that is slow writes in no other file" {
    for ([_]bool{ true, false }) |has_vim| {
        var own: Project = undefined;
        try own.open(&.{ .{ "one.txt", "one\n" }, .{ "two.txt", "two\n" } });
        defer own.close();
        const stage = &own.stage;
        var room: [std.Io.Dir.max_path_bytes]u8 = undefined;
        try stage.files.open(try std.fmt.bufPrint(&room, "{s}/two.txt", .{own.at}));
        stage.files.step(false);
        const first = &stage.files.list.items[0].model;
        const second = &stage.files.list.items[1].model;
        if (has_vim) try own.start_vim();
        // To a file that Vim did not see yet, and back.
        for ([_]*model_zig.Model{ second, first }) |after| {
            stage.is_clipboard_slow = true;
            if (has_vim) try type_keys(stage, "\"+p") else try stage.press("ctrl+v");
            try stage.press("ctrl+tab");
            try std.testing.expectEqual(after, &stage.files.current().model);
            try stage.give_clipboard("late");
            try expect_text(first, "one\n");
            try expect_text(second, "two\n");
        }
        // In the file that asked, it is as always. With more files or with the usual keys again
        // nobody waits either.
        stage.is_clipboard_slow = true;
        if (has_vim) try type_keys(stage, "\"+P") else try stage.press("ctrl+v");
        try stage.give_clipboard("late ");
        try expect_text(first, "late one\n");
        if (!has_vim) continue;
        stage.is_clipboard_slow = true;
        try type_keys(stage, "\"+p");
        try stage.press("ctrl+shift+p");
        try stage.write("vim");
        try stage.press("enter");
        try std.testing.expect(stage.files.vim == null);
        try stage.give_clipboard("late");
        try expect_text(first, "late one\n");
    }
}

test "Vim goes with the clipboard, the folds, the files and the find of the window" {
    var own: Project = undefined;
    try open_with_vim(&own, &.{ .{ "one.zig", "fn a() void {\n    b();\n}\nlast\n" }, .{ "two.txt", "two\n" } });
    defer own.close();
    const stage = &own.stage;
    const rows = stage.model.rows_count();
    try type_keys(stage, "zc");
    try std.testing.expect(stage.model.rows_count() < rows);
    try type_keys(stage, "zo");
    try std.testing.expectEqual(rows, stage.model.rows_count());
    try type_keys(stage, "\"+yyG\"+P");
    try expect_text(stage.model, "fn a() void {\n    b();\n}\nlast\nfn a() void {\n");
    // The line of commands.
    try type_keys(stage, ":%s/a/x/g");
    try std.testing.expectEqual(c.BLK_VIM_COMMAND_LINE, vim_mode(&own));
    try stage.press("enter");
    try expect_text(stage.model, "fn x() void {\n    b();\n}\nlxst\nfn x() void {\n");
    try type_keys(stage, ":w");
    try stage.press("enter");
    try std.testing.expect(!stage.files.current().is_changed());
    try type_keys(stage, ":e ");
    var room: [std.Io.Dir.max_path_bytes]u8 = undefined;
    try type_keys(stage, try std.fmt.bufPrint(&room, "{s}/two.txt", .{own.at}));
    try stage.press("enter");
    stage.model = &stage.files.current().model;
    try expect_text(stage.model, "two\n");
    // It has the keys of Vim too, and closes only if nothing is lost.
    try type_keys(stage, "x:q");
    try stage.press("enter");
    try expect_text(&stage.files.current().model, "wo\n");
    try type_keys(stage, ":q!");
    try stage.press("enter");
    stage.model = &stage.files.current().model;
    try expect_text(stage.model, "fn x() void {\n    b();\n}\nlxst\nfn x() void {\n");
    // `ctrl+f` is a page, and `ctrl+w` never closes the file.
    const count = stage.files.list.items.len;
    try stage.press("ctrl+f");
    try stage.press("ctrl+w");
    try type_keys(stage, "w");
    try std.testing.expect(!stage.model.find.is_open);
    try std.testing.expectEqual(count, stage.files.list.items.len);
}

test "what comes after `:edit` goes on in a file that nobody had shown, with its indentation" {
    const text = "def one():\n  a\n";
    for ([_][2][]const u8{
        .{ "|>", "  def one():\n  a\n" },
        .{ "|2>|1d", "    a\n" },
        .{ "|s/one/two/", "def two():\n  a\n" },
    }) |case| {
        var own: Project = undefined;
        try open_with_vim(&own, &.{ .{ "one.txt", "one\n" }, .{ "two.py", text } });
        defer own.close();
        const stage = &own.stage;
        const before = stage.model;
        var room: [std.Io.Dir.max_path_bytes]u8 = undefined;
        try type_keys(stage, try std.fmt.bufPrint(&room, ":e {s}/two.py", .{own.at}));
        try type_keys(stage, case[0]);
        try stage.press("enter");
        stage.model = &stage.files.current().model;
        try expect_text(stage.model, case[1]);
        try expect_text(before, "one\n");
    }
}

test "what comes after `:edit` writes in no file if Vim has no window for the one that is shown" {
    var own: Project = undefined;
    try open_with_vim(&own, &.{.{ "0.txt", "0 a\n" }});
    defer own.close();
    const stage = &own.stage;
    // One more than the windows that it has. Nothing comes after the name of the other ones.
    for (1..65) |number| {
        const before = &stage.files.current().model;
        var name_room: [16]u8 = undefined;
        const name = try std.fmt.bufPrint(&name_room, "{d}.txt", .{number});
        var text_room: [16]u8 = undefined;
        try own.write(name, try std.fmt.bufPrint(&text_room, "{d} a\n", .{number}));
        var room: [std.Io.Dir.max_path_bytes]u8 = undefined;
        try type_keys(stage, try std.fmt.bufPrint(&room, ":e {s}/{s}", .{ own.at, name }));
        const is_last = number == 64;
        if (is_last) try type_keys(stage, "|s/a/b/");
        try stage.press("enter");
        stage.model = &stage.files.current().model;
        try std.testing.expect(before != stage.model);
        try std.testing.expectEqual(is_last, stage.model.vim_window == 0);
        if (!is_last) continue;
        try expect_text(before, "63 a\n");
        try expect_text(stage.model, "64 a\n");
        try expect_said(&own, "Vim has no room for so many files");
    }
}

test "a command of Vim after a search takes one line, and not the fold where the search went" {
    const with_one = "a\n\tb\n\tc2\nd\n\te";
    for (0..2) |turn| {
        var own: Project = undefined;
        try open_with_vim(&own, &.{.{ "a.md", folded_text }});
        defer own.close();
        const stage = &own.stage;
        const rows = stage.model.rows_count();
        try type_keys(stage, "zM");
        try std.testing.expectEqual(rows - 4, stage.model.rows_count());
        // One by one, and letters that come in one event.
        if (turn == 0) try type_keys(stage, "/c") else try stage.write("/c");
        try stage.press("enter");
        if (turn == 0) try type_keys(stage, "dd") else try stage.write("dd");
        try expect_text(stage.model, with_one);
    }
}

test "the keys of Vim that come in one text do the same as one by one" {
    const samples = [_][2][]const u8{
        .{ "zMjdd", "a\n\tb\n\tc\n\tc2" },
        .{ "zMzRjdd", "a\n\tc\n\tc2\nd\n\te" },
        .{ "zMjzRdd", "a\n\tb\n\tc\n\tc2\n\te" },
        // The first fold grows with the line that goes in, and opens before the cursor goes up.
        .{ "zMj>>kx", "a\n\tb\n\tc\nc2\n\td\n\t\te" },
        .{ "zMyyjP", "a\n\tb\n\tc\n\tc2\n" ++ folded_text },
    };
    for (samples) |sample| for (0..2) |turn| {
        var own: Project = undefined;
        try open_with_vim(&own, &.{.{ "a.md", folded_text }});
        defer own.close();
        if (turn == 0) try type_keys(&own.stage, sample[0]) else try own.stage.write(sample[0]);
        try expect_text(own.stage.model, sample[1]);
    };
}

test "some lines are not written over the whole file" {
    var own: Project = undefined;
    try open_with_vim(&own, &.{.{ "one.txt", "one\ntwo\nthree\n" }});
    defer own.close();
    const stage = &own.stage;
    try type_keys(stage, "x");
    for ([_][]const u8{ ":2,3w", ":2w!", ":1,2wq", ":2,3x", ":3up" }) |line| {
        try type_keys(stage, line);
        try stage.press("enter");
        try std.testing.expect(stage.files.current().is_changed());
    }
    try expect_file(own.folder.dir, "one.txt", "one\ntwo\nthree\n");
    // All of them are the file.
    try type_keys(stage, ":%w");
    try stage.press("enter");
    try expect_file(own.folder.dir, "one.txt", "ne\ntwo\nthree\n");
}

test "with ! the file is read again, or what another program wrote is written over" {
    var own: Project = undefined;
    try open_with_vim(&own, &.{ .{ "one.txt", "one\n" }, .{ "two.txt", "two\n" } });
    defer own.close();
    const stage = &own.stage;
    try own.show("two.txt");
    try own.show("one.txt");
    // Without it nothing is lost.
    try type_keys(stage, "x:e");
    try stage.press("enter");
    try expect_text(stage.model, "ne\n");
    try type_keys(stage, ":e!");
    try stage.press("enter");
    try expect_text(stage.model, "one\n");
    try std.testing.expect(!stage.files.current().is_changed());
    try type_keys(stage, "u");
    try expect_text(stage.model, "ne\n");
    try stage.press("ctrl+r");
    try expect_text(stage.model, "one\n");
    // One that is not UTF-8 is written once it is asked, and with a `!` at once.
    try own.write("one.txt", "\xff");
    try type_keys(stage, ":e");
    try stage.press("enter");
    try expect_text(stage.model, "\u{FFFD}");
    try type_keys(stage, "Ab");
    try stage.press("escape");
    try type_keys(stage, ":w!");
    try stage.press("enter");
    try expect_file(own.folder.dir, "one.txt", "\u{FFFD}b");
    try own.write("one.txt", "one\n");
    try type_keys(stage, ":e");
    try stage.press("enter");
    try expect_text(stage.model, "one\n");
    // The last one closes the file, once it is saved.
    for ([_][]const u8{ ":w", ":up", ":wa", ":wq" }, [_][]const u8{ "a", "ab", "abc", "abcd" }) |line, other| {
        try type_keys(stage, "Aa");
        try stage.press("escape");
        // Each one of another size, as the clock of the disk may not have moved.
        try own.write("one.txt", other);
        // Without a `!` it is asked each time, whatever was said before, and it is the only yes.
        for ([_][]const u8{ line, line, ":w", ":wa", ":up", ":x", ":wq", ":xa", ":w" }) |again| {
            try type_keys(stage, again);
            try stage.press("enter");
            try expect_said(&own, "Somebody else wrote the file. :w! writes over it");
            try expect_file(own.folder.dir, "one.txt", other);
            try std.testing.expect(stage.files.current().is_changed());
        }
        // Nor did it say what `ctrl+s` does the second time.
        try stage.press("ctrl+s");
        try expect_said(&own, "Somebody else wrote the file. Save again to write over it");
        try expect_file(own.folder.dir, "one.txt", other);
        try type_keys(stage, line);
        try type_keys(stage, "!");
        try stage.press("enter");
    }
    try expect_file(own.folder.dir, "one.txt", "oneaaaa\n");
    try std.testing.expectEqualStrings("two.txt", std.fs.path.basename(stage.files.current().name));
}

test "a file that another program deletes is said once, and closing it asks" {
    var own: Project = undefined;
    try own.open(&.{ .{ "one.txt", "one\n" }, .{ "two.txt", "two\n" }, .{ "three.txt", "three\n" } });
    defer own.close();
    const io = std.testing.io;
    const stage = &own.stage;
    const files = &stage.files;
    try own.show("two.txt");
    try own.show("one.txt");
    const count = files.list.items.len;
    try own.folder.dir.deleteFile(io, "one.txt");
    try std.testing.expectEqual(.gone, files.look());
    try std.testing.expectEqual(.nothing, files.look());
    try std.testing.expect(files.current().is_changed());
    try stage.press("ctrl+w");
    try std.testing.expectEqual(count, files.list.items.len);
    try expect_said(&own, "one.txt was deleted, and this is its only copy. Again to close it");
    try stage.press("ctrl+s");
    try expect_said(&own, "Saved. The file was deleted, and is there again");
    try expect_file(own.folder.dir, "one.txt", "one\n");
    try std.testing.expect(!files.current().is_changed());
    // The same one comes back, as when the branch changes twice: there is nothing to say or to save.
    try own.folder.dir.rename("one.txt", own.folder.dir, "away.txt", io);
    try std.testing.expectEqual(.gone, files.look());
    try own.folder.dir.rename("away.txt", own.folder.dir, "one.txt", io);
    try std.testing.expectEqual(.nothing, files.look());
    try std.testing.expect(!files.current().is_changed());
    // Another one in its place is read, and is of somebody else if there are changes here.
    try own.folder.dir.deleteFile(io, "one.txt");
    try std.testing.expectEqual(.gone, files.look());
    try own.write("one.txt", "another one\n");
    try std.testing.expectEqual(.read, files.look());
    try expect_text(stage.model, "another one\n");
    try stage.write("a");
    try own.folder.dir.deleteFile(io, "one.txt");
    try std.testing.expectEqual(.gone, files.look());
    try own.write("one.txt", "of somebody\n");
    try std.testing.expectEqual(.conflict, files.look());
    try stage.press("ctrl+s");
    try expect_said(&own, "Somebody else wrote the file. Save again to write over it");
    // Nobody looked before the key, and it is of a file that is not on the screen.
    try stage.press("ctrl+s");
    try own.folder.dir.deleteFile(io, "one.txt");
    try own.folder.dir.deleteFile(io, "two.txt");
    try stage.press("ctrl+alt+s");
    try expect_said(&own, "2 files saved");
    try expect_file(own.folder.dir, "two.txt", "two\n");
    // Whoever says it twice closes it.
    try own.folder.dir.deleteFile(io, "one.txt");
    try stage.press("ctrl+w");
    try std.testing.expectEqual(count, files.list.items.len);
    try stage.press("ctrl+w");
    try std.testing.expectEqual(count - 1, files.list.items.len);
}

test "a file that was deleted is there the next time, and Vim asks too" {
    const io = std.testing.io;
    var own: Project = undefined;
    try own.open(&.{ .{ "one.txt", "one\n" }, .{ "two.txt", "two\n" } });
    defer own.close();
    try own.start_vim();
    const stage = &own.stage;
    var room: [std.Io.Dir.max_path_bytes]u8 = undefined;
    const kept = try std.fmt.bufPrint(&room, "{s}/kept/here", .{own.at});
    stage.files.kept = kept;
    try own.show("two.txt");
    try own.show("one.txt");
    const count = stage.files.list.items.len;
    for ([_][]const u8{ ":q", ":qa" }) |line| {
        try own.folder.dir.deleteFile(io, "one.txt");
        try type_keys(stage, line);
        try stage.press("enter");
        try expect_said(&own, "one.txt was deleted, and this is its only copy. With ! it closes");
        try std.testing.expectEqual(count, stage.files.list.items.len);
        try type_keys(stage, ":e!");
        try stage.press("enter");
        try expect_said(&own, "one.txt was deleted, and there is nothing to read");
        try expect_text(stage.model, "one\n");
        try type_keys(stage, ":up");
        try stage.press("enter");
        try expect_said(&own, "Saved. The file was deleted, and is there again");
        try expect_file(own.folder.dir, "one.txt", "one\n");
    }
    // The window goes, and nobody looked since it was deleted.
    const path = stage.files.current().path;
    try own.folder.dir.deleteFile(io, "one.txt");
    try std.testing.expectEqual(1, stage.files.keep_unsaved());
    var later: Files = try .init(std.testing.allocator, io, path);
    defer later.deinit();
    later.has_servers = false;
    later.kept = kept;
    try later.open(path);
    try expect_text(&later.current().model, "one\n");
    try std.testing.expect(later.current().is_changed());
    try later.save();
    try expect_file(own.folder.dir, "one.txt", "one\n");
}

test "saving all the files says what the second time does" {
    var own: Project = undefined;
    try own.open(&.{ .{ "one.txt", "one\n" }, .{ "two.txt", "two\n" } });
    defer own.close();
    const stage = &own.stage;
    try own.show("one.txt");
    try stage.write("a");
    try own.show("two.txt");
    try stage.write("a");
    try own.write("one.txt", "somebody else");
    try stage.press("ctrl+alt+s");
    // The one that it is about is shown.
    try std.testing.expectEqualStrings("one.txt", std.fs.path.basename(stage.files.current().name));
    try expect_said(&own, "Somebody else wrote the file. Save again to write over it");
    try expect_file(own.folder.dir, "one.txt", "somebody else");
    try stage.press("ctrl+alt+s");
    try expect_said(&own, "2 files saved");
    try expect_file(own.folder.dir, "one.txt", "aone\n");
    try expect_file(own.folder.dir, "two.txt", "atwo\n");
    // One that is not UTF-8.
    try own.write("one.txt", "\xffone");
    try std.testing.expectEqual(.read, stage.files.look());
    try stage.write("b");
    try stage.press("ctrl+alt+s");
    try expect_said(&own, "Not UTF-8, and some bytes would be lost. Save again to do it");
    try expect_file(own.folder.dir, "one.txt", "\xffone");
    try stage.press("ctrl+alt+s");
    try expect_said(&own, "1 files saved");
}

test "a macro that closes the last file again and again closes the window once" {
    var own: Project = undefined;
    try open_with_vim(&own, &.{.{ "one.txt", "one\n" }});
    defer own.close();
    const stage = &own.stage;
    try type_keys(stage, "qa:q");
    try stage.press("enter");
    try type_keys(stage, "q20@a");
    try expect_text(stage.model, "one\n");
}

test "a command of Vim that needs more room than the document has gets it" {
    var own: Project = undefined;
    const gpa = std.testing.allocator;
    const text = try repeated("one line of some letters\n", 4_000, "last\n");
    defer gpa.free(text);
    try open_with_vim(&own, &.{.{ "long.txt", text }});
    defer own.close();
    const stage = &own.stage;
    // 100 KB, sixty times: more than the MiB that a file has at first.
    try type_keys(stage, "yG60P");
    const lines = c.blk_text_end(c.blk_document_text(stage.model.document)).line;
    // The empty line after the last end of line is one more, as the window shows it.
    try std.testing.expectEqual(4_002 * 61 - 1, lines);
    try type_keys(stage, ":%s/letters/words/g");
    try stage.press("enter");
    try type_keys(stage, "uu");
    try expect_text(stage.model, text);
    try stage.press("ctrl+r");
    try std.testing.expectEqual(lines, c.blk_text_end(c.blk_document_text(stage.model.document)).line);
}

test "ctrl+o goes back in the file, and then to the one before" {
    var own: Project = undefined;
    try open_with_vim(&own, &.{
        .{ "one.txt", "a\nb\nc\n" },
        .{ "two.txt", "one\ntwo\nthree\nfour\nfive\n" },
    });
    defer own.close();
    const stage = &own.stage;
    const files = &stage.files;
    try own.show("one.txt");
    try type_keys(stage, "j");
    // As a definition in another file.
    files.leave_mark();
    try own.show("two.txt");
    files.go_to(8);
    try type_keys(stage, "G");
    try stage.press("ctrl+o");
    try std.testing.expectEqual(8, files.current().model.selected()[0].cursor);
    try stage.press("ctrl+o");
    try std.testing.expectEqualStrings("one.txt", std.fs.path.basename(files.current().name));
    try std.testing.expectEqual(2, files.current().model.selected()[0].cursor);
    // In Insert mode it is another thing.
    try type_keys(stage, "i");
    files.leave_mark();
    try stage.press("ctrl+o");
    try std.testing.expectEqualStrings("one.txt", std.fs.path.basename(files.current().name));
}

test "the settings of Vim of a person, and the usual keys again" {
    var own: Project = undefined;
    try own.open(&.{.{ "one.txt", "One two\nthree\n" }});
    defer own.close();
    const stage = &own.stage;
    try own.show("one.txt");
    stage.files.vim_settings = "\" Mine\n\n:set ignorecase\nset nosuch\nnnoremap <Space>f A!<Esc>\nnnoremap X <Plug>(file-next)\n";
    try std.testing.expectEqual(4, (try stage.files.flip_vim()).?);
    try std.testing.expectEqual(null, try stage.files.flip_vim());
    try std.testing.expectEqual(null, stage.files.vim);
    try own.start_vim();
    try type_keys(stage, "jx f");
    try expect_text(stage.model, "One two\nhree!\n");
    try type_keys(stage, "/one");
    try stage.press("enter");
    try std.testing.expectEqual(0, stage.model.selected()[0].cursor);
    try stage.press("ctrl+shift+p");
    try stage.write("vim");
    try stage.press("enter");
    try std.testing.expectEqual(null, stage.files.vim);
    try type_keys(stage, "dd");
    try expect_text(stage.model, "ddOne two\nhree!\n");
}

test "the keys of Vim move the screen as the ones of the window do" {
    var own: Project = undefined;
    var text: [4 * 400]u8 = undefined;
    for (0..400) |line| _ = std.fmt.bufPrint(text[4 * line ..][0..4], "{d:0>3}\n", .{line}) catch unreachable;
    try open_with_vim(&own, &.{.{ "long.txt", &text }});
    defer own.close();
    const stage = &own.stage;
    try stage.run(&.{});
    try type_keys(stage, "200Gzt");
    try stage.run(&.{});
    const height = stage.model.view_settings().height;
    try std.testing.expect(cursor_top(stage).? < 2 * model_zig.row_height);
    try type_keys(stage, "zb");
    try stage.run(&.{});
    try std.testing.expect(cursor_top(stage).? > @as(f32, @floatFromInt(height)) - 3 * model_zig.row_height);
    const before = cursor_top(stage).?;
    try stage.press("ctrl+y");
    try stage.press("ctrl+e");
    try stage.press("ctrl+e");
    try stage.run(&.{});
    try std.testing.expectApproxEqAbs(before - model_zig.row_height, cursor_top(stage).?, model_zig.row_height + 1);
}

/// Where the block of the cursor is, from the top of the text.
fn cursor_top(stage: *Stage) ?f32 {
    for (stage.app.shown()) |shape| {
        if (std.meta.eql(shape.color, look.caret_block_color)) return shape.bounds[1];
    }
    return null;
}

test "a kept text does not hide what somebody else wrote after it" {
    const io = std.testing.io;
    var own: Project = undefined;
    try own.open(&.{.{ "one.txt", "one\n" }});
    defer own.close();
    var room: [std.Io.Dir.max_path_bytes]u8 = undefined;
    const kept = try std.fmt.bufPrint(&room, "{s}/kept", .{own.at});
    own.stage.files.kept = kept;
    try own.show("one.txt");
    try own.stage.write("a");
    try std.testing.expectEqual(1, own.stage.files.keep_unsaved());
    try io.sleep(.fromMilliseconds(20), .awake);
    try own.write("one.txt", "other\n");

    const path = own.stage.files.current().path;
    var later: Files = try .init(std.testing.allocator, io, path);
    defer later.deinit();
    later.has_servers = false;
    later.kept = kept;
    try later.open(path);
    try expect_text(&later.current().model, "aone\n");
    try std.testing.expectError(error.Changed, later.save());
}

test "a file that is not UTF-8 is not written without saying it" {
    var own: Project = undefined;
    const bytes = "caf\xE9\n";
    try own.open(&.{.{ "latin.txt", bytes }});
    defer own.close();
    try own.show("latin.txt");
    try own.stage.write("a");
    const files = &own.stage.files;
    try std.testing.expectError(error.NotUtf8, files.save());
    var room: [64]u8 = undefined;
    const old = try own.folder.dir.readFile(std.testing.io, "latin.txt", &room);
    try std.testing.expectEqualStrings(bytes, old);
    try files.save();
    try std.testing.expectEqualStrings("acaf\u{FFFD}\n", try own.folder.dir.readFile(std.testing.io, "latin.txt", &room));
    // The file is as the text now.
    try own.stage.write("b");
    try files.save();
}

test "a server that dies leaves its files good" {
    var own: Project = undefined;
    try own.open(&.{ .{ "one.c", "" }, .{ "two.c", "a bad b" }, .{ "three.c", "a bad c" }, .{ "four.c", "a bad d" } });
    defer own.close();
    const files = &own.stage.files;
    // A server that takes only the changes, as all the real ones do: its client holds the text.
    const size = std.mem.indexOfScalar(u8, &own.command, 0).?;
    @memcpy(own.command[size..][0..9], " changes\x00");
    files.command = own.command[0 .. size + 8 :0];
    try own.show("three.c");
    try own.show("two.c");
    try wait_for(&own, has_problem);
    try own.stage.write("x");
    try std.testing.expectEqual(0, std.c.kill(files.servers[1].?.link.process, .KILL));
    try wait_for(&own, is_lost);
    try own.stage.write("y");
    try own.show("three.c");
    // One that is opened later says why nobody helps with it.
    try own.show("four.c");
    try expect_below(&own, "The language server ended, and helps no new file");
    try own.stage.write("w");
    try expect_text(own.stage.model, "wa bad d");
    try own.show("three.c");
    try own.stage.press("ctrl+w");
    try std.testing.expectEqual(3, files.list.items.len);
    try own.show("two.c");
    try own.stage.write("z");
    try expect_text(own.stage.model, "xyza bad b");
}

fn is_lost(own: *Project) bool {
    return own.stage.files.servers[1].?.is_lost;
}

test "two servers with their threads end with the window" {
    var own: Project = undefined;
    try own.open(&.{ .{ "one.c", "" }, .{ "two.c", "" } });
    defer own.close();
    var room: [std.Io.Dir.max_path_bytes]u8 = undefined;
    var files: Files = try .init(std.testing.allocator, std.testing.io, own.stage.files.current().path);
    var is_open = true;
    defer if (is_open) files.deinit();
    for (0..2) |index| files.ends[index] = own.stage.ui.channels().open_pair(.of(index), .lines);
    const size = std.mem.indexOfScalar(u8, &own.command, 0).?;
    for ([_][]const u8{ "one.c", "two.c" }, [_][]const u8{ "\x00", " long\x00" }) |name, end| {
        @memcpy(own.command[size..][0..end.len], end);
        var command: [own.command.len]u8 = own.command;
        const whole = try files.names.allocator().dupeSentinel(u8, std.mem.sliceTo(&command, 0), 0);
        files.command = whole;
        try files.open(try std.fmt.bufPrint(&room, "{s}/{s}", .{ own.at, name }));
    }
    // If the first thread waits for the second server, somebody has to end it.
    var guard: Guard = .{ .process = files.servers[1].?.link.process };
    const thread = try std.Thread.spawn(.{}, Guard.watch, .{&guard});
    files.deinit();
    is_open = false;
    guard.is_over.store(true, .release);
    thread.join();
    try std.testing.expect(!guard.was_needed);
}

const Guard = struct {
    process: std.c.pid_t,
    is_over: std.atomic.Value(bool) = .init(false),
    was_needed: bool = false,

    fn watch(guard: *Guard) void {
        for (0..1000) |_| {
            if (guard.is_over.load(.acquire)) return;
            std.testing.io.sleep(.fromMilliseconds(10), .awake) catch {};
        }
        guard.was_needed = true;
        _ = std.c.kill(guard.process, .KILL);
    }
};

test "a file of 9 MB has the help of its server" {
    const text = try repeated("another line\n", 9_000_000 / 13, "");
    defer std.testing.allocator.free(text);
    @memcpy(text[0..8], "a bad b\n");
    var own: Project = undefined;
    // The server starts with a small one, and it is the same one for both.
    try own.open(&.{ .{ "one.c", "one\n" }, .{ "two.c", text }, .{ "three.c", "a bad b\n" } });
    defer own.close();
    try own.show("two.c");
    try wait_for(&own, has_problem);
    // One that is too long says so, and has no server.
    own.stage.files.server_text_max = 7;
    try own.show("three.c");
    try expect_below(&own, "The file is too long for its language server");
    try std.testing.expect(own.stage.model.help.server == null);
}

test "a server may change more places than a file usually has" {
    const gpa = std.testing.allocator;
    const lines = try repeated("x\n", 40_000, "");
    defer gpa.free(lines);
    const formatted = try repeated("  x\n", 40_000, "");
    defer gpa.free(formatted);
    const places = try repeated("x ", 20_000, "\n");
    defer gpa.free(places);
    const renamed = try repeated("pear ", 20_000, "\n");
    defer gpa.free(renamed);
    const samples = [_]struct { []const u8, []const u8, []const u8, []const u8 }{
        .{ " many 40000", lines, formatted, "Formatted" },
        .{ " many 20000", try std.mem.concat(gpa, u8, &.{ places, lines }), try std.mem.concat(gpa, u8, &.{ renamed, lines }), "20000 places of 1 file renamed, and not saved" },
        // So many in so little text are more than what its undo has room for.
        .{ " many 20000", places, places, "There are too many edits to do them" },
    };
    defer gpa.free(samples[1][1]);
    defer gpa.free(samples[1][2]);
    for (samples, 0..) |sample, index| {
        errdefer std.debug.print("in the sample {d}\n", .{index});
        var own: Project = undefined;
        try own.open(&.{ .{ "one.txt", "one\n" }, .{ "two.c", sample[1] } });
        defer own.close();
        const size = std.mem.indexOfScalar(u8, &own.command, 0).?;
        @memcpy(own.command[size..][0..sample[0].len], sample[0]);
        own.command[size + sample[0].len] = 0;
        own.stage.files.command = own.command[0 .. size + sample[0].len :0];
        try own.show("two.c");
        try wait_for(&own, is_ready);
        if (index == 0) {
            try own.stage.press("alt+shift+f");
        } else {
            try own.stage.press("f2");
            try own.stage.press("ctrl+a");
            try own.stage.write("pear");
            try own.stage.press("enter");
        }
        try hear(&own);
        try expect_said(&own, sample[3]);
        const text = try own.stage.model.whole_text(gpa);
        defer gpa.free(text);
        try std.testing.expect(std.mem.eql(u8, sample[2], text));
        if (index == 2) continue;
        // It is one step of undo.
        try own.stage.press("ctrl+z");
        const before = try own.stage.model.whole_text(gpa);
        defer gpa.free(before);
        try std.testing.expect(std.mem.eql(u8, sample[1], before));
    }
}

test "a server that never pauses leaves the window its keys" {
    var own: Project = undefined;
    try own.open(&.{ .{ "one.txt", "one\n" }, .{ "two.c", "a bad b\n" } });
    defer own.close();
    const size = std.mem.indexOfScalar(u8, &own.command, 0).?;
    @memcpy(own.command[size..][0..8], " chatty\x00");
    own.stage.files.command = own.command[0 .. size + 7 :0];
    try own.show("two.c");
    try wait_for(&own, has_problem);
    for ("xyz") |letter| {
        own.stage.files.listen();
        try own.stage.write(&.{letter});
    }
    try expect_text(own.stage.model, "xyza bad b\n");
}

test "what is left of what a server said wakes the window again" {
    var pipes: [2][2]std.c.fd_t = undefined;
    for (&pipes) |*pipe| try std.testing.expectEqual(0, std.c.pipe(pipe));
    defer for (pipes) |pipe| for (pipe) |one| {
        _ = std.c.close(one);
    };
    var link = std.mem.zeroes(c.server);
    link.in = pipes[0][1];
    link.out = pipes[1][0];
    const ends = gpuzi.ChannelEnd.pair() orelse return error.NoPair;
    defer ends[0].close();
    var wake: Wake = .{};
    try wake.start(&link, ends[1]);
    defer wake.stop();
    // The pipe is empty, so the server alone would wake nobody.
    try std.testing.expect(!try is_told(ends[0], 100));
    wake.again(&link, true);
    try std.testing.expect(try is_told(ends[0], 5_000));
}

fn is_told(end: gpuzi.ChannelEnd, wait_ms: c_int) !bool {
    var polled = [_]std.c.pollfd{.{ .fd = end.socket, .events = std.c.POLL.IN, .revents = 0 }};
    return std.c.poll(&polled, polled.len, wait_ms) > 0;
}

test "a server that is not there is said, after the changes of the last time" {
    var own: Project = undefined;
    try own.open(&.{.{ "one.c", "one\n" }});
    defer own.close();
    var room: [std.Io.Dir.max_path_bytes]u8 = undefined;
    const kept = try std.fmt.bufPrint(&room, "{s}/kept", .{own.at});
    const files = &own.stage.files;
    files.kept = kept;
    try own.stage.write("a");
    try std.testing.expectEqual(1, files.keep_unsaved());
    var path: [std.Io.Dir.max_path_bytes]u8 = undefined;
    const name = try std.fmt.bufPrint(&path, "{s}", .{files.current().path});
    try own.write("two.c", "two\n");
    try own.show("two.c");
    files.remove(0);
    files.command = "/no/such/server";
    try files.open(name);
    own.stage.model = &files.current().model;
    try expect_below(&own, "With the changes that were not saved the last time");
    try own.write("three.c", "");
    try own.show("three.c");
    try expect_below(&own, "No language server: /no/such/server");
}

fn expect_below(own: *Project, expected: []const u8) !void {
    var page = own.stage.ui.lease(own.stage.page).?;
    defer page.release();
    try std.testing.expectEqualStrings(expected, page.value.words_below());
}

test "one server helps with two files" {
    var own: Project = undefined;
    try own.open(&.{ .{ "one.c", "x " }, .{ "two.c", "a bad b" } });
    defer own.close();
    const stage = &own.stage;
    const files = &stage.files;
    // What is wrong in the second one is not said of the first one.
    try own.show("two.c");
    try wait_for(&own, has_problem);
    try std.testing.expectEqual(null, stage.model.help.problem_at(0));
    try std.testing.expectEqualStrings("This is bad", stage.model.help.problem_at(3).?.message);
    try std.testing.expectEqual(null, files.servers[1]);
    files.step(true);
    try std.testing.expect(!has_problem(&own));
    // The proposals, and one of them in the text.
    try own.show("one.c");
    try stage.press("end");
    try stage.write("a");
    try stage.press("ctrl+space");
    try wait_for(&own, has_proposals);
    try stage.press("down");
    try stage.press("enter");
    try expect_text(stage.model, "use apricot;\nx apricot");
    try stage.press("ctrl+k");
    try wait_for(&own, has_words);
    try std.testing.expectEqualStrings("It is a fruit\nor a word", stage.model.help.words.items);
    // It says that all is defined in the last file that it was told of, and the editor comes back.
    const before = stage.model.selected()[0].cursor;
    var last: [std.Io.Dir.max_path_bytes]u8 = undefined;
    const address = try std.fmt.bufPrint(&last, "file://{s}/two.c", .{own.at});
    stage.model.help.elsewhere = .{
        .address = try std.heap.c_allocator.dupe(u8, address),
        .line = 0,
        .unit = 4,
        .encoding = c.BLK_ENCODING_UTF8,
    };
    try std.testing.expect(has_place(&own));
    stage.model.help.asked_cursor = before;
    try std.testing.expect(try files.follow_elsewhere());
    try expect_text(&files.current().model, "a bad b");
    try std.testing.expectEqual(4, files.current().model.selected()[0].cursor);
    try std.testing.expect(files.go_back());
    try std.testing.expectEqual(stage.model, &files.current().model);
    try std.testing.expectEqual(before, stage.model.selected()[0].cursor);
}

test "a proposal goes in with all its other edits, or not at all" {
    var own: Project = undefined;
    try own.open(&.{ .{ "one.c", "" }, .{ "two.c", "" } });
    defer own.close();
    const stage = &own.stage;
    const size = std.mem.indexOfScalar(u8, &own.command, 0).?;
    // Another command is another server, for the second file.
    @memcpy(own.command[size..][0..6], " long\x00");
    stage.files.command = own.command[0 .. size + 5 :0];
    try own.show("two.c");
    try stage.write("wro");
    try stage.press("ctrl+space");
    try wait_for(&own, has_proposals);
    try stage.press("enter");
    try expect_text(stage.model, "wro"); // Two of them are over the same letter.
    try stage.press("ctrl+a");
    try stage.write("last250");
    try stage.press("ctrl+space");
    try wait_for(&own, has_proposals);
    try stage.press("enter");
    var room: [512]u8 = undefined;
    var wanted: std.Io.Writer = .fixed(&room);
    for (0..17) |index| try wanted.print("use {d};\n", .{index});
    try wanted.writeAll("last250");
    try expect_text(stage.model, wanted.buffered());
}

fn has_import(own: *Project) bool {
    return !own.stage.files.current().model.help.rest.is_late;
}

/// A server that says what a proposal imports only when it is asked for it, so many milliseconds later,
/// and only while it has the text of when it gave the proposals (#824).
fn open_with_imports(own: *Project, comptime milliseconds: []const u8) !void {
    try own.open(&.{ .{ "one.c", "" }, .{ "two.c", "" } });
    errdefer own.close();
    const size = std.mem.indexOfScalar(u8, &own.command, 0).?;
    const more = " imports " ++ milliseconds ++ "\x00";
    @memcpy(own.command[size..][0..more.len], more);
    own.stage.files.command = own.command[0 .. size + more.len - 1 :0];
    try own.show("two.c");
    try own.stage.write("ap");
    try own.stage.press("ctrl+space");
    try wait_for(own, has_proposals);
}

test "the import of a proposal comes after it, and the keys do not wait" {
    var own: Project = undefined;
    try open_with_imports(&own, "200");
    defer own.close();
    const stage = &own.stage;
    try stage.press("down");
    try stage.press("enter");
    try stage.write("; ap");
    try expect_text(stage.model, "apricot; ap");
    try wait_for(&own, has_import);
    try expect_text(stage.model, "use apricot;\napricot; ap");
    try std.testing.expectEqualStrings("", stage.model.help.message);
    // The server has all of it, so it is asked again.
    try stage.press("ctrl+space");
    try wait_for(&own, has_proposals);
    // One that is known before somebody accepts it goes in with it.
    try stage.press("enter");
    try expect_text(stage.model, "use apricot;\napricot; apple");
    try stage.press("ctrl+z");
    try expect_text(stage.model, "use apricot;\napricot; ap");
    // It came after those letters.
    try stage.press("ctrl+z");
    try expect_text(stage.model, "apricot; ap");
}

test "an import that does not come is not waited for" {
    var own: Project = undefined;
    try open_with_imports(&own, "60000");
    defer own.close();
    const stage = &own.stage;
    try stage.press("down");
    try stage.press("enter");
    try stage.write(" ap");
    // It is asked once the server has the text of now.
    try stage.press("ctrl+space");
    try std.testing.expect(!has_proposals(&own));
    for (0..3) |_| {
        try std.testing.expectEqualStrings("", stage.model.help.message);
        if (stage.model.help.rest.is_late) try stage.wait();
        if (!stage.model.help.rest.is_late) break;
    }
    try std.testing.expectEqualStrings("Its other edits did not come", stage.model.help.message);
    try wait_for(&own, has_proposals);
    try expect_text(stage.model, "apricot ap");
}

test "the box with a list has no help of the mouse over it" {
    var own: Project = undefined;
    try own.open(&.{.{ "one.txt", "one two\n" }});
    defer own.close();
    const stage = &own.stage;
    try own.show("one.txt");
    const help = &stage.model.help;
    help.is_telling = true;
    try help.words.appendSlice(std.heap.c_allocator, "Something");
    try stage.press("ctrl+p");
    try std.testing.expect(!help.is_telling);
    try std.testing.expectEqual(0, help.words.items.len);
}

fn has_answer(own: *Project) bool {
    return own.stage.files.work.news != .nothing;
}

/// What the page does when the server says something, which in a window is `wake_up`.
fn hear(own: *Project) !void {
    try wait_for(own, has_answer);
    try later_in_page(own, .hear_work);
}

/// The page does it at once, as when its time comes.
fn later_in_page(own: *Project, comptime what: anytype) !void {
    {
        var page = own.stage.ui.lease(own.stage.page).?;
        defer page.release();
        _ = try page.context.timers().after(page.context.on(what), 1);
    }
    try own.stage.run(&.{});
}

fn expect_said(own: *Project, expected: []const u8) !void {
    try expect_message(&own.stage, expected);
}

/// Whether the line below starts with it.
pub fn says(stage: *Stage, start: []const u8) !bool {
    var page = stage.ui.lease(stage.page).?;
    defer page.release();
    return std.mem.startsWith(u8, page.value.data.message, start);
}

fn expect_message(stage: *Stage, expected: []const u8) !void {
    var page = stage.ui.lease(stage.page).?;
    defer page.release();
    try std.testing.expectEqualStrings(expected, page.value.data.message);
}

test "another name for something, in every file that has it" {
    var own: Project = undefined;
    try own.open(&.{ .{ "one.c", "x + 1;\n" }, .{ "two.c", "x + 2;\n" } });
    defer own.close();
    const files = &own.stage.files;
    try wait_for(&own, is_ready);
    try own.stage.press("f2");
    try own.stage.press("ctrl+a");
    try own.stage.write("pear");
    try own.stage.press("enter");
    try hear(&own);
    try expect_said(&own, "2 places of 2 files renamed, and not saved");
    // The other file was opened, and the one that is seen is the same.
    try std.testing.expectEqual(2, files.list.items.len);
    try std.testing.expectEqual(0, files.at);
    try expect_text(&files.list.items[0].model, "pear + 1;\n");
    try expect_text(&files.list.items[1].model, "pear + 2;\n");
    try std.testing.expect(files.list.items[1].is_changed());
    try own.stage.press("ctrl+alt+s");
    try std.testing.expect(!files.list.items[0].is_changed() and !files.list.items[1].is_changed());
    // It is one step of undo.
    try own.stage.press("ctrl+z");
    try expect_text(&files.current().model, "x + 1;\n");
}

test "another name goes nowhere if a file has changes of the last time" {
    var own: Project = undefined;
    try own.open(&.{ .{ "one.c", "x + 1;\n" }, .{ "two.c", "x + 2;\n" } });
    defer own.close();
    var room: [std.Io.Dir.max_path_bytes]u8 = undefined;
    const files = &own.stage.files;
    files.kept = try std.fmt.bufPrint(&room, "{s}/kept", .{own.at});
    var path: [std.Io.Dir.max_path_bytes]u8 = undefined;
    {
        var before = try open_later(&own, files.kept, try std.fmt.bufPrint(&path, "{s}/two.c", .{own.at}));
        defer before.deinit();
        try std.testing.expect(before.current().model.replace_text("// new\nx + 2;\n"));
        try std.testing.expectEqual(1, before.keep_unsaved());
    }
    try wait_for(&own, is_ready);
    try own.stage.press("f2");
    try own.stage.press("ctrl+a");
    try own.stage.write("pear");
    try own.stage.press("enter");
    try hear(&own);
    try expect_said(&own, "Some file changed. Ask again");
    try expect_text(&files.list.items[0].model, "x + 1;\n");
    try expect_text(&files.list.items[1].model, "// new\nx + 2;\n");
}

test "a definition in the same file leaves a mark, and a late one moves nobody" {
    var own: Project = undefined;
    try own.open(&.{.{ "one.c", "some words\n" }});
    defer own.close();
    const files = &own.stage.files;
    try wait_for(&own, is_ready);
    try own.stage.press("end");
    try own.stage.press("f12");
    try wait_for(&own, has_place);
    try std.testing.expect(try files.follow_elsewhere());
    try std.testing.expectEqual(4, own.stage.model.selected()[0].cursor);
    try std.testing.expect(files.go_back());
    try std.testing.expectEqual(10, own.stage.model.selected()[0].cursor);
    try own.stage.press("f12");
    try own.stage.press("home");
    try wait_for(&own, has_place);
    try std.testing.expect(!try files.follow_elsewhere());
    try std.testing.expectEqual(0, own.stage.model.selected()[0].cursor);
}

test "a message of the window is seen until something changes" {
    var own: Project = undefined;
    try own.open(&.{ .{ "one.c", "a bad b" }, .{ "two.c", "" } });
    defer own.close();
    try own.show("two.c");
    try own.show("one.c");
    try own.stage.press("right");
    try own.stage.press("right");
    try wait_for(&own, has_problem);
    try expect_below(&own, "This is bad");
    try own.stage.press("ctrl+s");
    try expect_below(&own, "Saved");
    try own.stage.press("right");
    try expect_below(&own, "This is bad");
}

test "a copy that is too long is said" {
    const text = try std.testing.allocator.alloc(u8, model_zig.copied_bytes_max + 1);
    defer std.testing.allocator.free(text);
    @memset(text, 'a');
    var own: Project = undefined;
    try own.open(&.{.{ "one.txt", text }});
    defer own.close();
    try own.stage.press("ctrl+a");
    try own.stage.press("ctrl+c");
    try expect_below(&own, "Too long for the clipboard");
}

test "another file closes the box with a list" {
    var own: Project = undefined;
    try own.open(&.{ .{ "one.txt", "one\n" }, .{ "two.txt", "two\n" } });
    defer own.close();
    try own.show("two.txt");
    try own.stage.press("ctrl+p");
    try own.stage.press("ctrl+tab");
    {
        var page = own.stage.ui.lease(own.stage.page).?;
        defer page.release();
        try std.testing.expect(!page.value.data.quick.is_open);
    }
    try own.stage.write("x");
    try expect_text(&own.stage.files.current().model, "xone\n");
}

test "the files of a project are listed without waiting for them" {
    var own: Project = undefined;
    try own.open(&.{ .{ "one.txt", "" }, .{ "two.txt", "" } });
    defer own.close();
    const listing = &own.stage.files.listing;
    listing.has_thread = true;
    listing.ask(std.testing.io, own.at);
    try std.testing.expectEqual(0, listing.text.len);
    for (0..500) |_| {
        if (listing.take()) break;
        try std.testing.io.sleep(.fromMilliseconds(10), .awake);
    }
    try std.testing.expectEqualStrings("one.txt\x00two.txt\x00", listing.text);
    // While another one is made, the box has this one.
    try own.stage.press("ctrl+p");
    var page = own.stage.ui.lease(own.stage.page).?;
    defer page.release();
    try std.testing.expectEqual(2, page.value.data.quick.found.items.len);
}

var refused: u32 = 0;

fn count_refusal(_: gpuzi.FrameRefusal) void {
    refused += 1;
}

test "a large screen full of numbers or of Chinese is drawn" {
    const samples = [_]struct { []const u8, []const u8 }{
        .{ "a.json", "[1, 22, 3, 44, 5, 66, 7, 88, 9, 10, 1, 22, 3, 44, 5, 66, 7, 88, 9, 10, 1, 22, 3, 44, 5, 66, 7, 88, 9]," },
        .{ "a.txt", "中文的一行有很多字中文的一行有很多字中文的一行有很多字中文的一行有很多字中文的一行有很多字" },
    };
    for (samples) |sample| {
        const line = try repeated(sample[1], 3, "\n");
        defer std.testing.allocator.free(line);
        const text = try repeated(line, 200, "");
        defer std.testing.allocator.free(text);
        var stage: Stage = undefined;
        try stage.open_in(sample[0], text, .{ .width = 2560, .height = 1440 });
        defer stage.close();
        try std.testing.expect(stage.count(.letter) > 6_000);
        try std.testing.expectEqual(0, refused);
    }
}

fn is_ready(own: *Project) bool {
    const server = own.stage.files.current().model.help.server orelse return false;
    return server.link.is_ready;
}

test "the symbols of a file and the places where a name is" {
    var own: Project = undefined;
    try own.open(&.{.{ "one.c", "one two\n  three\n" }});
    defer own.close();
    const model = &own.stage.files.current().model;
    try wait_for(&own, is_ready);
    try own.stage.press("ctrl+shift+o");
    try hear(&own);
    try own.stage.write("pe");
    try own.stage.press("enter");
    try std.testing.expectEqual(3, model.selected()[0].cursor);
    try own.stage.press("shift+f12");
    try hear(&own);
    // They are in the order of the text.
    const rows = own.stage.files.work.rows.items;
    try std.testing.expectEqual(2, rows.len);
    try std.testing.expect(std.mem.endsWith(u8, rows[0].label, "one.c:1"));
    try std.testing.expectEqualStrings("three", rows[1].detail);
    try own.stage.press("down");
    try own.stage.press("enter");
    try std.testing.expectEqual(10, model.selected()[0].cursor);
    try own.stage.press("alt+left");
    try std.testing.expectEqual(3, model.selected()[0].cursor);
}

test "a fix, a command of the server and the format of a file" {
    var own: Project = undefined;
    try own.open(&.{.{ "one.c", "a bad b" }});
    defer own.close();
    const model = &own.stage.files.current().model;
    try wait_for(&own, has_problem);
    try own.stage.press("ctrl+shift+m");
    try own.stage.press("enter");
    try std.testing.expectEqual(2, model.selected()[0].cursor);
    // Without its edit, the server is asked for the rest of it.
    try own.stage.press("ctrl+.");
    try hear(&own);
    try std.testing.expectEqual(2, own.stage.files.work.rows.items.len);
    try own.stage.press("enter");
    try hear(&own);
    try expect_text(model, "a good b");
    try own.stage.press("ctrl+.");
    try hear(&own);
    try own.stage.write("done");
    try own.stage.press("enter");
    try hear(&own);
    try expect_text(model, "done a good b");
    try own.stage.press("alt+shift+f");
    try hear(&own);
    try expect_text(model, "d\nne a good b");
    try expect_said(&own, "Formatted");
}

fn has_arguments(own: *Project) bool {
    return own.stage.files.current().model.help.arguments.state().count > 0;
}

test "the arguments of a function while they are written" {
    var own: Project = undefined;
    try own.open(&.{.{ "one.c", "" }});
    defer own.close();
    const arguments = &own.stage.files.current().model.help.arguments;
    try wait_for(&own, is_ready);
    try own.stage.write("pick");
    try own.stage.write("(");
    var turn: u32 = 0;
    while (turn < 30) : (turn += 1) try own.stage.run(&.{});
    try wait_for(&own, has_arguments);
    try std.testing.expectEqual(1, arguments.state().active);
    try std.testing.expectEqualStrings("pick(int which)", arguments.way(1));
    try std.testing.expectEqualStrings("int which", arguments.way(1)[arguments.now[0]..arguments.now[1]]);
    try own.stage.press("up");
    try std.testing.expectEqual(0, arguments.state().active);
    try own.stage.press("escape");
    try std.testing.expect(!has_arguments(&own));
}

test "a command by its name" {
    var stage: Stage = undefined;
    try stage.open("a.c", "int a[2] = {1, 2};\n");
    defer stage.close();
    try stage.press("ctrl+shift+p");
    try stage.write("upper");
    try stage.press("enter");
    // Nothing is selected, so it is the word.
    try expect_text(stage.model, "INT a[2] = {1, 2};\n");
    // From the files to the commands and back.
    try stage.press("ctrl+p");
    try stage.write(">fold ev");
    try stage.press("escape");
    try stage.write("x");
    try expect_text(stage.model, "xINT a[2] = {1, 2};\n");
}

test "each pair of brackets has the colour of how deep it is" {
    var stage: Stage = undefined;
    try stage.open("a.c", "int a = (1 + (2));\n");
    defer stage.close();
    for (0..4) |_| try stage.run(&.{});
    var found: [look.pair_colors.len]u32 = @splat(0);
    for (stage.app.shown()) |shape| {
        if (shape.kind != .letter or !stage.is_of_text(shape)) continue;
        for (look.pair_colors, &found) |color, *count| count.* += @intFromBool(std.meta.eql(color, shape.color));
    }
    try std.testing.expectEqual(2, found[0]);
    try std.testing.expect(found[1] >= 2);
}

test "the start of a function stays at the top" {
    const lines = try repeated("    a();\n", 200, "}\n");
    defer std.testing.allocator.free(lines);
    const text = try std.mem.concat(std.testing.allocator, u8, &.{ "void f(void) {\n", lines });
    defer std.testing.allocator.free(text);
    var stage: Stage = undefined;
    try stage.open("a.c", text);
    defer stage.close();
    try std.testing.expectEqual(0, stage.model.sticky_count);
    try stage.press("ctrl+g");
    try stage.write("120");
    try stage.press("enter");
    try stage.run(&.{});
    try std.testing.expectEqual(1, stage.model.sticky_count);
    // A click goes there.
    const at: gpuzi.testing.Point = .{ .x = code_zig.gutter + 40, .y = 11 };
    try stage.run(&.{ .{ .pointer_entered = at }, .{ .button_pressed = .left }, .{ .button_released = .left } });
    try std.testing.expectEqual(0, stage.model.selected()[0].cursor);
    try std.testing.expect(stage.has_caret());
}

test "what an input method composes is seen at the cursor, and is not in the text yet" {
    var stage: Stage = undefined;
    try stage.open("a.txt", "ab");
    defer stage.close();
    try stage.press("end");
    const before = stage.count(.letter);
    try stage.compose("xyz");
    try std.testing.expectEqual(before + 3, stage.count(.letter));
    try expect_text(stage.model, "ab");
}

test "what is typed at once after the keys of the box goes to the box" {
    var stage: Stage = undefined;
    try stage.open("a.txt", "one\ntwo\n");
    defer stage.close();
    // Everything comes between two frames.
    const key: gpuzi.testing.Key = @fromBackingInt(1);
    const stroke = gpuzi.testing.stroke("ctrl+g");
    var moments: [8]gpuzi.testing.Moment = undefined;
    const inputs = [_]gpuzi.testing.Input{
        .focus_gained,
        .{ .modifiers_changed = stroke.modifiers },
        .{ .key_pressed = .{ .key = key, .stroke = stroke } },
        .{ .key_released = key },
        .{ .modifiers_changed = .{} },
        .{ .key_pressed = .{ .key = key, .text = gpuzi.testing.KeyText.of("2").? } },
        .{ .key_released = key },
    };
    stage.time_ns += 1;
    for (&moments, 0..) |*moment, index| {
        moment.* = .{ .time_ns = stage.time_ns };
        if (index < inputs.len) moment.event = .{ .input = inputs[index] };
    }
    try stage.app.run(stage.ui.view(), &moments);
    try expect_text(stage.model, "one\ntwo\n");
    try stage.press("enter");
    try std.testing.expectEqual(4, stage.model.selected()[0].cursor);
}

test "the mouse over a name says what it is, and what is wrong with it" {
    var own: Project = undefined;
    try own.open(&.{.{ "one.c", "a bad b" }});
    defer own.close();
    const stage = &own.stage;
    const model = &stage.files.current().model;
    try wait_for(&own, has_problem);
    const at: gpuzi.testing.Point = .{
        .x = code_zig.gutter + 3.5 * model.letter,
        .y = stage.caret_top() + 11,
    };
    const before = stage.count(.letter);
    try stage.rest(at);
    try std.testing.expect(model.help.is_telling);
    // The words of the problem, over the text.
    try std.testing.expect(stage.count(.letter) > before + 5);
    try std.testing.expectEqual(2, model.help.words_place);
    try std.testing.expect(model.help.problem_told().len > 0);
    // It is not the place of the cursor, and it goes away with the mouse.
    try std.testing.expectEqual(0, model.selected()[0].cursor);
    try stage.rest(.{ .x = at.x + 40 * model.letter, .y = at.y });
    try std.testing.expect(!model.help.is_telling);
}

test "the help of a name is seen, in the second file too" {
    var own: Project = undefined;
    try own.open(&.{ .{ "one.c", "a bad b" }, .{ "two.c", "c dog d" } });
    defer own.close();
    const stage = &own.stage;
    try wait_for(&own, is_ready);
    try own.show("two.c");
    try wait_for(&own, is_ready);
    const model = &stage.files.current().model;
    stage.model = model;
    const before = stage.count(.letter);
    try stage.press("ctrl+k");
    try wait_for(&own, has_words);
    try stage.draw_again();
    try std.testing.expectEqual(before + "Itisafruitoraword".len, stage.count(.letter));
    // Other words go in the same box.
    const words = &model.help.words;
    words.shrinkRetainingCapacity("It is".len);
    try stage.draw_again();
    try std.testing.expectEqual(before + "Itis".len, stage.count(.letter));
    try stage.press("escape");
    try std.testing.expectEqual(before, stage.count(.letter));
}

test "the lines at the top follow the wheel" {
    const lines = try repeated("    a();\n", 200, "}\n");
    defer std.testing.allocator.free(lines);
    const text = try std.mem.concat(std.testing.allocator, u8, &.{ "void f(void) {\n", lines });
    defer std.testing.allocator.free(text);
    var stage: Stage = undefined;
    try stage.open("a.c", text);
    defer stage.close();
    const at: gpuzi.testing.Point = .{ .x = 300, .y = 200 };
    try stage.run(&.{ .{ .pointer_entered = at }, .{ .scrolled = .{ .x = 0, .y = 30 } } });
    try std.testing.expectEqual(1, stage.model.sticky_count);
    try stage.run(&.{ .{ .pointer_entered = at }, .{ .scrolled = .{ .x = 0, .y = -30 } } });
    try std.testing.expectEqual(0, stage.model.sticky_count);
}

test "what comes to the text while a box is on its way is for the box" {
    var stage: Stage = undefined;
    try stage.open("a.txt", "one\ntwo\nthree\n");
    defer stage.close();
    for ([_][]const u8{ "2", "3" }, [_]u64{ 4, 8 }) |line, place| {
        try stage.press("ctrl+g");
        {
            var page = stage.ui.lease(stage.page).?;
            defer page.release();
            const code = page.value.state.code;
            const timers = page.context.timers();
            _ = try timers.after(code.on_with(.write, gpuzi.Typed.of(line)), 1);
            _ = try timers.after(code.on_with(.act, .enter), 2);
        }
        try stage.run(&.{});
        try expect_text(stage.model, "one\ntwo\nthree\n");
        try std.testing.expectEqual(place, stage.model.selected()[0].cursor);
    }
    try stage.write("x");
    try expect_text(stage.model, "one\ntwo\nxthree\n");
}

/// The memory of this process that no other one has, in bytes.
fn memory_own() !u64 {
    var room: [4096]u8 = undefined;
    const seen = try std.Io.Dir.cwd().readFile(std.testing.io, "/proc/self/smaps_rollup", &room);
    const name = "Private_Dirty:";
    const start = (std.mem.find(u8, seen, name) orelse return error.Unknown) + name.len;
    const end = std.mem.findScalarPos(u8, seen, start, 'k') orelse return error.Unknown;
    return 1024 * try std.fmt.parseInt(u64, std.mem.trim(u8, seen[start..end], " "), 10);
}

test "a small file takes little memory" {
    if (@import("builtin").os.tag != .linux) return error.SkipZigTest;
    const models = try std.testing.allocator.alloc(model_zig.Model, 8);
    defer std.testing.allocator.free(models);
    for (models) |*model| model.* = .{};
    defer for (models) |*model| model.close();
    // The first one has what is for all of them.
    try models[0].open("a.cpp", "int one;\n");
    const before = try memory_own();
    for (models[1..]) |*model| try model.open("a.cpp", "int one;\n");
    const each = (try memory_own() -| before) / (models.len - 1);
    if (each > 3 << 20) std.debug.print("each file takes {d} KB\n", .{each >> 10});
    try std.testing.expect(each <= 3 << 20);
}

test "the last word that changed also changes in the other places, with Tab" {
    var stage: Stage = undefined;
    try stage.open("a.c", "int count = 1;\nint a = 2;\nprint(count);\ncounted(\"x\", count);\n");
    defer stage.close();
    // Nobody asked for it, and it takes nothing.
    try stage.press("ctrl+right");
    try stage.press("ctrl+right");
    try stage.write("s");
    try stage.wait();
    try std.testing.expectEqual(null, stage.model.guess.next_edit);
    try stage.press("backspace");
    try stage.start_guesses();
    try stage.write("s");
    try std.testing.expect(!stage.model.guess.is_open());
    try stage.wait();
    try std.testing.expect(stage.model.guess.is_open());
    try std.testing.expectEqual(1, stage.model.guess.shown);
    // The first Tab goes to where the letter goes in, and nothing is written yet.
    try stage.press("tab");
    try std.testing.expectEqual(38, stage.model.selected()[0].cursor);
    try expect_text(stage.model, "int counts = 1;\nint a = 2;\nprint(count);\ncounted(\"x\", count);\n");
    try stage.press("tab");
    try expect_text(stage.model, "int counts = 1;\nint a = 2;\nprint(counts);\ncounted(\"x\", count);\n");
    // The next one is ready, on the screen, and needs only one. The larger word is another one.
    try stage.press("tab");
    try expect_text(stage.model, "int counts = 1;\nint a = 2;\nprint(counts);\ncounted(\"x\", counts);\n");
    try std.testing.expect(!stage.model.guess.is_open());
    try std.testing.expectEqual([3]u32{ 0, 2, 0 }, stage.model.guess.ended);
    // Without anything that is suggested it is a Tab again, and undo gives back one by one.
    try stage.press("ctrl+z");
    try expect_text(stage.model, "int counts = 1;\nint a = 2;\nprint(counts);\ncounted(\"x\", count);\n");
    try stage.press("ctrl+home");
    try stage.press("tab");
    try expect_text(stage.model, "    int counts = 1;\nint a = 2;\nprint(counts);\ncounted(\"x\", count);\n");
}

test "a word that is written back is not suggested, nor one that was refused" {
    var stage: Stage = undefined;
    try stage.open("a.txt", "one\n\ntwo one\n");
    defer stage.close();
    try stage.start_guesses();
    try stage.press("end");
    try stage.write("s");
    try stage.wait();
    try std.testing.expect(stage.model.guess.is_open());
    try stage.press("backspace");
    try stage.wait();
    try std.testing.expect(!stage.model.guess.is_open());
    try stage.write("s");
    try stage.wait();
    try std.testing.expect(stage.model.guess.is_open());
    try stage.press("escape");
    try std.testing.expectEqual(1, stage.model.guess.ended[c.BLK_END_REJECTED]);
    // Another letter somewhere else does not bring it back.
    try stage.press("down");
    try stage.write("x");
    try stage.wait();
    try std.testing.expect(!stage.model.guess.is_open());
    // Stopping takes away what there is.
    try stage.press("ctrl+shift+p");
    try stage.write("suggest the last");
    try stage.press("enter");
    try std.testing.expectEqual(null, stage.model.guess.next_edit);
}

test "the letters of a suggestion have room inside of the row, and the cursor is before them" {
    var stage: Stage = undefined;
    try stage.open("a.txt", "one\n\none = 2;\n");
    defer stage.close();
    try stage.start_guesses();
    try stage.press("end");
    const letter = stage.model.letter;
    const before = stage.model.box_of(9).left;
    const letters = stage.count(.letter);
    try stage.write("s");
    try stage.wait();
    // The `s` that was written, the one that is suggested, and the sign beside the numbers.
    try std.testing.expectEqual(letters + 3, stage.count(.letter));
    const row_top = 2 * model_zig.row_height;
    const sign = stage.letter_of(look.accent, code_zig.gutter).?;
    try std.testing.expect(sign[1] >= row_top and sign[1] < row_top + model_zig.row_height);
    const moved = stage.model.box_of(10).left;
    try std.testing.expectApproxEqAbs(@as(f32, @floatFromInt(before)) + letter, @as(f32, @floatFromInt(moved)), 1.5);
    try stage.press("tab");
    try std.testing.expectEqual(9, stage.model.selected()[0].cursor);
    // At the end of the word: what is suggested goes after the cursor.
    try std.testing.expectApproxEqAbs(3 * letter, stage.caret_x().?, 1.5);
    try stage.press("escape");
    try std.testing.expectEqual(null, stage.model.guess.room);
    try std.testing.expectEqual(letters + 1, stage.count(.letter));
}

test "a suggestion out of the screen has a small window, and a sign of where it is" {
    var stage: Stage = undefined;
    const text = try repeated("nothing here\n", 300, "print(first, second, \"x\");\n");
    defer std.testing.allocator.free(text);
    @memcpy(text[0..7], "second ");
    try stage.open("a.c", text);
    defer stage.close();
    try stage.start_guesses();
    // Another word with the same letters at its start: both of them are seen.
    try stage.press("ctrl+shift+right");
    try stage.write("last");
    try std.testing.expect(!stage.has_box(look.new_letters_color));
    const string = look.color_of("string");
    try std.testing.expectEqual(null, stage.letter_of(string, 900));
    try stage.wait();
    try std.testing.expect(stage.has_box(look.new_letters_color));
    // Its letters have the colours of its line, which nobody has seen yet.
    try std.testing.expect(stage.letter_of(string, 900) != null);
    const height: f32 = @floatFromInt(stage.model.view_settings().height);
    const down = stage.letter_of(look.accent, code_zig.gutter).?;
    try std.testing.expect(down[1] >= height - 2 * model_zig.row_height);
    try stage.press("tab");
    try std.testing.expectEqual(300, stage.model.cursor_position().line);
    try std.testing.expect(stage.caret_top() < height);
    // The first line is far now, and the window is not needed here.
    const here = stage.letter_of(look.accent, code_zig.gutter).?;
    try std.testing.expectApproxEqAbs(stage.caret_top(), here[1], model_zig.row_height);
    try stage.press("ctrl+home");
    const again = stage.letter_of(look.accent, code_zig.gutter).?;
    try std.testing.expect(again[1] >= height - 2 * model_zig.row_height);
    // It goes there again: the cursor went away.
    try stage.press("tab");
    try stage.press("tab");
    const last = try stage.model.whole_text(std.testing.allocator);
    defer std.testing.allocator.free(last);
    try std.testing.expect(std.mem.endsWith(u8, last, "\nprint(first, last, \"x\");\n"));
    try std.testing.expect(!stage.has_box(look.new_letters_color));
}

test "going to a suggestion in a fold opens it" {
    var stage: Stage = undefined;
    try stage.open("a.c", "int one;\nint main(void) {\n    use(one);\n    more();\n}\n");
    defer stage.close();
    try stage.start_guesses();
    try stage.press("down");
    try stage.press("ctrl+shift+[");
    try std.testing.expectEqual(1, stage.model.fold_at(1).?.is_collapsed);
    try stage.press("ctrl+home");
    try stage.press("end");
    try stage.press("left");
    try stage.write("s");
    try stage.wait();
    try std.testing.expect(stage.model.guess.is_open());
    try stage.press("tab");
    try std.testing.expectEqual(0, stage.model.fold_at(1).?.is_collapsed);
    try stage.press("tab");
    try expect_text(stage.model, "int ones;\nint main(void) {\n    use(ones);\n    more();\n}\n");
}

test "suggestions with the keys of Vim" {
    var own: Project = undefined;
    try own.open(&.{ .{ "one.txt", "one\n\none two\n" }, .{ "two.txt", "x\n" } });
    defer own.close();
    const stage = &own.stage;
    try own.start_vim();
    try stage.start_guesses();
    for ("ciw") |letter| try stage.write(&.{letter});
    try stage.write("six");
    try stage.wait();
    try std.testing.expect(stage.model.guess.is_open());
    try stage.press("escape");
    // Also in Normal mode.
    try std.testing.expect(stage.model.guess.is_open());
    try stage.press("tab");
    try stage.press("tab");
    try expect_text(stage.model, "six\n\nsix two\n");
    // Another file has its own.
    try own.show("two.txt");
    try std.testing.expect(stage.model.guess.next_edit != null);
}

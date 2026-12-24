//! Somebody who presses keys and the mouse without looking. Nothing may stop the window, and undoing
//! everything gives back each text as it was. `-Dsteps=20000 -Dseed=7` does more, and other ones.
const std = @import("std");
const gpuzi = @import("gpuzi");
const c = @import("blinky");
const action = @import("action.zig");
const options = @import("test_paths");
const window = @import("window_test.zig");
const Model = @import("model.zig").Model;

const texts = [_][2][]const u8{
    .{
        "one.c",
        \\// 中文 and 👨‍👩‍👧, a bad name
        \\struct point { int x, y; };
        \\int add(int first, int second) {
        \\    if (first > 0) {
        \\        return add(first - 1, second + 1); /* bad */
        \\    }
        \\    return second;
        \\}
        \\
    },
    .{ "two.c", "int main(void) {\n\tint bad = add(1, 2);\n\treturn bad;\n}" },
    .{ "three.md", "# नमस्ते\n\n" ++ "- a [link](x) with `code`, which goes on until it needs another row. " ++
        "And it goes on, for the lines of this window wrap: كَتَبَتْ and שָׁלוֹם\n\n```c\nint a;\n```\n" },
};

const words = [_][]const u8{ "a", "add", "(", ")", "{", "}", "[", "\"", "'", "/", "*", " ", "\t", "中", "é", "x = 1;", ".", ">", ":", "@", "#", "1" };

const Monkey = struct {
    own: window.Project,
    random: std.Random,
    at: gpuzi.testing.Point = .{ .x = 100, .y = 60 },
    is_held: bool = false,

    /// It saves what is open, so nothing of somebody else may be.
    fn stay_inside(monkey: *const Monkey) !void {
        const own = &monkey.own;
        if (!std.mem.eql(u8, own.stage.files.folder, own.at)) return error.Outside;
        for (own.stage.files.list.items) |one| {
            const is_inside = std.mem.startsWith(u8, one.path, own.at) and one.path[own.at.len] == '/';
            if (!is_inside) return error.Outside;
        }
    }

    fn step(monkey: *Monkey) !void {
        const stage = &monkey.own.stage;
        try monkey.stay_inside();
        const random = monkey.random;
        switch (random.uintLessThan(u32, 100)) {
            0...39 => try monkey.press(action.shortcuts[random.uintLessThan(usize, action.shortcuts.len)].stroke),
            40...64 => try stage.write(words[random.uintLessThan(usize, words.len)]),
            65...79 => try monkey.point(),
            80...86 => try stage.run(&.{
                .{ .pointer_entered = monkey.at },
                .{ .scrolled = .{ .x = 0, .y = (random.float(f32) - 0.5) * 900 } },
            }),
            87...89 => try stage.rest(monkey.at),
            90...92 => try stage.compose(words[random.uintLessThan(usize, words.len)]),
            93...95 => try monkey.press(gpuzi.testing.stroke("enter")),
            else => stage.files.listen(),
        }
    }

    fn press(monkey: *Monkey, stroke: anytype) !void {
        const key: gpuzi.testing.Key = @fromBackingInt(1);
        try monkey.own.stage.run(&.{
            .{ .modifiers_changed = stroke.modifiers },
            .{ .key_pressed = .{ .key = key, .stroke = stroke } },
            .{ .key_released = key },
            .{ .modifiers_changed = .{} },
        });
    }

    fn point(monkey: *Monkey) !void {
        const random = monkey.random;
        const from: gpuzi.testing.Point = .{ .x = random.float(f32) * 700, .y = random.float(f32) * 500 };
        monkey.at = .{ .x = random.float(f32) * 700, .y = random.float(f32) * 500 };
        const button: gpuzi.testing.Input = .{ .button_pressed = .left };
        const up: gpuzi.testing.Input = .{ .button_released = .left };
        const held: gpuzi.testing.Input = .{ .modifiers_changed = switch (random.uintLessThan(u32, 6)) {
            0 => .{ .ctrl = true },
            1 => .{ .alt = true },
            2 => .{ .shift = true },
            else => .{},
        } };
        const stage = &monkey.own.stage;
        switch (random.uintLessThan(u32, 3)) {
            0 => try stage.run(&.{ held, .{ .pointer_entered = monkey.at }, button, up }),
            1 => try stage.run(&.{ .{ .pointer_entered = monkey.at }, button, up, button, up, button, up }),
            else => try stage.run(&.{ held, .{ .pointer_entered = from }, button, .{ .pointer_moved = monkey.at }, up }),
        }
    }
};

fn text_of(model: *const Model) ![]u8 {
    const text = c.blk_document_text(model.document);
    const size = c.blk_text_end(text).byte;
    const made = try std.testing.allocator.alloc(u8, size);
    var at: u64 = 0;
    while (at < size) {
        var bytes: [*c]const u8 = null;
        var count: u64 = 0;
        std.debug.assert(c.blk_text_chunk(text, at, &bytes, &count) == c.BLK_OK);
        @memcpy(made[at..][0..count], bytes[0..count]);
        at += count;
    }
    return made;
}

/// All the way back and all the way forward.
fn undo_all(model: *Model, name: []const u8) !void {
    const gpa = std.testing.allocator;
    const last = try text_of(model);
    defer gpa.free(last);
    while (model.document_info().can_undo == 1) try std.testing.expect(model.run(c.BLK_DO_UNDO, .{}));
    const first = try text_of(model);
    defer gpa.free(first);
    for (texts) |one| if (std.mem.eql(u8, name, one[0])) try std.testing.expectEqualStrings(one[1], first);
    while (model.document_info().can_redo == 1) try std.testing.expect(model.run(c.BLK_DO_REDO, .{}));
    const again = try text_of(model);
    defer gpa.free(again);
    try std.testing.expectEqualStrings(last, again);
}

test "whatever the keys and the mouse do" {
    var prng: std.Random.DefaultPrng = .init(options.seed);
    var monkey: Monkey = .{ .own = undefined, .random = prng.random() };
    try monkey.own.open(&texts);
    defer monkey.own.close();
    for (texts) |one| try monkey.own.show(one[0]);
    for (0..options.steps) |index| {
        errdefer std.debug.print("step {d} of the seed {d}\n", .{ index, options.seed });
        try monkey.step();
    }
    const files = &monkey.own.stage.files;
    for (files.list.items) |one| {
        // One that was closed and opened again starts with what was saved.
        const is_first = one.model.number <= texts.len;
        try undo_all(&one.model, if (is_first) std.fs.path.basename(one.path) else "");
    }
}

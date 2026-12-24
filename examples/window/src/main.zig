//! An editor in a window: Blinky says what is in each row, and gpuzi draws it with a real font.
//!
//! blinky_window FILE...
const std = @import("std");
const gpuzi = @import("gpuzi");
const files_zig = @import("files.zig");
const model_zig = @import("model.zig");
const page_zig = @import("page.zig");
const Files = files_zig.Files;

pub const ui_options: gpuzi.Ui.Options = .{
    .entities = &.{
        .of(page_zig.Page, 1),
        .of(@import("code.zig").Code, 1),
        .of(@import("popup.zig").Popup, 1),
        .of(gpuzi.TextField, 3),
    },
    // The thread that waits for each language server only says that there is something.
    .sources = .{ .channels = &@as([files_zig.servers_max]u32, @splat(16)) },
    .fonts = .{ .families = &.{.{ .name = "JetBrains Mono" }} },
    .shortcuts = @import("action.zig").shortcuts,
};

fn kept_folder(init: std.process.Init) !?[]const u8 {
    const names = init.environ_map;
    const gpa = init.arena.allocator();
    if (names.get("XDG_STATE_HOME")) |state| {
        if (std.fs.path.isAbsolute(state)) return try std.fmt.allocPrint(gpa, "{s}/blinky", .{state});
    }
    const home = names.get("HOME") orelse return null;
    return try std.fmt.allocPrint(gpa, "{s}/.local/state/blinky", .{home});
}

pub fn main(init: std.process.Init) !void {
    const arguments = try init.minimal.args.toSlice(init.arena.allocator());
    if (arguments.len < 2) {
        std.debug.print("usage: blinky_window FILE...\n", .{});
        std.process.exit(2);
    }
    var ui: gpuzi.Ui = try .init(init.gpa, ui_options);
    defer ui.deinit(init.gpa);
    var files: Files = try .init(init.gpa, init.io, arguments[1]);
    defer files.deinit();
    files.kept = try kept_folder(init);
    // The window closes without asking.
    defer _ = files.keep_unsaved();
    for (&files.ends, 0..) |*end, index| end.* = ui.channels().open_pair(.of(index), .lines);
    for (arguments[1..]) |path| try files.open(path);
    files.at = 0;
    const page = try page_zig.show(init.gpa, &ui, &files);
    for (0..files_zig.servers_max) |index| ui.listen(.of(index), page.on(.wake_up));
    {
        var lease = ui.lease(page).?;
        defer lease.release();
        _ = try lease.context.timers().after(lease.context.on(.look_at_disk), page_zig.look_ns);
    }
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
    _ = @import("monkey_test.zig");
    _ = @import("project.zig");
    _ = @import("quick.zig");
    _ = @import("arguments.zig");
    _ = @import("commands.zig");
}

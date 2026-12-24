//! An editor in a window: Blinky says what is in each row, and gpuzi draws it with a real font.
//!
//! blinky_window FILE
const std = @import("std");
const gpuzi = @import("gpuzi");
const file = @import("file.zig");
const model_zig = @import("model.zig");
const page_zig = @import("page.zig");
const project = @import("project.zig");
const Wake = @import("wake.zig").Wake;
const Model = model_zig.Model;

pub const ui_options: gpuzi.Ui.Options = .{
    .entities = &.{
        .of(page_zig.Page, 1),
        .of(@import("code.zig").Code, 1),
        .of(@import("popup.zig").Popup, 1),
        .of(gpuzi.TextField, 2),
    },
    // The thread that waits for the language server only says that there is something.
    .sources = .{ .channels = &.{16} },
    .fonts = .{ .families = &.{.{ .name = "JetBrains Mono" }} },
    .shortcuts = @import("action.zig").shortcuts,
};

const server_channel: gpuzi.ChannelIndex = .of(0);

/// Without a server the editor does the rest.
fn start_server(ui: *gpuzi.Ui, io: std.Io, page: gpuzi.Entity(page_zig.Page), model: *Model, wake: *Wake, path: []const u8) !void {
    const server = project.server_of(path) orelse return;
    var path_room: [std.Io.Dir.max_path_bytes:0]u8 = undefined;
    const size = try std.Io.Dir.cwd().realPathFile(io, path, &path_room);
    path_room[size] = 0;
    const real = path_room[0..size :0];
    var folder_room: [std.Io.Dir.max_path_bytes:0]u8 = undefined;
    const folder = try std.fmt.bufPrintSentinel(&folder_room, "{s}", .{project.folder_of(io, real)}, 0);
    if (!model.help.start(model, server.command, folder, real, server.language)) return;
    ui.listen(server_channel, page.on(.wake_up));
    const end = ui.channels().open_pair(server_channel, .lines) orelse return;
    wake.start(&model.help.link, end) catch return end.close();
    var lease = ui.lease(page).?;
    defer lease.release();
    lease.value.data.wake = wake;
}

pub fn main(init: std.process.Init) !void {
    const arguments = try init.minimal.args.toSlice(init.arena.allocator());
    if (arguments.len != 2) {
        std.debug.print("usage: blinky_window FILE\n", .{});
        std.process.exit(2);
    }
    const path = arguments[1];
    const text = try file.read(init.io, init.gpa, path);
    defer init.gpa.free(text);
    const model = try init.gpa.create(Model);
    defer init.gpa.destroy(model);
    model.* = .{};
    defer model.close();
    try model.open(path, text);

    var ui: gpuzi.Ui = try .init(init.gpa, ui_options);
    defer ui.deinit(init.gpa);
    const page = try page_zig.show(init.gpa, &ui, init.io, path, model);
    var wake: Wake = .{};
    // Before the model, which ends the server.
    defer wake.stop();
    start_server(&ui, init.io, page, model, &wake, path) catch |failure| {
        std.log.warn("no language server: {t}", .{failure});
    };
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

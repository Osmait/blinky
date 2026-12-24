//! Which language server a file has, and the folder where it works.
const std = @import("std");
const Io = std.Io;

pub const Server = struct { end: []const u8, language: []const u8, command: [:0]const u8 };

const servers = [_]Server{
    .{ .end = ".c", .language = "c", .command = "clangd" },
    .{ .end = ".h", .language = "c", .command = "clangd" },
    .{ .end = ".cc", .language = "cpp", .command = "clangd" },
    .{ .end = ".cpp", .language = "cpp", .command = "clangd" },
    .{ .end = ".hpp", .language = "cpp", .command = "clangd" },
    .{ .end = ".zig", .language = "zig", .command = "zls" },
    .{ .end = ".rs", .language = "rust", .command = "rust-analyzer" },
    .{ .end = ".go", .language = "go", .command = "gopls" },
};

pub fn server_of(path: []const u8) ?Server {
    for (servers) |one| if (std.mem.eql(u8, std.fs.path.extension(path), one.end)) return one;
    return null;
}

/// The folder of the project of a file: the first one above it that has something of a project, or
/// its own. The path is a whole one.
pub fn folder_of(io: Io, path: []const u8) []const u8 {
    const signs = [_][]const u8{ ".git", "compile_commands.json", "build.zig", "Cargo.toml", "go.mod" };
    const own = std.fs.path.dirname(path) orelse "/";
    var folder = own;
    while (true) {
        for (signs) |sign| {
            var room: [Io.Dir.max_path_bytes]u8 = undefined;
            const tried = std.fmt.bufPrint(&room, "{s}/{s}", .{ folder, sign }) catch continue;
            if (Io.Dir.cwd().access(io, tried, .{})) return folder else |_| {}
        }
        folder = std.fs.path.dirname(folder) orelse return own;
    }
}

/// The files of a project, from its folder and each one with a zero after it: the ones of git that it
/// does not ignore. It is for `free`.
pub fn list(io: Io, gpa: std.mem.Allocator, folder: []const u8) ![]u8 {
    const result = try std.process.run(gpa, io, .{
        .argv = &.{ "git", "-C", folder, "ls-files", "-z", "--cached", "--others", "--exclude-standard" },
        .stdout_limit = .limited(64 << 20),
        .stderr_limit = .limited(1 << 16),
    });
    gpa.free(result.stderr);
    return result.stdout;
}

/// The path of an address such as `file:///home/a/b%20c`. Null if it is of something else.
pub fn path_of(address: []const u8, room: []u8) ?[]const u8 {
    const start = "file://";
    if (!std.mem.startsWith(u8, address, start) or address.len - start.len > room.len) return null;
    @memcpy(room[0 .. address.len - start.len], address[start.len..]);
    return std.Uri.percentDecodeInPlace(room[0 .. address.len - start.len]);
}

test "the path of an address" {
    var room: [64]u8 = undefined;
    try std.testing.expectEqualStrings("/a/b c", path_of("file:///a/b%20c", &room).?);
    try std.testing.expectEqual(null, path_of("https://a/b", &room));
}

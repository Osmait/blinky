//! Which language server a file has, and the folder where it works.
const std = @import("std");
const Io = std.Io;

pub const Server = struct {
    end: []const u8,
    language: []const u8,
    command: [:0]const u8,
    /// What a folder has if it is a project of this language.
    signs: []const []const u8,
};

const signs_c = [_][]const u8{ "compile_commands.json", "compile_flags.txt", ".clangd", ".git" };

const servers = [_]Server{
    .{ .end = ".c", .language = "c", .command = "clangd", .signs = &signs_c },
    .{ .end = ".h", .language = "c", .command = "clangd", .signs = &signs_c },
    .{ .end = ".cc", .language = "cpp", .command = "clangd", .signs = &signs_c },
    .{ .end = ".cpp", .language = "cpp", .command = "clangd", .signs = &signs_c },
    .{ .end = ".hpp", .language = "cpp", .command = "clangd", .signs = &signs_c },
    .{ .end = ".zig", .language = "zig", .command = "zls", .signs = &.{"build.zig"} },
    .{ .end = ".rs", .language = "rust", .command = "rust-analyzer", .signs = &.{"Cargo.toml"} },
    .{ .end = ".go", .language = "go", .command = "gopls", .signs = &.{ "go.work", "go.mod" } },
};

pub fn server_of(path: []const u8) ?Server {
    for (servers) |one| if (std.mem.eql(u8, std.fs.path.extension(path), one.end)) return one;
    return null;
}

/// The folder of the project of a file: the one of git, which may have projects of several languages
/// inside. Without it, the first one that has something of a project, or its own. The path is whole.
pub fn folder_of(io: Io, path: []const u8) []const u8 {
    const others = [_][]const u8{ "compile_commands.json", "build.zig", "Cargo.toml", "go.mod" };
    return folder_with(io, path, &.{".git"}) orelse
        folder_with(io, path, &others) orelse
        std.fs.path.dirname(path) orelse "/";
}

/// The first folder above a file that has one of these.
pub fn folder_with(io: Io, path: []const u8, signs: []const []const u8) ?[]const u8 {
    var folder = std.fs.path.dirname(path) orelse return null;
    while (true) {
        for (signs) |sign| {
            var room: [Io.Dir.max_path_bytes]u8 = undefined;
            const tried = std.fmt.bufPrint(&room, "{s}/{s}", .{ folder, sign }) catch continue;
            if (Io.Dir.cwd().access(io, tried, .{})) return folder else |_| {}
        }
        folder = std.fs.path.dirname(folder) orelse return null;
    }
}

test "the folder of a project, and the one of a language inside of it" {
    const io = std.testing.io;
    var made = std.testing.tmpDir(.{});
    defer made.cleanup();
    try made.dir.createDirPath(io, ".git");
    try made.dir.createDirPath(io, "app/src");
    try made.dir.writeFile(io, .{ .sub_path = "app/go.mod", .data = "" });
    var room: [Io.Dir.max_path_bytes]u8 = undefined;
    const top = room[0..try made.dir.realPath(io, &room)];
    var room_path: [Io.Dir.max_path_bytes]u8 = undefined;
    const path = try std.fmt.bufPrint(&room_path, "{s}/app/src/a.go", .{top});
    try std.testing.expectEqualStrings(top, folder_of(io, path));
    try std.testing.expectEqualStrings(path[0 .. top.len + 4], folder_with(io, path, server_of(path).?.signs).?);
}

/// The files of a project, from its folder and each one with a zero after it: the ones of git that it
/// does not ignore, or without git all but the hidden ones. It is for `free`.
pub fn list(io: Io, gpa: std.mem.Allocator, folder: []const u8) ![]u8 {
    const asked = [_][]const u8{
        "git",           "-C",       folder,     "ls-files",
        "-z",            "--cached", "--others", "--exclude-standard",
        // During a merge, a file with a conflict is there up to three times.
        "--deduplicate",
    };
    const result = std.process.run(gpa, io, .{
        .argv = &asked,
        .stdout_limit = .limited(64 << 20),
        .stderr_limit = .limited(1 << 16),
    }) catch |failure| return if (failure == error.FileNotFound) walk(io, gpa, folder) else failure;
    gpa.free(result.stderr);
    if (result.term.success()) return result.stdout;
    gpa.free(result.stdout);
    return walk(io, gpa, folder);
}

/// The folder may be the one of a person, with everything inside. Of that, what is nearest.
const walked_max = 100_000;

fn walk(io: Io, gpa: std.mem.Allocator, folder: []const u8) ![]u8 {
    var text: std.ArrayList(u8) = .empty;
    errdefer text.deinit(gpa);
    // The folders of this depth, and the ones inside of them, each with its path from the first.
    var now: std.ArrayList([]const u8) = .empty;
    var next: std.ArrayList([]const u8) = .empty;
    var memory: std.heap.ArenaAllocator = .init(gpa);
    defer memory.deinit();
    const names = memory.allocator();
    const top = try Io.Dir.cwd().openDir(io, folder, .{ .iterate = true });
    defer top.close(io);
    try now.append(names, "");
    var count: u32 = 0;
    while (now.items.len > 0) {
        for (now.items) |path| {
            // One that nobody may read has nothing to show.
            const open = top.openDir(io, if (path.len == 0) "." else path, .{ .iterate = true }) catch continue;
            defer open.close(io);
            var iterator = open.iterate();
            while (iterator.next(io) catch null) |entry| {
                if (entry.name[0] == '.') continue;
                count += 1;
                if (count > walked_max) return text.toOwnedSlice(gpa);
                const slash = if (path.len == 0) "" else "/";
                switch (entry.kind) {
                    .directory => {
                        const inside = try std.fmt.allocPrint(names, "{s}{s}{s}", .{ path, slash, entry.name });
                        try next.append(names, inside);
                    },
                    // A link to a folder would be one more way to the same files.
                    .file => try text.print(gpa, "{s}{s}{s}\x00", .{ path, slash, entry.name }),
                    else => {},
                }
            }
        }
        now.clearRetainingCapacity();
        std.mem.swap(std.ArrayList([]const u8), &now, &next);
    }
    return text.toOwnedSlice(gpa);
}

test "the files of a folder without git, and of a merge with a conflict" {
    const io = std.testing.io;
    const gpa = std.testing.allocator;
    var made = std.testing.tmpDir(.{});
    defer made.cleanup();
    try made.dir.createDirPath(io, "inside/more");
    for ([_][]const u8{ "a.c", "inside/more/b.c", ".hidden" }) |name| {
        try made.dir.writeFile(io, .{ .sub_path = name, .data = "" });
    }
    var room: [Io.Dir.max_path_bytes]u8 = undefined;
    const top = room[0..try made.dir.realPath(io, &room)];
    const walked = try walk(io, gpa, top);
    defer gpa.free(walked);
    try std.testing.expectEqualStrings("a.c\x00inside/more/b.c\x00", walked);
    // The index of a merge has the three versions of the file.
    const script =
        \\git init -q . && blob=$(git hash-object -w a.c) &&
        \\printf '100644 %s 1\ta.c\n100644 %s 2\ta.c\n100644 %s 3\ta.c\n' $blob $blob $blob |
        \\git update-index --index-info && rm -r inside .hidden
    ;
    const done = try std.process.run(gpa, io, .{ .argv = &.{ "sh", "-c", script }, .cwd = .{ .path = top } });
    defer gpa.free(done.stdout);
    defer gpa.free(done.stderr);
    try std.testing.expectEqualStrings("", done.stderr);
    const listed = try list(io, gpa, top);
    defer gpa.free(listed);
    try std.testing.expectEqualStrings("a.c\x00", listed);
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

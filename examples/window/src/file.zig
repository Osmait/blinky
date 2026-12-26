//! Reading a file, and writing it whole or not at all.
const std = @import("std");
const builtin = @import("builtin");
const c = @import("blinky");
const Io = std.Io;
const Dir = std.Io.Dir;

const bytes_max = 1 << 30;

/// The text of a file, which is empty if it is a new one. It is for `free`.
pub fn read(io: Io, gpa: std.mem.Allocator, path: []const u8) ![]u8 {
    return Dir.cwd().readFileAlloc(io, path, gpa, .limited(bytes_max)) catch |failure| switch (failure) {
        error.FileNotFound => gpa.alloc(u8, 0),
        else => failure,
    };
}

fn target_of(io: Io, path: []const u8, room: *[Dir.max_path_bytes]u8) ![]const u8 {
    _ = Dir.cwd().readLink(io, path, room) catch return path;
    // Once it is there, it has a path.
    const target = try Dir.cwd().createFile(io, path, .{ .truncate = false });
    target.close(io);
    return room[0..try Dir.cwd().realPathFile(io, path, room)];
}

const Owner = struct { user: u32, group: u32 };

/// Null where nobody can say it, and then nobody gives the file back to its owner.
fn owner_of(file: Io.File) ?Owner {
    if (builtin.os.tag != .linux) return null;
    const linux = std.os.linux;
    var known: linux.Statx = undefined;
    const done = linux.statx(file.handle, "", linux.AT.EMPTY_PATH, .{ .UID = true, .GID = true }, &known);
    if (linux.errno(done) != .SUCCESS) return null;
    return .{ .user = known.uid, .group = known.gid };
}

/// Writes the text as the file has it, and says how many bytes that is. Without a file it only counts.
fn pour(io: Io, file: ?Io.File, text: ?*const c.blk_text, info: *const c.blk_document_info) !u64 {
    var save = std.mem.zeroes(c.blk_save);
    save.size = @sizeOf(c.blk_save);
    save.newline = info.newline;
    if (info.has_mark != 0) save.flags = c.BLK_SAVE_MARK;
    var part: [65_536]u8 = undefined;
    var whole: u64 = 0;
    while (true) {
        var size: u64 = 0;
        if (c.blk_text_save(text, &save, &part, part.len, &size) != c.BLK_OK) return error.Refused;
        if (size == 0) return whole;
        if (file) |some| try some.writeStreamingAll(io, part[0..size]);
        whole += size;
    }
}

/// All of the text goes to the file, over what it had. Nothing is written if there is no room for all
/// of it: the file may be the only one that there is.
fn fill(io: Io, file: Io.File, text: ?*const c.blk_text, info: *const c.blk_document_info) !void {
    if (!c.file_room_take(file.handle, try pour(io, null, text, info))) return failure_of_disk();
    const size = try pour(io, file, text, info);
    if (!c.file_end_set(file.handle, size)) return failure_of_disk();
    try file.sync(io);
}

fn failure_of_disk() error{ NoSpaceLeft, DiskQuota, FileTooBig, InputOutput } {
    return switch (std.c.errno(@as(c_int, -1))) {
        .NOSPC => error.NoSpaceLeft,
        .DQUOT => error.DiskQuota,
        .FBIG => error.FileTooBig,
        else => error.InputOutput,
    };
}

/// Writes over the same file. If the power goes meanwhile, a part of it is lost.
fn write_over(io: Io, path: []const u8, text: ?*const c.blk_text, info: *const c.blk_document_info) !void {
    const file = try Dir.cwd().createFile(io, path, .{ .truncate = false });
    defer file.close(io);
    try fill(io, file, text, info);
}

/// Writes a text beside its file, and then puts it in its place: if something fails, the old file
/// is still there. It keeps the permissions, the owner and in Linux the access list, and a link still
/// goes to the same file.
/// Where a new file cannot be the same one, it writes over it: one with two names, one of somebody
/// else, or one whose folder is not for us.
pub fn write(io: Io, path: []const u8, text: ?*const c.blk_text, info: *const c.blk_document_info) !void {
    var room: [Dir.max_path_bytes]u8 = undefined;
    const real = if (Dir.cwd().realPathFile(io, path, &room)) |size| room[0..size] else |failure| switch (failure) {
        // A new file, or a link to one that is not there yet.
        error.FileNotFound => try target_of(io, path, &room),
        else => return failure,
    };
    var permissions: Io.File.Permissions = .default_file;
    var owner: ?Owner = null;
    var old_file: ?Io.File = null;
    defer if (old_file) |file| file.close(io);
    if (Dir.cwd().statFile(io, real, .{})) |old| {
        // To take the place of a file that nobody may write would be to write it.
        try Dir.cwd().access(io, real, .{ .write = true });
        if (old.nlink > 1) return write_over(io, real, text, info);
        permissions = old.permissions;
        // Who may write a file and not read it writes over it.
        old_file = Dir.cwd().openFile(io, real, .{}) catch return write_over(io, real, text, info);
        owner = owner_of(old_file.?);
    } else |failure| switch (failure) {
        error.FileNotFound => {},
        else => return failure,
    }
    const options: Dir.CreateFileAtomicOptions = .{ .permissions = permissions, .replace = true };
    var made = Dir.cwd().createFileAtomic(io, real, options) catch |failure| switch (failure) {
        error.AccessDenied, error.PermissionDenied => {
            return if (old_file != null) write_over(io, real, text, info) else failure;
        },
        else => return failure,
    };
    defer made.deinit(io);
    if (owner) |old| if (!std.meta.eql(owner_of(made.file), @as(?Owner, old))) {
        made.file.setOwner(io, old.user, old.group) catch return write_over(io, real, text, info);
    };
    // What the process may not give to a new file is taken out of it when it is made.
    if (permissions != Io.File.Permissions.default_file) try made.file.setPermissions(io, permissions);
    if (old_file) |from| if (!c.file_attributes_copy(from.handle, made.file.handle)) {
        return write_over(io, real, text, info);
    };
    // All of it is in the disk before the name: if the power goes, the name is of the old text or
    // of all the new one.
    try fill(io, made.file, text, info);
    made.replace(io) catch |failure| switch (failure) {
        // Another file is mounted over it, or the folder does not let its files go.
        error.FileBusy, error.AccessDenied, error.PermissionDenied => {
            return if (old_file != null) write_over(io, real, text, info) else failure;
        },
        else => return failure,
    };
}

//! The open files, the project that they are of, and the servers that help with them.
const std = @import("std");
const gpuzi = @import("gpuzi");
const c = @import("blinky");
const file = @import("file.zig");
const model_zig = @import("model.zig");
const project = @import("project.zig");
const Model = model_zig.Model;
const Server = @import("server.zig").Server;
const Vim = @import("vim.zig").Vim;
const Listing = @import("listing.zig").Listing;
const Work = @import("work.zig").Work;
const Io = std.Io;
const Dir = std.Io.Dir;

pub const servers_max = 4;
/// Only for this person: a text that is kept may be of a file that nobody else reads.
const kept_permissions: Io.File.Permissions = .fromMode(0o700);
/// Places to go back to.
const trail_max = 64;

pub const File = struct {
    /// For people: from the folder of the project if it is in it.
    name: []const u8,
    /// The whole one.
    path: [:0]u8,
    model: Model = .{},
    /// The content of the document that is in the file.
    saved_content: u32 = 0,
    /// Of the file when it was read or written. Null if it is not there.
    stamp: ?Stamp = null,
    /// The file starts with a byte order mark.
    has_mark: bool = false,
    /// What somebody else wrote while this one had changes: the last one that `look` told of, and the
    /// one that `save` asked about. Saving again writes over that one, and over no other.
    told: ?Version = null,
    asked: ?Version = null,
    /// Another program deleted the file, so the text is its only copy until it is saved. It is said once.
    is_gone: bool = false,
    is_gone_told: bool = false,
    /// The file has bytes that are not UTF-8, which the text does not have. Saving asks once for each
    /// content.
    is_replaced: bool = false,
    replaced_asked: ?u32 = null,
    /// The lines of the file end in more than one way, and saving leaves only one. The content that it
    /// had then: once it is another one, the line below has something else to say.
    mixed_content: ?u32 = null,
    /// The kept text that this window wrote or read. Another one is of another window.
    kept: ?Kept = null,
    /// That one, open and with its lock while the window is, so that no other window takes it.
    guard: ?Io.File = null,
    /// The content of the last time that somebody looked, and the one that is kept.
    looked_content: ?u32 = null,
    kept_content: ?u32 = null,
    /// What was not saved the last time. If it was refused, it goes on waiting.
    restored_content: u32 = 0,
    restored: enum { no, yes, refused } = .no,
    /// Somebody closes the window without its changes.
    is_thrown: bool = false,

    pub fn is_changed(self: *const File) bool {
        return self.is_gone or self.model.document_info().content != self.saved_content;
    }
};

/// Whether a text has more than one of `\n`, `\r\n` and `\r`, or only the last one, which is not kept.
fn has_mixed_ends(text: []const u8) bool {
    const pairs = std.mem.count(u8, text, "\r\n");
    const has_return = std.mem.countScalar(u8, text, '\r') > pairs;
    return has_return or (pairs > 0 and std.mem.countScalar(u8, text, '\n') > pairs);
}

const Stamp = struct { time: i96, size: u64 };

/// Of a file that may not be there.
const Version = struct { stamp: ?Stamp };

/// Each text that is kept is another file of the disk, also with the same name.
const Kept = struct { number: u8, inode: Io.File.INode };
/// Until the window closes, a larger text is not kept: writing it would be noticed.
const kept_bytes_max = 4 << 20;
/// How many windows may keep a text of the same file.
const kept_max = 16;

const Step = struct { path: [:0]const u8, place: u64 };

pub const Files = struct {
    gpa: std.mem.Allocator,
    io: Io,
    /// Of the project of the first file.
    folder: [:0]u8,
    list: std.ArrayList(*File) = .empty,
    at: usize = 0,
    languages: model_zig.Languages = .{},
    servers: [servers_max]?*Server = @splat(null),
    /// What the thread of each server wakes the window with. Null in a test.
    ends: [servers_max]?gpuzi.ChannelEnd = @splat(null),
    has_servers: bool = true,
    /// The largest file that a server is told about.
    server_text_max: u64 = 64 << 20,
    /// What a server was asked to do.
    work: Work = .{},
    /// Instead of the server of each language, for a test.
    command: ?[:0]const u8 = null,
    /// The files of the project.
    listing: Listing = .{},
    /// How many files were opened up to now.
    opened: u32 = 0,
    trail: std.ArrayList(Step) = .empty,
    /// The names of `trail`, which live longer than their files.
    names: std.heap.ArenaAllocator,
    /// The folder for what is not saved when the window closes, which nobody can stop. Null for none.
    kept: ?[]const u8 = null,
    /// The keys of Vim, for all the files. Null for the usual ones.
    vim: ?Vim = null,
    /// What was copied last with the usual keys, in any of the files.
    copied: model_zig.Copied = .{},
    /// What a person sets for Vim, a line for each `:`.
    vim_settings: []const u8 = "",
    /// The last word that changed is suggested in its other places.
    has_guesses: bool = false,

    pub fn init(gpa: std.mem.Allocator, io: Io, path: []const u8) !Files {
        var room: [Dir.max_path_bytes]u8 = undefined;
        const real = try whole(io, path, &room);
        return .{
            .gpa = gpa,
            .io = io,
            .folder = try gpa.dupeSentinel(u8, project.folder_of(io, real), 0),
            .names = .init(gpa),
        };
    }

    pub fn deinit(files: *Files) void {
        while (files.list.items.len > 0) files.remove(files.list.items.len - 1);
        if (files.vim) |*vim| vim.stop();
        files.work.deinit();
        files.listing.deinit();
        files.copied.deinit();
        for (files.servers) |server| if (server) |some| some.stop();
        for (files.ends) |end| if (end) |some| some.close();
        files.languages.deinit();
        files.list.deinit(files.gpa);
        files.trail.deinit(files.gpa);
        files.names.deinit();
        files.gpa.free(files.folder);
        files.* = undefined;
    }

    pub fn current(files: *const Files) *File {
        return files.list.items[files.at];
    }

    /// The whole path of a file, also if it is not there yet.
    fn whole(io: Io, path: []const u8, room: *[Dir.max_path_bytes]u8) ![]const u8 {
        if (Dir.cwd().realPathFile(io, path, room)) |size| return room[0..size] else |failure| {
            if (failure != error.FileNotFound) return failure;
        }
        if (std.fs.path.isAbsolute(path)) return path;
        var here: [Dir.max_path_bytes]u8 = undefined;
        const size = try Dir.cwd().realPathFile(io, ".", &here);
        return std.fmt.bufPrint(room, "{s}/{s}", .{ here[0..size], path }) catch error.NameTooLong;
    }

    /// Opens a file, or goes to it if it is open. The name of a new one is of the folder where the
    /// program runs.
    pub fn open(files: *Files, path: []const u8) !void {
        var room: [Dir.max_path_bytes]u8 = undefined;
        const real = try whole(files.io, path, &room);
        for (files.list.items, 0..) |one, index| {
            if (!std.mem.eql(u8, one.path, real)) continue;
            files.at = index;
            return;
        }
        const stamp = files.stamp_of(real);
        const text = try file.read(files.io, files.gpa, real);
        defer files.gpa.free(text);
        try files.add(real, text);
        files.current().stamp = stamp;
        files.current().has_mark = files.current().model.document_info().has_mark != 0;
        files.current().is_replaced = !std.unicode.utf8ValidateSlice(text);
        const info = files.current().model.document_info();
        files.current().mixed_content = if (info.newline_mixed != 0) info.content else null;
        files.restore(files.current());
        files.help(files.current());
    }

    /// For people: from the folder of the project if the file is in it.
    pub fn name_of(files: *const Files, path: []const u8) []const u8 {
        const start = files.folder.len;
        const is_inside = std.mem.startsWith(u8, path, files.folder) and
            path.len > start + 1 and path[start] == '/';
        return if (is_inside) path[start + 1 ..] else path;
    }

    /// A file with a text that nobody read. It becomes the current one.
    pub fn add(files: *Files, path: []const u8, text: []const u8) !void {
        try files.list.ensureUnusedCapacity(files.gpa, 1);
        const one = try files.gpa.create(File);
        errdefer files.gpa.destroy(one);
        const real = try files.gpa.dupeSentinel(u8, path, 0);
        errdefer files.gpa.free(real);
        one.* = .{ .name = files.name_of(real), .path = real };
        errdefer one.model.close();
        one.model.languages = try files.languages.of_file(path, text);
        one.model.number = files.opened;
        one.model.copied = &files.copied;
        files.opened += 1;
        try one.model.open(path, text);
        if (files.has_guesses) try one.model.guess.create(&one.model);
        // Before any command: rows that are counted for another size would be the guess for this one.
        if (files.list.items.len > 0) one.model.resize_as(&files.current().model);
        one.saved_content = one.model.document_info().content;
        files.at = files.list.items.len;
        files.list.appendAssumeCapacity(one);
    }

    /// Without asking if it has changes. The window always has one file, so it never closes the
    /// last one.
    pub fn remove(files: *Files, index: usize) void {
        const one = files.list.orderedRemove(index);
        if (files.work.model == &one.model) files.work.cancel();
        if (files.at > index or files.at == files.list.items.len) files.at -|= 1;
        if (files.vim) |*vim| vim.forget(&one.model);
        files.release(one);
        one.model.close();
        files.gpa.free(one.path);
        files.gpa.destroy(one);
    }

    pub fn step(files: *Files, is_next: bool) void {
        const count = files.list.items.len;
        files.at = (files.at + if (is_next) 1 else count - 1) % count;
    }

    /// Suggests changes away from the cursor, or stops. If there is no memory for one file, for none.
    pub fn flip_guesses(files: *Files) !void {
        errdefer files.stop_guesses();
        if (files.has_guesses) return files.stop_guesses();
        for (files.list.items) |one| try one.model.guess.create(&one.model);
        files.has_guesses = true;
    }

    fn stop_guesses(files: *Files) void {
        for (files.list.items) |one| one.model.guess.destroy(&one.model);
        files.has_guesses = false;
    }

    // Vim -----------------------------------------------------------------------------------------

    /// The keys of Vim, or the usual ones again. The first line of the settings that is wrong.
    pub fn flip_vim(files: *Files) !?u32 {
        if (files.vim) |*vim| {
            for (files.list.items) |one| vim.forget(&one.model);
            vim.stop();
            files.vim = null;
            return null;
        }
        files.vim = try .start();
        return files.vim.?.read_settings(&files.current().model, files.vim_settings);
    }

    // Disk ----------------------------------------------------------------------------------------

    pub fn stamp_of(files: *const Files, path: []const u8) ?Stamp {
        const found = Dir.cwd().statFile(files.io, path, .{}) catch return null;
        return .{ .time = found.mtime.nanoseconds, .size = found.size };
    }

    /// One that cannot be seen for another reason may be there.
    fn is_missing(files: *const Files, path: []const u8) bool {
        _ = Dir.cwd().statFile(files.io, path, .{}) catch |failure| return switch (failure) {
            error.FileNotFound, error.NotDir => true,
            else => false,
        };
        return false;
    }

    /// Looks which files were there and are not any more. What closes one, or counts the ones that have
    /// changes, looks first.
    pub fn look_for_gone(files: *const Files) void {
        for (files.list.items) |one| {
            one.is_gone = one.stamp != null and files.is_missing(one.path);
            if (!one.is_gone) one.is_gone_told = false;
        }
    }

    /// `error.Changed` if somebody else wrote the file, and `error.NotUtf8` if what it had would be
    /// lost. A second one writes over it, if nothing is new since then.
    pub fn save(files: *Files) !void {
        const one = files.current();
        const now: Version = .{ .stamp = files.stamp_of(one.path) };
        // Of a file that is not there, nothing is lost.
        const is_there = !files.is_missing(one.path);
        if (is_there and !std.meta.eql(now.stamp, one.stamp) and !std.meta.eql(@as(?Version, now), one.asked)) {
            one.asked = now;
            return error.Changed;
        }
        var info = one.model.document_info();
        if (is_there and one.is_replaced and one.replaced_asked != info.content) {
            one.replaced_asked = info.content;
            return error.NotUtf8;
        }
        info.has_mark = @intFromBool(one.has_mark);
        file.write(files.io, one.path, c.blk_document_text(one.model.document), &info) catch |failure| {
            // What this window did to the file, if it did something, is of nobody else.
            const tried: Version = .{ .stamp = files.stamp_of(one.path) };
            if (!std.meta.eql(tried, now)) one.stamp = tried.stamp;
            return failure;
        };
        one.saved_content = info.content;
        one.stamp = files.stamp_of(one.path);
        one.told = null;
        one.asked = null;
        one.is_gone = false;
        one.is_gone_told = false;
        one.is_replaced = false;
        one.mixed_content = null;
        files.forget(one);
        one.model.help.saved();
    }

    /// Somebody already said that what the file has now is written over, so `save` asks nothing.
    pub fn allow_over(files: *const Files, one: *File) void {
        one.asked = .{ .stamp = files.stamp_of(one.path) };
        one.replaced_asked = one.model.document_info().content;
    }

    /// What was asked about any of them has no answer yet: saving it asks again.
    pub fn ask_again(files: *const Files) void {
        for (files.list.items) |one| {
            one.asked = null;
            one.replaced_asked = null;
        }
    }

    /// How many were written. The first one that cannot be is left as the current one.
    pub fn save_all(files: *Files) !u32 {
        const seen = files.at;
        var count: u32 = 0;
        files.look_for_gone();
        for (files.list.items, 0..) |one, index| {
            if (!one.is_changed()) continue;
            files.at = index;
            try files.save();
            count += 1;
        }
        files.at = seen;
        return count;
    }

    // What was not saved --------------------------------------------------------------------------

    /// Its name says nothing of the file, and is the same each time. Each window that keeps another
    /// text of the same file has another number.
    fn kept_path(files: *const Files, one: *const File, number: u8, room: *[Dir.max_path_bytes]u8) ?[]const u8 {
        const folder = files.kept orelse return null;
        var hash: [32]u8 = undefined;
        std.crypto.hash.sha2.Sha256.hash(one.path, &hash, .{});
        const name = hash[0..16];
        if (number == 0) return std.fmt.bufPrint(room, "{s}/{x}", .{ folder, name }) catch null;
        return std.fmt.bufPrint(room, "{s}/{x}-{d}", .{ folder, name, number }) catch null;
    }

    fn inode_of(files: *const Files, path: []const u8) ?Io.File.INode {
        const found = Dir.cwd().statFile(files.io, path, .{}) catch return null;
        return found.inode;
    }

    /// The path of the kept text of this window, if nobody replaced it.
    fn own_kept(files: *const Files, one: *const File, room: *[Dir.max_path_bytes]u8) ?[]const u8 {
        const own = one.kept orelse return null;
        const path = files.kept_path(one, own.number, room) orelse return null;
        return if (files.inode_of(path) == own.inode) path else null;
    }

    /// Whether there is a folder for what is not saved. It is made here the first time.
    pub fn can_keep(files: *const Files) bool {
        const folder = files.kept orelse return false;
        _ = Dir.cwd().createDirPathStatus(files.io, folder, kept_permissions) catch return false;
        Dir.cwd().access(files.io, folder, .{ .write = true, .execute = true }) catch return false;
        return true;
    }

    pub fn has_changes(files: *const Files) bool {
        for (files.list.items) |one| if (one.is_changed()) return true;
        return false;
    }

    /// For when the window closes: how many files have changes that will be there the next time.
    pub fn keep_unsaved(files: *Files) u32 {
        var count: u32 = 0;
        files.look_for_gone();
        for (files.list.items) |one| {
            if (!one.is_changed() or one.is_thrown) {
                files.forget(one);
                continue;
            }
            if (files.keep(one)) {
                files.release(one);
                count += 1;
            } else |failure| {
                std.debug.print("The changes of {s} are lost: {t}\n", .{ one.path, failure });
            }
        }
        return count;
    }

    /// From time to time, so that little is lost if the window does not end well: each text that has
    /// changes and that nobody writes now.
    pub fn keep_quiet(files: *Files) void {
        for (files.list.items) |one| {
            const content = one.model.document_info().content;
            defer one.looked_content = content;
            if (one.is_changed()) {
                const is_new = one.looked_content == content and one.kept_content != content;
                const size = c.blk_text_end(c.blk_document_text(one.model.document)).byte;
                if (!is_new or size > kept_bytes_max) continue;
                files.keep(one) catch continue;
                one.kept_content = content;
            } else if (one.kept_content != null) files.forget(one);
        }
    }

    /// Its kept text is of the next window that wants it, as when the program ends.
    pub fn release(files: *const Files, one: *File) void {
        if (one.guard) |guard| guard.close(files.io);
        one.guard = null;
    }

    fn keep(files: *Files, one: *File) !void {
        if (files.kept == null) return error.NoFolder;
        _ = try Dir.cwd().createDirPathStatus(files.io, files.kept.?, kept_permissions);
        var room: [Dir.max_path_bytes]u8 = undefined;
        var number: u8 = if (one.kept) |own| own.number else 0;
        // The ones of other windows stay.
        const path = files.own_kept(one, &room) orelse for (0..kept_max) |index| {
            number = @intCast(index);
            const free = files.kept_path(one, number, &room) orelse return error.NameTooLong;
            if (files.inode_of(free) == null) break free;
        } else return error.TooManyKept;
        var info = one.model.document_info();
        info.newline = c.BLK_NEWLINE_LF;
        info.has_mark = 0;
        try file.write(files.io, path, c.blk_document_text(one.model.document), &info);
        one.kept = .{ .number = number, .inode = files.inode_of(path) orelse return error.FileNotFound };
        // Which version of the file these are the changes of. Without it, saving asks the next time.
        const made = try Dir.cwd().openFile(files.io, path, .{ .mode = .read_write });
        files.release(one);
        one.guard = made;
        // A disk without locks only lets another window take it.
        _ = made.tryLock(files.io, .exclusive) catch {};
        const time = if (one.stamp) |of_file| of_file.time else 0;
        made.setTimestamps(files.io, .{ .modify_timestamp = .{ .new = .fromNanoseconds(time) } }) catch {};
    }

    /// Puts the first one that there is over what the file has, as one step of undo.
    fn restore(files: *Files, one: *File) void {
        var room: [Dir.max_path_bytes]u8 = undefined;
        for (0..kept_max) |index| {
            const number: u8 = @intCast(index);
            const path = files.kept_path(one, number, &room) orelse return;
            const held = Dir.cwd().openFile(files.io, path, .{ .mode = .read_write }) catch continue;
            var is_taken = false;
            defer if (!is_taken) held.close(files.io);
            // A window that is open keeps its changes there. A disk without locks cannot say it.
            if (!(held.tryLock(files.io, .exclusive) catch true)) continue;
            const found = held.stat(files.io) catch continue;
            // Its window wrote another one, or deleted it, before this one had it.
            if (files.inode_of(path) != found.inode) continue;
            const text = file.read(files.io, files.gpa, path) catch {
                one.restored = .refused;
                return;
            };
            defer files.gpa.free(text);
            if (!one.model.replace_text(text)) {
                one.restored = .refused;
                return;
            }
            one.restored = .yes;
            one.restored_content = one.model.document_info().content;
            one.kept = .{ .number = number, .inode = found.inode };
            // While it is open no other window takes it, and the disk gives its number to no other file.
            one.guard = held;
            is_taken = true;
            // Its changes are of another version of the file, and saving has to say so.
            if (one.stamp) |of_file| if (of_file.time != found.mtime.nanoseconds) {
                one.stamp = null;
            };
            return;
        }
    }

    /// Its changes were saved, or thrown away.
    pub fn forget(files: *const Files, one: *File) void {
        var room: [Dir.max_path_bytes]u8 = undefined;
        defer files.release(one);
        one.kept_content = null;
        const path = files.own_kept(one, &room) orelse return;
        one.kept = null;
        Dir.cwd().deleteFile(files.io, path) catch |failure| switch (failure) {
            error.FileNotFound => {},
            else => std.debug.print("Cannot delete {s}: {t}\n", .{ path, failure }),
        };
    }

    pub const News = enum { nothing, read, conflict, gone };

    /// Whether somebody else wrote the current file, or deleted it. Without changes here it is read
    /// again, as one step of undo.
    pub fn look(files: *Files) News {
        const one = files.current();
        files.look_for_gone();
        if (one.is_gone) {
            defer one.is_gone_told = true;
            return if (one.is_gone_told) .nothing else .gone;
        }
        const stamp = files.stamp_of(one.path) orelse return .nothing;
        if (std.meta.eql(@as(?Stamp, stamp), one.stamp)) return .nothing;
        if (one.is_changed()) return files.tell(one, stamp);
        files.read_again() catch |failure| return if (failure == error.Refused) files.tell(one, stamp) else .nothing;
        return .read;
    }

    /// The current file as the disk has it, and not the changes, as one step of undo. `error.Refused` if
    /// the document does not take it. After an error nothing is another.
    pub fn read_again(files: *Files) !void {
        const one = files.current();
        const stamp = files.stamp_of(one.path);
        const bytes = try file.read(files.io, files.gpa, one.path);
        defer files.gpa.free(bytes);
        const has_mark = std.mem.startsWith(u8, bytes, "\u{FEFF}");
        const text = if (has_mark) bytes["\u{FEFF}".len..] else bytes;
        const is_good = std.unicode.utf8ValidateSlice(text);
        // As when a file is opened: what is not UTF-8 has a sign in its place.
        const signs = if (is_good) "" else try std.fmt.allocPrint(files.gpa, "{f}", .{std.unicode.fmtUtf8(text)});
        defer files.gpa.free(signs);
        if (!one.model.replace_file(if (is_good) text else signs)) return error.Refused;
        one.has_mark = has_mark;
        one.is_replaced = !is_good;
        one.replaced_asked = null;
        one.stamp = stamp;
        one.saved_content = one.model.document_info().content;
        // The document only knows how the lines of its first text ended.
        one.mixed_content = if (has_mixed_ends(text)) one.saved_content else null;
    }

    /// Each version of somebody else is told once.
    fn tell(_: *const Files, one: *File, stamp: Stamp) News {
        const now: Version = .{ .stamp = stamp };
        defer one.told = now;
        return if (std.meta.eql(@as(?Version, now), one.told)) .nothing else .conflict;
    }

    // Servers -------------------------------------------------------------------------------------

    /// Gives a file to its server, which starts with the first file of its language. Without one
    /// the editor does the rest.
    fn help(files: *Files, one: *File) void {
        if (!files.has_servers) return;
        var kind = project.server_of(one.path) orelse return;
        if (files.command) |command| kind.command = command;
        if (c.blk_text_end(c.blk_document_text(one.model.document)).byte > files.server_text_max) {
            return one.model.help.say("The file is too long for its language server", .{});
        }
        for (&files.servers, &files.ends) |*slot, *end| {
            if (slot.*) |server| {
                if (!std.mem.eql(u8, server.command, kind.command)) continue;
                return files.attach(server, one, kind.language);
            }
            const taken = end.*;
            const near = project.folder_with(files.io, one.path, kind.signs) orelse files.folder;
            var room: [Io.Dir.max_path_bytes]u8 = undefined;
            const folder = std.fmt.bufPrintSentinel(&room, "{s}", .{near}, 0) catch return;
            slot.* = Server.start(kind.command, folder, files.server_text_max, taken) orelse {
                one.model.help.say("No language server: {s}", .{kind.command});
                return;
            };
            // Its thread closes it.
            end.* = null;
            return files.attach(slot.*.?, one, kind.language);
        }
    }

    fn attach(_: *const Files, server: *Server, one: *File, language: []const u8) void {
        if (server.attach(&one.model, one.path, language)) return;
        const why = if (server.is_lost) "The language server ended, and helps no new file" else "The language server does not take this file";
        one.model.help.say("{s}", .{why});
    }

    /// Reads what every server says.
    pub fn listen(files: *Files) void {
        for (files.servers) |server| if (server) |some| {
            _ = some.listen(files);
        };
    }

    // Places --------------------------------------------------------------------------------------

    /// Before going far away: the place where the cursor is.
    pub fn leave_mark(files: *Files) void {
        const one = files.current();
        const step_now: Step = .{
            .path = files.names.allocator().dupeSentinel(u8, one.path, 0) catch return,
            .place = one.model.selected()[0].cursor,
        };
        if (files.trail.items.len == trail_max) _ = files.trail.orderedRemove(0);
        files.trail.append(files.gpa, step_now) catch {};
    }

    /// False if there is nowhere to go back.
    pub fn go_back(files: *Files) bool {
        while (files.trail.pop()) |mark| {
            files.open(mark.path) catch continue;
            files.go_to(mark.place);
            return true;
        }
        return false;
    }

    pub fn go_to(files: *Files, place: u64) void {
        const model = &files.current().model;
        const end = c.blk_text_end(c.blk_document_text(model.document)).byte;
        _ = model.run(c.BLK_DO_MOVE_TO, .{ .place = @min(place, end) });
    }

    pub fn go_to_position(files: *Files, line: u64, column: u64, encoding: u32) void {
        const model = &files.current().model;
        var place: u64 = 0;
        const position: c.blk_position = .{ .line = line, .column = column };
        const text = c.blk_document_text(model.document);
        _ = c.blk_text_position_find(text, position, encoding, &place);
        files.go_to(place);
    }

    /// Where a server says that a name is, in this file or in another one. An answer that comes when
    /// the person is in another place moves nobody.
    pub fn follow_elsewhere(files: *Files) !bool {
        for (files.list.items) |one| if (one != files.current()) {
            if (one.model.help.elsewhere) |late| one.model.help.free_place(late);
            one.model.help.elsewhere = null;
        };
        const asked = &files.current().model.help;
        const place = asked.elsewhere orelse return false;
        asked.elsewhere = null;
        defer asked.free_place(place);
        if (files.current().model.selected()[0].cursor != asked.asked_cursor) return false;
        var room: [Dir.max_path_bytes]u8 = undefined;
        const path = project.path_of(place.address, &room) orelse return error.NotAFile;
        files.leave_mark();
        try files.open(path);
        files.go_to_position(place.line, place.unit, place.encoding);
        return true;
    }
};

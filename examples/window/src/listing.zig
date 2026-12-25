//! The list of the files of a project. Git makes it, or a walk through the folder without git, and in
//! a big project that takes a while: a thread does it, and the box shows the list of before until then.
const std = @import("std");
const project = @import("project.zig");

/// It is used in two threads.
const gpa = std.heap.c_allocator;

pub const Listing = struct {
    /// Each path from the folder of the project, with a zero after it. The last good list.
    text: []u8 = &.{},
    failure: ?anyerror = null,
    /// Without it, as in most tests, the window waits for the list.
    has_thread: bool = false,
    thread: ?std.Thread = null,
    /// Of the thread until `is_done`, and of the window after it.
    made: anyerror![]u8 = &.{},
    is_done: std.atomic.Value(bool) = .init(false),

    /// Asks for a new one, if nobody is making it already. The listing stays where it is, and the
    /// folder is there until `deinit`.
    pub fn ask(listing: *Listing, io: std.Io, folder: []const u8) void {
        if (listing.thread != null) return;
        listing.is_done.store(false, .monotonic);
        if (listing.has_thread) {
            if (std.Thread.spawn(.{}, make, .{ listing, io, folder })) |thread| {
                listing.thread = thread;
                return;
            } else |_| {}
        }
        make(listing, io, folder);
        _ = listing.take();
    }

    fn make(listing: *Listing, io: std.Io, folder: []const u8) void {
        listing.made = project.list(io, gpa, folder);
        listing.is_done.store(true, .release);
    }

    /// Whether another one came since the last time. The window looks from time to time, because its
    /// channels are for the language servers.
    pub fn take(listing: *Listing) bool {
        if (!listing.is_done.load(.acquire)) return false;
        listing.is_done.store(false, .monotonic);
        if (listing.thread) |thread| thread.join();
        listing.thread = null;
        if (listing.made) |text| {
            gpa.free(listing.text);
            listing.text = text;
            listing.failure = null;
        } else |failure| listing.failure = failure;
        listing.made = &.{};
        return true;
    }

    pub fn deinit(listing: *Listing) void {
        if (listing.thread) |thread| thread.join();
        listing.thread = null;
        if (listing.is_done.load(.acquire)) _ = listing.take();
        gpa.free(listing.text);
        listing.* = undefined;
    }
};

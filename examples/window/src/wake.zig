//! A thread that waits for a language server, because the window waits only for its own things. It
//! reads nothing: it sends an empty line through a channel, and the window reads what there is.
const std = @import("std");
const gpuzi = @import("gpuzi");
const c = @import("blinky");

pub const Wake = struct {
    thread: ?std.Thread = null,
    /// The window writes a byte here after it read everything, and closes it at the end.
    ask: std.c.fd_t = -1,
    asked: std.c.fd_t = -1,

    pub fn start(wake: *Wake, link: *const c.server, end: gpuzi.ChannelEnd) !void {
        var pipe: [2]std.c.fd_t = undefined;
        if (std.c.pipe(&pipe) != 0) return error.NoPipe;
        // Not for the servers that start later: while one of them has it, it is not closed.
        for (pipe) |one| _ = std.c.fcntl(one, std.c.F.SETFD, @as(c_int, std.c.FD_CLOEXEC));
        wake.asked = pipe[0];
        wake.ask = pipe[1];
        errdefer wake.stop();
        const files: Files = .{ .asked = pipe[0], .in = link.in, .out = link.out };
        wake.thread = try std.Thread.spawn(.{}, wait, .{ files, end });
        wake.again(link, false);
    }

    /// The next thing that the server says, or that it can read more, wakes the window. Somebody
    /// calls it after reading what there was, and after anything that is said to the server. With
    /// more to read it wakes at once: that is in the memory of the window, and not in the pipe.
    pub fn again(wake: *const Wake, link: *const c.server, has_more: bool) void {
        if (wake.thread == null or link.out < 0) return;
        const now: State = .{ .is_sending = c.server_is_sending(link), .has_more = has_more };
        _ = std.c.write(wake.ask, std.mem.asBytes(&now), 1);
    }

    /// The byte that goes to the thread.
    const State = packed struct(u8) { is_sending: bool, has_more: bool, reserved: u6 = 0 };

    /// Before the server ends, which closes its files.
    pub fn stop(wake: *Wake) void {
        if (wake.ask >= 0) _ = std.c.close(wake.ask);
        if (wake.thread) |thread| thread.join();
        if (wake.asked >= 0) _ = std.c.close(wake.asked);
        wake.* = .{};
    }

    const Files = struct { asked: std.c.fd_t, in: std.c.fd_t, out: std.c.fd_t };

    fn wait(files: Files, end: gpuzi.ChannelEnd) void {
        defer end.close();
        while (true) {
            var now: State = undefined;
            if (std.c.read(files.asked, std.mem.asBytes(&now), 1) != 1) return;
            var polled = [_]std.c.pollfd{
                .{ .fd = files.asked, .events = std.c.POLL.IN, .revents = 0 },
                .{ .fd = files.out, .events = std.c.POLL.IN, .revents = 0 },
                .{ .fd = if (now.is_sending) files.in else -1, .events = std.c.POLL.OUT, .revents = 0 },
            };
            if (std.c.poll(&polled, polled.len, if (now.has_more) 0 else -1) < 0) continue;
            if (polled[0].revents & std.c.POLL.HUP != 0) return;
            // Now something waits to be sent, or nothing does.
            if (polled[0].revents != 0) continue;
            if (!end.send("\n")) return;
        }
    }
};

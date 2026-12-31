//! What a server says of a proposal only when it is asked for that one, such as the line that imports
//! a name. It is asked for the one that is selected. If that one goes in before the answer, its other
//! edits come later, and until then the server keeps the text that the proposals are for.
const std = @import("std");
const c = @import("blinky");
const Help = @import("help.zig").Help;
const Model = @import("model.zig").Model;
const server_zig = @import("server.zig");
const sized = @import("model.zig").sized;
const gpa = std.heap.c_allocator;

/// Nothing else is asked about a text that waits, so it is not for long.
pub const late_ms = 1_000;

pub const Rest = struct {
    /// Each proposal as the server said it, or empty if there is no more to know of it.
    items: std.ArrayList(Item) = .empty,
    text: std.ArrayList(u8) = .empty,
    /// The text that they are for, until the list closes.
    snapshot: ?*c.blk_snapshot = null,
    /// The question about one of them, or zero, and which one it is.
    request: u32 = 0,
    proposal: u32 = 0,
    /// The server had no answer. It is asked again only if somebody wants that one.
    has_failed: bool = false,
    /// It is in the text already, and the page saw it then.
    is_late: bool = false,
    since_ms: ?u64 = null,

    const Item = struct { start: usize = 0, size: usize = 0 };

    pub fn destroy(rest: *Rest, help: *Help) void {
        rest.forget(help);
        rest.items.deinit(gpa);
        rest.text.deinit(gpa);
        rest.* = .{};
    }

    /// Nobody waits for it any more, and the server gets the text of now.
    pub fn cancel(rest: *Rest, help: *Help) void {
        help.cancel(rest.request);
        rest.request = 0;
    }

    pub fn forget(rest: *Rest, help: *Help) void {
        rest.cancel(help);
        if (rest.snapshot) |snapshot| c.blk_snapshot_release(snapshot);
        rest.snapshot = null;
        rest.items.clearRetainingCapacity();
        rest.text.clearRetainingCapacity();
    }

    /// The next proposal, whose value is `value` if the server has more to say of it.
    pub fn keep(rest: *Rest, lsp: ?*const c.blk_lsp, value: ?u32) !void {
        const start = rest.text.items.len;
        errdefer rest.text.shrinkRetainingCapacity(start);
        if (value) |one| {
            var size: u32 = 0;
            // Without room it only says how much it needs.
            _ = c.blk_lsp_value_json(lsp, one, null, 0, &size);
            const room = try rest.text.addManyAsSlice(gpa, size);
            if (c.blk_lsp_value_json(lsp, one, room.ptr, size, &size) != c.BLK_OK) {
                rest.text.shrinkRetainingCapacity(start);
            }
        }
        try rest.items.append(gpa, .{ .start = start, .size = rest.text.items.len - start });
    }

    /// Asks for what the list does not say of a proposal. Whether it is still to come.
    pub fn ask(rest: *Rest, help: *Help, proposal: u32) bool {
        if (proposal >= rest.items.items.len) return false;
        const item = rest.items.items[proposal];
        if (item.size == 0) return false;
        if (rest.request != 0 and rest.proposal == proposal) return true;
        const server = help.server orelse return false;
        rest.cancel(help);
        rest.proposal = proposal;
        rest.has_failed = false;
        const json = server_zig.piece_of(rest.text.items[item.start..][0..item.size]);
        const method = c.BLK_LSP_COMPLETION_ITEM_RESOLVE;
        const result = c.blk_lsp_ask(server.link.lsp, method, json, 0, &rest.request);
        server.again();
        return result == c.BLK_OK;
    }

    /// Asks for the one that is selected, so that it is all there when somebody accepts it.
    pub fn follow(rest: *Rest, help: *Help) void {
        if (rest.is_late) return;
        if (!help.is_open()) return rest.forget(help);
        const selected = help.completion_state().selected;
        var item: c.blk_completion_item = undefined;
        if (selected == c.BLK_COMPLETION_NONE) return;
        if (c.blk_completion_get(help.completion, selected, &item) != c.BLK_OK or item.source != 0) return;
        if (rest.has_failed and rest.proposal == item.id) return;
        _ = rest.ask(help, item.id);
    }

    /// The server says it only while it has the text of when it gave the proposals.
    pub fn hold(rest: *const Rest, help: *const Help) void {
        _ = c.blk_lsp_document_hold(help.server.?.link.lsp, help.document, rest.request);
    }

    pub fn hear(rest: *Rest, model: *Model, event: *const c.blk_lsp_event) !void {
        const help = &model.help;
        const is_answer = event.kind == c.BLK_LSP_ANSWERED;
        rest.request = 0;
        rest.has_failed = !is_answer;
        errdefer rest.end(model, "No memory for its other edits");
        if (is_answer) {
            var from = std.mem.zeroes(c.blk_lsp_answer);
            from.lsp = help.server.?.link.lsp;
            from.text = c.blk_snapshot_text(rest.snapshot);
            from.value = c.blk_lsp_value_of(from.lsp, event.value, "additionalTextEdits");
            try help.keep_extras(&from, rest.proposal);
            rest.items.items[rest.proposal].size = 0;
        }
        if (!rest.is_late) return;
        rest.end(model, if (is_answer) try rest.put(model) else "Its other edits did not come");
    }

    /// The other edits of the one that is in the text. What there is to say of them.
    fn put(rest: *const Rest, model: *Model) ![]const u8 {
        const help = &model.help;
        var edits = help.edits_of(rest.proposal) catch |failure| switch (failure) {
            error.Wrong => return "Its other edits are wrong",
            else => return failure,
        };
        defer edits.deinit(gpa);
        if (edits.items.len == 0) return "";
        for (0..2) |_| {
            var answer = sized(c.blk_completion_accepted);
            const count: u32 = @intCast(edits.items.len);
            const result = c.blk_completion_late_edits(help.completion, edits.items.ptr, count, &answer);
            if (result == c.BLK_OK) {
                model.find.follow(true);
                return "";
            }
            if (!model.make_room(answer.missing_bytes)) break;
        }
        return "Its other edits did not go in";
    }

    /// The server gets the text of now, and is asked again about it.
    fn end(rest: *Rest, model: *Model, why: []const u8) void {
        if (!rest.is_late) return;
        rest.is_late = false;
        rest.since_ms = null;
        rest.forget(&model.help);
        model.help.follow(model);
        if (why.len > 0) model.help.message = why;
    }

    /// Whether it was too long.
    pub fn give_up(rest: *Rest, model: *Model, now_ms: u64) bool {
        const since = rest.since_ms orelse return false;
        if (!rest.is_late or now_ms -| since < late_ms) return false;
        rest.end(model, "Its other edits did not come");
        return true;
    }
};

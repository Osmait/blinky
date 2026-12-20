//! What a project in Zig does with a document: memory of its own, an edit, and undo.
const std = @import("std");
const blinky = @import("blinky");

const Heap = struct {
    alive: u32 = 0,

    fn allocate(context: ?*anyopaque, size: u64, alignment: u64) callconv(.c) ?*anyopaque {
        const heap: *Heap = @ptrCast(@alignCast(context.?));
        std.debug.assert(alignment == 64);
        const memory = std.testing.allocator.alignedAlloc(u8, .@"64", size) catch return null;
        heap.alive += 1;
        return memory.ptr;
    }
    fn release(context: ?*anyopaque, memory: ?*anyopaque, size: u64, alignment: u64) callconv(.c) void {
        const heap: *Heap = @ptrCast(@alignCast(context.?));
        std.debug.assert(alignment == 64);
        const bytes: [*]align(64) u8 = @ptrCast(@alignCast(memory.?));
        std.testing.allocator.free(bytes[0..size]);
        heap.alive -= 1;
    }
};

fn check(result: blinky.blk_result) !void {
    if (result != blinky.BLK_OK) return error.Refused;
}

test "a document" {
    var heap: Heap = .{};
    const text = "hello";
    const options: blinky.blk_document_options = .{
        .size = @sizeOf(blinky.blk_document_options),
        .allocator = .{ .context = &heap, .allocate = Heap.allocate, .release = Heap.release },
        .text = text,
        .text_bytes = text.len,
        .text_bytes_max = 4096,
    };
    var document: ?*blinky.blk_document = null;
    try check(blinky.blk_document_create(&options, &document));
    const edit: blinky.blk_edit = .{ .start = 5, .end = 5, .text = " ñ", .text_bytes = 3 };
    const command: blinky.blk_command = .{
        .size = @sizeOf(blinky.blk_command),
        .edits = &edit,
        .count = 1,
    };
    try check(blinky.blk_document_edit(document, &command, null));
    const end = blinky.blk_text_end(blinky.blk_document_text(document));
    try std.testing.expectEqual(8, end.byte);
    try std.testing.expectEqual(7, end.unit);
    try check(blinky.blk_document_undo(document, null));
    try std.testing.expectEqual(5, blinky.blk_text_end(blinky.blk_document_text(document)).byte);
    try check(blinky.blk_document_destroy(document));
    try std.testing.expectEqual(0, heap.alive);
}

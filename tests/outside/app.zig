//! What a project in Zig does: a document with memory of its own, an edit, undo, and the colours of
//! a line.
const std = @import("std");
const blinky = @import("blinky");
const grammars = @import("blinky_grammars");
const lsp = @import("blinky_lsp");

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

test "colours" {
    var heap: Heap = .{};
    const allocator: blinky.blk_allocator = .{
        .context = &heap,
        .allocate = Heap.allocate,
        .release = Heap.release,
    };
    // Each translated header has its own name for the same struct.
    const zig: [*c]const blinky.blk_grammar = @ptrCast(grammars.blk_grammar_zig());
    var languages: ?*blinky.blk_languages = null;
    try check(blinky.blk_languages_create(&allocator, &zig, 1, &languages));
    var lexer: ?*blinky.blk_lexer = null;
    try check(blinky.blk_lexer_create(&allocator, languages, &lexer));
    var tokens: [16]blinky.blk_token = undefined;
    const text = "const a = 1;";
    var line: blinky.blk_line_colours = .{
        .size = @sizeOf(blinky.blk_line_colours),
        .text = text,
        .text_bytes = text.len,
        .tokens = &tokens,
        .tokens_max = tokens.len,
    };
    try check(blinky.blk_lexer_start(lexer, 0, &line.state));
    try check(blinky.blk_lexer_line(lexer, &line));
    var name: [*c]const u8 = null;
    var name_bytes: u64 = 0;
    try check(blinky.blk_lexer_type(lexer, tokens[0].type, &name, &name_bytes));
    try std.testing.expectEqualStrings("keyword.zig", name[0..name_bytes]);
    blinky.blk_lexer_destroy(lexer);
    blinky.blk_languages_destroy(languages);
    try std.testing.expectEqual(0, heap.alive);
}

test "a language server" {
    var heap: Heap = .{};
    const options: lsp.blk_lsp_options = .{
        .size = @sizeOf(lsp.blk_lsp_options),
        .allocator = .{ .context = &heap, .allocate = Heap.allocate, .release = Heap.release },
    };
    var client: ?*lsp.blk_lsp = null;
    try std.testing.expectEqual(lsp.BLK_OK, lsp.blk_lsp_create(&options, &client));
    const start: lsp.blk_lsp_start = .{ .size = @sizeOf(lsp.blk_lsp_start) };
    try std.testing.expectEqual(lsp.BLK_OK, lsp.blk_lsp_start_server(client, &start));
    var bytes: u32 = 0;
    const pending = lsp.blk_lsp_pending(client, &bytes);
    try std.testing.expectStringStartsWith(pending[0..bytes], "Content-Length: ");
    lsp.blk_lsp_destroy(client);
    try std.testing.expectEqual(0, heap.alive);
}

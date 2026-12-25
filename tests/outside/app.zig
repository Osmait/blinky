//! What a project in Zig does: a document with memory of its own, an edit, undo, and the colours of
//! a line.
const std = @import("std");
const blinky = @import("blinky");
const grammars = @import("blinky_grammars");
const lsp = @import("blinky_lsp");
const people = @import("blinky_together");
const vim_keys = @import("blinky_vim");
const all = @import("blinky_all");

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

test "several people in one document" {
    var heap: Heap = .{};
    const allocator: people.blk_allocator = .{ .context = &heap, .allocate = Heap.allocate, .release = Heap.release };
    const document_options: people.blk_document_options = .{
        .size = @sizeOf(people.blk_document_options),
        .allocator = allocator,
        .text_bytes_max = 4096,
    };
    var document: ?*people.blk_document = null;
    try std.testing.expectEqual(people.BLK_OK, people.blk_document_create(&document_options, &document));
    const options: people.blk_together_options = .{
        .size = @sizeOf(people.blk_together_options),
        .flags = people.BLK_TOGETHER_STARTS,
        .allocator = allocator,
        .document = document,
        .person = 1,
    };
    var one: ?*people.blk_together = null;
    try std.testing.expectEqual(people.BLK_OK, people.blk_together_create(&options, &one));
    try std.testing.expectEqual(people.BLK_OK, people.blk_together_destroy(one));
    try std.testing.expectEqual(people.BLK_OK, people.blk_document_destroy(document));
    try std.testing.expectEqual(0, heap.alive);
}

test "the keys of Vim" {
    var heap: Heap = .{};
    const options: vim_keys.blk_vim_options = .{
        .size = @sizeOf(vim_keys.blk_vim_options),
        .allocator = .{ .context = &heap, .allocate = Heap.allocate, .release = Heap.release },
    };
    var vim: ?*vim_keys.blk_vim = null;
    try std.testing.expectEqual(vim_keys.BLK_OK, vim_keys.blk_vim_create(&options, &vim));
    vim_keys.blk_vim_destroy(vim);
    try std.testing.expectEqual(0, heap.alive);
}

// What takes an object of another module takes it as it is: here all of them are of one header.
test "all of it together" {
    var heap: Heap = .{};
    const allocator: all.blk_allocator = .{
        .context = &heap,
        .allocate = Heap.allocate,
        .release = Heap.release,
    };
    const text = "one two";
    const options: all.blk_document_options = .{
        .size = @sizeOf(all.blk_document_options),
        .allocator = allocator,
        .text = text,
        .text_bytes = text.len,
        .text_bytes_max = 1048576,
    };
    var document: ?*all.blk_document = null;
    try std.testing.expectEqual(all.BLK_OK, all.blk_document_create(&options, &document));
    const grammar = all.blk_grammar_zig();
    var languages: ?*all.blk_languages = null;
    try std.testing.expectEqual(all.BLK_OK, all.blk_languages_create(&allocator, &grammar, 1, &languages));
    const editor_options: all.blk_editor_options = .{
        .size = @sizeOf(all.blk_editor_options),
        .allocator = allocator,
        .document = document,
    };
    var editor: ?*all.blk_editor = null;
    try std.testing.expectEqual(all.BLK_OK, all.blk_editor_create(&editor_options, &editor));
    var settings: all.blk_view_settings = .{ .size = @sizeOf(all.blk_view_settings) };
    try std.testing.expectEqual(all.BLK_OK, all.blk_view_settings_usual(&settings));
    settings.width = 60;
    settings.height = 10;
    settings.row_height = 1;
    settings.narrow = 1;
    settings.wide = 2;
    settings.control = 1;
    const view_options: all.blk_view_options = .{
        .size = @sizeOf(all.blk_view_options),
        .allocator = allocator,
        .editor = editor,
        .settings = &settings,
    };
    var view: ?*all.blk_view = null;
    try std.testing.expectEqual(all.BLK_OK, all.blk_view_create(&view_options, &view));

    const vim_options: all.blk_vim_options = .{ .size = @sizeOf(all.blk_vim_options), .allocator = allocator };
    var vim: ?*all.blk_vim = null;
    try std.testing.expectEqual(all.BLK_OK, all.blk_vim_create(&vim_options, &vim));
    var window: u32 = 0;
    try std.testing.expectEqual(all.BLK_OK, all.blk_vim_window_open(vim, document, editor, view, &window));
    try std.testing.expectEqual(all.BLK_OK, all.blk_vim_key(vim, window, 'x', 0, null));
    try std.testing.expectEqual(6, all.blk_text_end(all.blk_document_text(document)).byte);

    const client_options: all.blk_lsp_options = .{ .size = @sizeOf(all.blk_lsp_options), .allocator = allocator };
    var client: ?*all.blk_lsp = null;
    try std.testing.expectEqual(all.BLK_OK, all.blk_lsp_create(&client_options, &client));
    const address: all.blk_piece = .{ .text = "file:///a.zig", .text_bytes = 13 };
    const language: all.blk_piece = .{ .text = "zig", .text_bytes = 3 };
    var number: u32 = 0;
    try std.testing.expectEqual(all.BLK_OK, all.blk_lsp_document_open(client, document, address, language, &number));
    all.blk_lsp_destroy(client);

    try std.testing.expectEqual(all.BLK_OK, all.blk_vim_window_close(vim, window));
    all.blk_vim_destroy(vim);
    all.blk_view_destroy(view);
    all.blk_editor_destroy(editor);
    all.blk_languages_destroy(languages);
    try std.testing.expectEqual(all.BLK_OK, all.blk_document_destroy(document));
    try std.testing.expectEqual(0, heap.alive);
}

//! A file with its editor, its colours and its view. All that the window asks of Blinky is here.
const std = @import("std");
const c = @import("blinky");
const grammars = @import("blinky_grammars");

/// Units of the view in a pixel.
pub const units_per_pixel = 1_024;
pub const row_height = 22;
const cursors_max = 1_000;
const tab_size = 4;
/// Each one looks at some KiB of the text.
const steps_in_frame = 32;
/// What a key waits for, at most, when a command needs colours that are not there yet.
const colour_lines_waited = 100_000;

fn allocate(_: ?*anyopaque, size: u64, _: u64) callconv(.c) ?*anyopaque {
    const memory = std.heap.c_allocator.alignedAlloc(u8, .@"64", size) catch return null;
    return memory.ptr;
}

fn release(_: ?*anyopaque, memory: ?*anyopaque, size: u64, _: u64) callconv(.c) void {
    const bytes: [*]align(64) u8 = @ptrCast(@alignCast(memory orelse return));
    std.heap.c_allocator.free(bytes[0..size]);
}

const allocator: c.blk_allocator = .{ .context = null, .allocate = allocate, .release = release };

fn check(result: c.blk_result) !void {
    if (result != c.BLK_OK) return error.Refused;
}

fn sized(comptime T: type) T {
    var value = std.mem.zeroes(T);
    value.size = @sizeOf(T);
    return value;
}

pub const Model = struct {
    document: ?*c.blk_document = null,
    editor: ?*c.blk_editor = null,
    languages: ?*c.blk_languages = null,
    colours: ?*c.blk_document_colours = null,
    view: ?*c.blk_view = null,
    settings: c.blk_view_settings = undefined,
    /// How wide a letter of the font is, in pixels. Zero until it is measured.
    letter: f32 = 0,
    selections: [cursors_max]c.blk_selection = undefined,

    /// It has to be closed also if this fails.
    pub fn open(model: *Model, path: []const u8, text: []const u8) !void {
        var document = sized(c.blk_document_options);
        document.flags = c.BLK_DOCUMENT_REPLACES_INVALID;
        document.allocator = allocator;
        document.text = text.ptr;
        document.text_bytes = text.len;
        document.text_bytes_max = text.len + (1 << 20);
        document.edits_max = 2 * cursors_max + 64;
        document.anchors_max = 4 * cursors_max + 64;
        try check(c.blk_document_create(&document, &model.document));
        var editor = sized(c.blk_editor_options);
        editor.cursors_max = cursors_max;
        editor.allocator = allocator;
        editor.document = model.document;
        editor.settings.size = @sizeOf(c.blk_editor_settings);
        editor.settings.tab_size = tab_size;
        try check(c.blk_editor_create(&editor, &model.editor));
        c.blk_editor_focus_set(model.editor, 1);
        try model.open_language(path, text);
        var view = sized(c.blk_view_options);
        view.allocator = allocator;
        view.editor = model.editor;
        c.blk_view_settings_usual(&view.settings);
        view.settings.flags |= c.BLK_VIEW_MEASURES_LETTERS;
        view.settings.width = 1;
        view.settings.height = row_height;
        view.settings.row_height = row_height;
        view.settings.units = units_per_pixel;
        view.settings.narrow = 9 * units_per_pixel;
        view.settings.wide = 2 * view.settings.narrow;
        view.settings.control = view.settings.narrow;
        view.settings.wrap = c.BLK_WRAP_ON;
        model.settings = view.settings;
        try check(c.blk_view_create(&view, &model.view));
    }

    fn open_language(model: *Model, path: []const u8, text: []const u8) !void {
        var all: [256]?*const c.blk_grammar = undefined;
        const count = grammars.blk_grammars_all(@ptrCast(&all), all.len);
        try check(c.blk_languages_create(&allocator, &all, count, &model.languages));
        var lexer: ?*c.blk_lexer = null;
        try check(c.blk_lexer_create(&allocator, model.languages, &lexer));
        defer c.blk_lexer_destroy(lexer);
        const first_end = std.mem.findScalar(u8, text, '\n') orelse text.len;
        var language: u32 = c.BLK_LANGUAGE_UNKNOWN;
        const found = c.blk_lexer_language_of_file(
            lexer,
            path.ptr,
            path.len,
            text.ptr,
            first_end,
            &language,
        );
        if (found != c.BLK_OK) return;
        try check(c.blk_editor_language_set(model.editor, model.languages, language));
        var colours = sized(c.blk_document_colours_options);
        colours.language = language;
        colours.allocator = allocator;
        colours.languages = model.languages;
        colours.document = model.document;
        try check(c.blk_document_colours_create(&colours, &model.colours));
        try check(c.blk_editor_colours_set(model.editor, model.colours));
    }

    pub fn close(model: *Model) void {
        if (model.view) |view| c.blk_view_destroy(view);
        if (model.editor) |editor| c.blk_editor_destroy(editor);
        if (model.colours) |colours| c.blk_document_colours_destroy(colours);
        if (model.document) |document| std.debug.assert(c.blk_document_destroy(document) == c.BLK_OK);
        if (model.languages) |languages| c.blk_languages_destroy(languages);
        model.* = .{};
    }

    // Commands ------------------------------------------------------------------------------------

    pub const How = struct {
        flags: u32 = 0,
        way: u32 = 0,
        text: []const u8 = "",
        place: u64 = 0,
        aside: u32 = 0,
    };

    /// Runs a command, with the widths and the colours that it needs. False if nothing changed.
    pub fn run(model: *Model, kind: u32, how: How) bool {
        var command = sized(c.blk_editor_command);
        command.kind = kind;
        command.flags = how.flags;
        command.way = how.way;
        command.text = how.text.ptr;
        command.text_bytes = how.text.len;
        command.place = how.place;
        command.aside = how.aside;
        var answer = sized(c.blk_editor_answer);
        var result = model.run_once(&command, &answer);
        if (result == c.BLK_NEEDS_TOKENS) {
            if (answer.is_open == 1) {
                command = sized(c.blk_editor_command);
                command.kind = c.BLK_DO_SEQUENCE_CONTINUE;
            }
            if (c.blk_document_colours_run(model.colours, colour_lines_waited) != 0) {
                result = model.run_once(&command, &answer);
            }
            if (result == c.BLK_NEEDS_TOKENS) {
                command.flags |= c.BLK_HOW_WITHOUT_TOKENS;
                result = model.run_once(&command, &answer);
            }
        }
        if (result == c.BLK_LIMIT_REACHED and answer.missing_bytes > 0) {
            if (c.blk_document_reserve(model.document, answer.missing_bytes * 2) != c.BLK_OK) return false;
            result = model.run_once(&command, &answer);
        }
        return result == c.BLK_OK;
    }

    fn run_once(model: *Model, command: *const c.blk_editor_command, answer: *c.blk_editor_answer) c.blk_result {
        while (true) {
            answer.* = sized(c.blk_editor_answer);
            const result = c.blk_editor_do(model.editor, command, answer);
            if (result != c.BLK_NEEDS_WIDTHS) return result;
            model.give_widths();
        }
    }

    pub fn selected(model: *Model) []const c.blk_selection {
        const count = c.blk_editor_selections(model.editor, &model.selections, cursors_max);
        return model.selections[0..@min(count, cursors_max)];
    }

    /// The text of a selection, or as much of it as there is room for.
    pub fn copy(model: *Model, room: []u8) []const u8 {
        const main = model.selected()[0];
        const end = @max(main.anchor, main.cursor);
        var at = @min(main.anchor, main.cursor);
        var count: usize = 0;
        while (at < end) {
            var bytes: [*c]const u8 = null;
            var size: u64 = 0;
            const text = c.blk_document_text(model.document);
            if (c.blk_text_chunk(text, at, &bytes, &size) != c.BLK_OK or size == 0) break;
            const taken = @min(size, end - at, room.len - count);
            if (taken == 0) break;
            @memcpy(room[count..][0..taken], bytes[0..taken]);
            count += taken;
            at += taken;
        }
        return room[0..count];
    }

    // The view ------------------------------------------------------------------------------------

    /// The size of the text on the screen, and the width of a letter of the font, in pixels.
    pub fn resize(model: *Model, width: u32, rows: u32, letter: f32) void {
        var wanted = model.settings;
        wanted.width = @max(width, 1);
        wanted.height = @max(rows, 1) * row_height;
        wanted.narrow = @intFromFloat(@round(letter * units_per_pixel));
        wanted.wide = 2 * wanted.narrow;
        wanted.control = wanted.narrow;
        if (std.meta.eql(wanted, model.settings)) return;
        if (wanted.narrow != model.settings.narrow) c.blk_view_widths_clear(model.view);
        model.settings = wanted;
        std.debug.assert(c.blk_view_settings_set(model.view, &wanted) == c.BLK_OK);
    }

    pub fn rows_count(model: *Model) u32 {
        var info = sized(c.blk_view_info);
        while (c.blk_view_info_get(model.view, &info) == c.BLK_NEEDS_WIDTHS) model.give_widths();
        return info.rows_count;
    }

    /// Counts some of the rows that are still a guess. True if none is left.
    pub fn count_rows(model: *Model) bool {
        for (0..steps_in_frame) |_| {
            if (c.blk_view_step(model.view) == 1) return true;
            var letter: c.blk_letter_width = undefined;
            if (c.blk_view_widths_missing(model.view, &letter, 1) > 0) model.give_widths();
        }
        return false;
    }

    /// What is painted from a row on. It is there until the next one.
    pub fn frame(model: *Model, first: u32) ?c.blk_frame {
        const top = @as(u64, first) * row_height;
        while (c.blk_view_scroll_set(model.view, top, 0) == c.BLK_NEEDS_WIDTHS) model.give_widths();
        var made = sized(c.blk_frame);
        while (true) {
            const result = c.blk_view_frame(model.view, &made);
            if (result == c.BLK_OK) return made;
            if (result != c.BLK_NEEDS_WIDTHS) return null;
            model.give_widths();
        }
    }

    /// The row where the main cursor is.
    pub fn cursor_row(model: *Model) u32 {
        const main = model.selected()[0];
        var box = sized(c.blk_view_box);
        while (c.blk_view_box_get(model.view, main.cursor, 0, &box) == c.BLK_NEEDS_WIDTHS) {
            model.give_widths();
        }
        return box.row;
    }

    /// The place under a pixel, counted from the start of the whole text.
    pub fn hit(model: *Model, x: f32, y: f64) c.blk_view_hit {
        var info = sized(c.blk_view_info);
        while (c.blk_view_info_get(model.view, &info) == c.BLK_NEEDS_WIDTHS) model.give_widths();
        const top = @as(f64, @floatFromInt(info.scroll_top));
        const left: i32 = @intFromFloat(@max(x, 0));
        var found = sized(c.blk_view_hit);
        while (c.blk_view_hit_get(model.view, left, @intFromFloat(y - top), &found) ==
            c.BLK_NEEDS_WIDTHS) model.give_widths();
        return found;
    }

    pub fn type_name(model: *const Model, token: u32) []const u8 {
        if (token == c.BLK_PIECE_NO_TYPE or model.colours == null) return "";
        var name: [*c]const u8 = null;
        var bytes: u64 = 0;
        const result = c.blk_document_colours_type(model.colours, token, &name, &bytes);
        return if (result == c.BLK_OK) name[0..bytes] else "";
    }

    fn give_widths(model: *Model) void {
        var letters: [64]c.blk_letter_width = undefined;
        const count = @min(c.blk_view_widths_missing(model.view, &letters, letters.len), letters.len);
        // There was no room for more.
        if (count == 0) c.blk_view_widths_clear(model.view);
        for (letters[0..count]) |*letter| {
            letter.width = cells_of(letter.text[0..letter.text_bytes]) * model.settings.narrow;
        }
        std.debug.assert(c.blk_view_widths_set(model.view, &letters, count) == c.BLK_OK);
    }
};

/// The columns that a letter takes. What is joined to it has none of its own.
pub fn cells_of(letter: []const u8) u32 {
    if (letter.len == 0) return 0;
    const size = std.unicode.utf8ByteSequenceLength(letter[0]) catch return 1;
    if (size > letter.len) return 1;
    const point = std.unicode.utf8Decode(letter[0..size]) catch return 1;
    if (is_mark(point)) return 0;
    return if (is_wide(point)) 2 else 1;
}

/// It goes over the letter before it.
pub fn is_mark(point: u21) bool {
    return switch (point) {
        0x300...0x36F, 0x200B...0x200F, 0x20D0...0x20FF, 0xFE00...0xFE0F, 0x1F3FB...0x1F3FF => true,
        else => false,
    };
}

fn is_wide(point: u21) bool {
    return switch (point) {
        0x1100...0x115F, 0x2E80...0xA4CF, 0xAC00...0xD7A3, 0xF900...0xFAFF => true,
        0xFE30...0xFE6F, 0xFF00...0xFF60, 0xFFE0...0xFFE6 => true,
        0x1F1E6...0x1F1FF, 0x1F300...0x1FAFF, 0x20000...0x3FFFD => true,
        else => false,
    };
}

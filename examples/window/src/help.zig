//! What a language server knows of the file: the proposals, the problems, where a name is defined
//! and what it is. `terminal_server.c` has its process, and `blinky_lsp` what is said to it.
const std = @import("std");
const c = @import("blinky");
const model_zig = @import("model.zig");
const Model = model_zig.Model;
const check = model_zig.check;
const sized = model_zig.sized;
const gpa = std.heap.c_allocator;

pub const look_error = 4;
pub const look_warning = 5;

const problems_max = 1_000;
const proposals_max = 4_000;
const extras_max = 4_096;
const colour_lines_waited = 20_000;

const Asked = enum(u64) { proposals = 1, definition, words };

pub const Problem = struct { mark: c.blk_mark, severity: u32, message: []const u8 };

/// Another edit of a proposal, such as the line that imports a name.
const Extra = struct { proposal: u32, range: c.blk_unit_range, start: usize, size: usize };

/// Where a name is defined, in another file.
pub const Place = struct { address: []const u8, line: u32, unit: u32 };

fn piece_of(text: []const u8) c.blk_piece {
    return .{ .text = text.ptr, .text_bytes = text.len };
}

fn text_of(piece: c.blk_piece) []const u8 {
    return if (piece.text_bytes == 0) "" else piece.text[0..piece.text_bytes];
}

pub const Help = struct {
    link: c.server = undefined,
    /// Its number for the server, or zero without one.
    document: u32 = 0,
    /// The last version that the server was told of.
    version: u64 = 0,
    picks: ?*c.blk_picks = null,
    completion: ?*c.blk_completion = null,
    marks: ?*c.blk_decorations = null,
    /// The last question of the core that was asked to the server, and its number there.
    asked: u32 = 0,
    request: u32 = 0,
    /// The text that the proposals are about.
    snapshot: ?*c.blk_snapshot = null,
    question: u32 = 0,
    problems: std.ArrayList(Problem) = .empty,
    extras: std.ArrayList(Extra) = .empty,
    extras_text: std.ArrayList(u8) = .empty,
    /// What the name under the mouse is, as Markdown, and where that name is.
    words: std.ArrayList(u8) = .empty,
    words_place: u64 = 0,
    /// The definition is in another file. The page takes it.
    elsewhere: ?Place = null,
    message: []const u8 = "",
    proposals: std.ArrayList(c.blk_proposal) = .empty,

    pub fn create(help: *Help, model: *Model) !void {
        help.link = std.mem.zeroes(c.server);
        help.link.in = -1;
        help.link.out = -1;
        var picks = sized(c.blk_picks_options);
        picks.allocator = model_zig.allocator;
        try check(c.blk_picks_create(&picks, &help.picks));
        var options = sized(c.blk_completion_options);
        options.allocator = model_zig.allocator;
        options.editor = model.editor;
        options.picks = help.picks;
        options.settings.size = @sizeOf(c.blk_completion_settings);
        try check(c.blk_completion_settings_usual(&options.settings));
        try check(c.blk_completion_create(&options, &help.completion));
        try check(c.blk_decorations_create(&model_zig.allocator, model.document, problems_max, &help.marks));
        try check(c.blk_view_decorations_set(model.view, help.marks));
    }

    /// Before the view and the editor.
    pub fn destroy(help: *Help, model: *Model) void {
        help.forget_proposals();
        if (help.document != 0) c.blk_lsp_document_close(help.link.lsp, help.document);
        c.server_end(&help.link);
        if (help.completion) |completion| c.blk_completion_destroy(completion);
        if (help.picks) |picks| c.blk_picks_destroy(picks);
        if (model.view) |view| _ = c.blk_view_decorations_set(view, null);
        if (help.marks) |marks| c.blk_decorations_destroy(marks);
        help.forget_problems();
        help.problems.deinit(gpa);
        help.extras.deinit(gpa);
        help.extras_text.deinit(gpa);
        help.words.deinit(gpa);
        help.proposals.deinit(gpa);
        if (help.elsewhere) |place| gpa.free(place.address);
        help.* = .{};
    }

    /// Starts a server for the document. Both paths are whole ones.
    pub fn start(help: *Help, model: *Model, command: [:0]const u8, folder: [:0]const u8, path: [:0]const u8, language: []const u8) bool {
        if (!c.server_start(&help.link, &model_zig.allocator, command, folder)) return false;
        var room: [3 * std.Io.Dir.max_path_bytes]u8 = undefined;
        if (!c.server_address(path, &room, room.len)) return false;
        const address = std.mem.sliceTo(&room, 0);
        help.version = model.document_info().version;
        const result = c.blk_lsp_document_open(
            help.link.lsp,
            model.document,
            piece_of(address),
            piece_of(language),
            &help.document,
        );
        return result == c.BLK_OK;
    }

    /// After each command, with none left out: the server gets what changed.
    pub fn follow(help: *Help, model: *Model) void {
        if (help.completion) |completion| c.blk_completion_follow(completion);
        help.words.clearRetainingCapacity();
        const version = model.document_info().version;
        if (help.document != 0 and version != help.version) {
            _ = c.blk_lsp_document_changed(help.link.lsp, help.document);
        }
        help.version = version;
        help.ask_proposals(model);
    }

    pub fn saved(help: *Help) void {
        if (help.document != 0) _ = c.blk_lsp_document_saved(help.link.lsp, help.document);
    }

    // Asking --------------------------------------------------------------------------------------

    fn ask(help: *Help, method: u32, place: u64, tag: Asked, json: []const u8) u32 {
        if (!help.link.is_ready or help.document == 0) return 0;
        if (c.blk_lsp_has(help.link.lsp, method) == 0) return 0;
        var question = sized(c.blk_lsp_question);
        question.method = method;
        question.document = help.document;
        question.start = place;
        question.end = place;
        question.json = piece_of(json);
        question.tag = @backingInt(tag);
        var request: u32 = 0;
        const result = c.blk_lsp_question_ask(help.link.lsp, &question, &request);
        return if (result == c.BLK_OK) request else 0;
    }

    fn ask_name(help: *Help, method: u32, place: u64, tag: Asked) bool {
        if (help.question != 0) _ = c.blk_lsp_cancel(help.link.lsp, help.question);
        help.question = help.ask(method, place, tag, "");
        return help.question != 0;
    }

    pub fn ask_definition(help: *Help, place: u64) bool {
        return help.ask_name(c.BLK_LSP_TEXT_DOCUMENT_DEFINITION, place, .definition);
    }

    pub fn ask_words(help: *Help, place: u64) bool {
        help.words.clearRetainingCapacity();
        help.words_place = place;
        return help.ask_name(c.BLK_LSP_TEXT_DOCUMENT_HOVER, place, .words);
    }

    /// Asks for what the core wants after anything that the editor did.
    pub fn ask_proposals(help: *Help, model: *Model) void {
        const state = help.completion_state();
        if (state.request == 0 or state.request == help.asked) return;
        if (help.request != 0) _ = c.blk_lsp_cancel(help.link.lsp, help.request);
        help.forget_proposals();
        help.asked = state.request;
        var room: [96]u8 = undefined;
        const json = context_of(&state, &room);
        var place: u64 = 0;
        const text = c.blk_document_text(model.document);
        const position: c.blk_position = .{ .line = state.line, .column = state.unit };
        _ = c.blk_text_position_find(text, position, c.BLK_ENCODING_UTF16, &place);
        help.request = help.ask(c.BLK_LSP_TEXT_DOCUMENT_COMPLETION, place, .proposals, json);
        if (help.request != 0) {
            if (c.blk_snapshot_take(model.document, &help.snapshot) == c.BLK_OK) return;
            _ = c.blk_lsp_cancel(help.link.lsp, help.request);
            help.request = 0;
        }
        help.give(&.{}, false);
    }

    /// Why the server is asked, as `CompletionContext`.
    fn context_of(state: *const c.blk_completion_state, room: []u8) []const u8 {
        if (state.cause == c.BLK_COMPLETION_LETTER and state.letter < 0x7F) {
            const letter: u8 = @intCast(state.letter);
            const escape = if (letter == '"' or letter == '\\') "\\" else "";
            return std.fmt.bufPrint(
                room,
                "\"context\":{{\"triggerKind\":2,\"triggerCharacter\":\"{s}{c}\"}}",
                .{ escape, letter },
            ) catch unreachable;
        }
        const kind: u32 = if (state.cause == c.BLK_COMPLETION_INCOMPLETE) 3 else 1;
        return std.fmt.bufPrint(room, "\"context\":{{\"triggerKind\":{d}}}", .{kind}) catch unreachable;
    }

    fn give(help: *Help, proposals: []const c.blk_proposal, is_cut: bool) void {
        const list: c.blk_completion_list = .{
            .is_incomplete = @intFromBool(is_cut),
            .proposals = proposals.ptr,
            .count = @intCast(proposals.len),
        };
        var answer = sized(c.blk_completion_answer);
        answer.request = help.asked;
        answer.lists = &list;
        answer.lists_count = 1;
        _ = c.blk_completion_answer_give(help.completion, &answer);
    }

    fn forget_proposals(help: *Help) void {
        if (help.snapshot) |snapshot| c.blk_snapshot_release(snapshot);
        help.snapshot = null;
        help.request = 0;
    }

    // Proposals -----------------------------------------------------------------------------------

    pub fn completion_state(help: *const Help) c.blk_completion_state {
        var found = sized(c.blk_completion_state);
        _ = c.blk_completion_state_get(help.completion, &found);
        return found;
    }

    pub fn is_open(help: *const Help) bool {
        const seen = help.completion_state().seen;
        return seen == c.BLK_COMPLETION_OPEN or seen == c.BLK_COMPLETION_FROZEN;
    }

    /// Some milliseconds after a letter. True if the colours that it needs are late.
    pub fn tick(help: *Help, model: *Model) bool {
        if (help.completion_state().is_quick == 0) return false;
        var line: u32 = 0;
        if (c.blk_completion_tick(help.completion, &line) == c.BLK_NEEDS_TOKENS) {
            const colours = model.colours orelse return false;
            return c.blk_document_colours_run(colours, colour_lines_waited) != 0 or help.tick_last(model);
        }
        help.ask_proposals(model);
        return false;
    }

    fn tick_last(help: *Help, model: *Model) bool {
        var line: u32 = 0;
        _ = c.blk_completion_tick(help.completion, &line);
        help.ask_proposals(model);
        return false;
    }

    pub fn invoke(help: *Help, model: *Model) void {
        _ = c.blk_completion_ask(help.completion, 0);
        help.ask_proposals(model);
    }

    /// Puts a proposal in the text. False if it was refused.
    pub fn accept(help: *Help, model: *Model, at: u32) bool {
        var item: c.blk_completion_item = undefined;
        if (c.blk_completion_get(help.completion, at, &item) != c.BLK_OK) return false;
        var edits: [64]c.blk_unit_edit = undefined;
        var count: u32 = 0;
        for (help.extras.items) |extra| {
            if (item.source != 0 or extra.proposal != item.id or count == edits.len) continue;
            const text = help.extras_text.items[extra.start..][0..extra.size];
            edits[count] = .{ .range = extra.range, .text = piece_of(text) };
            count += 1;
        }
        var values = sized(c.blk_snippet);
        values.flags = c.BLK_SNIPPET_WITHOUT_TOKENS;
        var wanted = sized(c.blk_completion_accept);
        wanted.at = at;
        wanted.edits = &edits;
        wanted.edits_count = count;
        for (0..4) |_| {
            var answer = sized(c.blk_completion_accepted);
            const result = c.blk_completion_accept_one(help.completion, &wanted, &answer);
            if (result == c.BLK_NEEDS_TOKENS) {
                const colours = model.colours;
                const is_ready = colours != null and
                    c.blk_document_colours_run(colours, colour_lines_waited) != 0;
                if (!is_ready) wanted.values = &values;
            } else if (result == c.BLK_LIMIT_REACHED and answer.missing_bytes > 0) {
                if (!model.reserve(answer.missing_bytes * 2)) return false;
            } else return result == c.BLK_OK;
        }
        return false;
    }

    /// Keeps the other edits of a proposal, because the answer is gone when it is accepted.
    fn keep_extras(help: *Help, from: *const c.blk_lsp_answer, proposal: u32) !void {
        var edits: [16]c.blk_edit = undefined;
        var count: u32 = 0;
        try check(c.blk_lsp_edits_get(from, &edits, edits.len, &count));
        for (edits[0..count]) |edit| {
            if (help.extras.items.len == extras_max) return;
            var first: c.blk_position = undefined;
            var last: c.blk_position = undefined;
            try check(c.blk_text_position_of(from.text, edit.start, c.BLK_ENCODING_UTF16, &first));
            try check(c.blk_text_position_of(from.text, edit.end, c.BLK_ENCODING_UTF16, &last));
            const begin = help.extras_text.items.len;
            if (edit.text_bytes > 0) {
                try help.extras_text.appendSlice(gpa, edit.text[0..edit.text_bytes]);
            }
            try help.extras.append(gpa, .{
                .proposal = proposal,
                .range = .{
                    .line = @intCast(first.line),
                    .start = @intCast(first.column),
                    .line_end = @intCast(last.line),
                    .end = @intCast(last.column),
                },
                .start = begin,
                .size = edit.text_bytes,
            });
        }
    }

    fn read_proposals(help: *Help, value: u32) !void {
        defer help.forget_proposals();
        errdefer help.give(&.{}, false);
        try help.proposals.ensureTotalCapacity(gpa, proposals_max);
        const room = help.proposals.allocatedSlice()[0..proposals_max];
        var from = std.mem.zeroes(c.blk_lsp_answer);
        from.lsp = help.link.lsp;
        from.text = c.blk_snapshot_text(help.snapshot);
        from.value = value;
        var count: u32 = 0;
        var is_cut: u32 = 0;
        _ = c.blk_lsp_proposals_get(&from, room.ptr, proposals_max, &count, &is_cut);
        const all = room[0..@min(count, proposals_max)];
        help.extras.clearRetainingCapacity();
        help.extras_text.clearRetainingCapacity();
        for (all, 0..) |*one, index| {
            if (one.flags & c.BLK_PROPOSAL_EDITS != 0) {
                from.value = c.blk_lsp_value_of(from.lsp, one.id, "additionalTextEdits");
                try help.keep_extras(&from, @intCast(index));
            }
            one.id = @intCast(index);
        }
        help.give(all, is_cut == 1);
    }

    // Problems ------------------------------------------------------------------------------------

    fn forget_problems(help: *Help) void {
        for (help.problems.items) |one| gpa.free(one.message);
        help.problems.clearRetainingCapacity();
    }

    fn read_problems(help: *Help, model: *Model, event: *const c.blk_lsp_event) !void {
        // Others will come.
        if (event.document != help.document or event.is_old == 1) return;
        var room: [problems_max]c.blk_problem = undefined;
        var from = std.mem.zeroes(c.blk_lsp_answer);
        from.lsp = help.link.lsp;
        from.text = c.blk_document_text(model.document);
        from.value = c.blk_lsp_value_of(from.lsp, event.value, "diagnostics");
        var count: u32 = 0;
        _ = c.blk_lsp_problems_get(&from, 0, &room, room.len, &count);
        c.blk_decorations_clear(help.marks, 0);
        help.forget_problems();
        for (room[0..@min(count, room.len)]) |found| {
            var one = found;
            // One without letters is the next letter, to see it.
            if (one.start == one.end) _ = c.blk_text_grapheme_after(from.text, one.start, &one.end);
            var options = sized(c.blk_decoration_options);
            options.marks = c.BLK_MARK_START_AFTER;
            options.start = one.start;
            options.end = one.end;
            options.decoration = .{
                .look = if (one.severity == 4) look_error else look_warning,
                .order = @intCast(one.severity),
                .paint = c.BLK_PAINT_TEXT,
                .flags = c.BLK_DECORATION_IS_PROBLEM,
            };
            var mark: c.blk_mark = undefined;
            try check(c.blk_decorations_add(help.marks, &options, &mark));
            var message = sized(c.blk_lsp_value);
            _ = c.blk_lsp_value_get(from.lsp, c.blk_lsp_value_of(from.lsp, one.id, "message"), &message);
            const text = try gpa.dupe(u8, text_of(message.text));
            errdefer gpa.free(text);
            try help.problems.append(gpa, .{ .mark = mark, .severity = one.severity, .message = text });
        }
    }

    /// The worst problem at a place.
    pub fn problem_at(help: *const Help, place: u64) ?*const Problem {
        var worst: ?*const Problem = null;
        for (help.problems.items) |*one| {
            var where = sized(c.blk_decoration_options);
            if (c.blk_decorations_get(help.marks, one.mark, &where) != c.BLK_OK) continue;
            if (where.start > place or where.end < place) continue;
            if (worst == null or one.severity > worst.?.severity) worst = one;
        }
        return worst;
    }

    /// Where the next problem starts, or the one before. After the last one comes the first.
    pub fn problem_from(help: *const Help, place: u64, is_next: bool) ?u64 {
        var closest: ?u64 = null;
        var farthest: ?u64 = null;
        for (help.problems.items) |*one| {
            var where = sized(c.blk_decoration_options);
            if (c.blk_decorations_get(help.marks, one.mark, &where) != c.BLK_OK) continue;
            const at = where.start;
            const is_ahead = if (is_next) at > place else at < place;
            const is_first = if (is_next) at < farthest orelse at + 1 else at > farthest orelse 0;
            if (is_first or farthest == null) farthest = at;
            if (!is_ahead) continue;
            const is_closer = if (closest) |old| (at < old) == is_next and at != old else true;
            if (is_closer) closest = at;
        }
        return closest orelse farthest;
    }

    // What the server says ------------------------------------------------------------------------

    /// Everything that it said up to now, without waiting. True if something is new.
    pub fn listen(help: *Help, model: *Model) bool {
        var event: c.blk_lsp_event = undefined;
        var is_new = false;
        while (c.server_next(&help.link, &event)) {
            // Without memory for an answer, it is as if nobody had asked.
            help.hear(model, &event) catch {};
            is_new = true;
        }
        if (is_new) help.ask_proposals(model);
        return is_new;
    }

    fn hear(help: *Help, model: *Model, event: *const c.blk_lsp_event) !void {
        const is_answer = event.kind == c.BLK_LSP_ANSWERED;
        switch (event.kind) {
            c.BLK_LSP_READY => try help.read_letters(event.value),
            c.BLK_LSP_LOST => {
                help.message = "The language server ended";
                help.document = 0;
            },
            c.BLK_LSP_TOLD => if (event.method == c.BLK_LSP_TEXT_DOCUMENT_PUBLISH_DIAGNOSTICS) {
                try help.read_problems(model, event);
            },
            else => {},
        }
        if ((!is_answer and event.kind != c.BLK_LSP_FAILED) or event.request == 0) return;
        if (event.request == help.request) {
            if (is_answer) return help.read_proposals(event.value);
            help.forget_proposals();
            help.give(&.{}, false);
        } else if (event.request == help.question) {
            help.question = 0;
            if (!is_answer or event.is_old == 1) return;
            if (event.tag == @backingInt(Asked.definition)) try help.read_definition(model, event.value);
            if (event.tag == @backingInt(Asked.words)) try help.read_words(event.value);
        }
    }

    /// The letters that open the proposals of this server.
    fn read_letters(help: *Help, value: u32) !void {
        const lsp = help.link.lsp;
        const offers = c.blk_lsp_value_of(lsp, value, "capabilities");
        const offer = c.blk_lsp_value_of(lsp, offers, "completionProvider");
        var list = sized(c.blk_lsp_value);
        var letters: std.ArrayList(u8) = .empty;
        defer letters.deinit(gpa);
        const where = c.blk_lsp_value_of(lsp, offer, "triggerCharacters");
        if (c.blk_lsp_value_get(lsp, where, &list) == c.BLK_OK) {
            var next = list.first;
            for (0..list.count) |_| {
                var letter = sized(c.blk_lsp_value);
                try check(c.blk_lsp_value_get(lsp, next, &letter));
                try letters.appendSlice(gpa, text_of(letter.text));
                next = letter.next;
            }
        }
        const piece = piece_of(letters.items);
        try check(c.blk_completion_sources_set(help.completion, &piece, 1));
    }

    fn read_definition(help: *Help, model: *Model, value: u32) !void {
        var from = std.mem.zeroes(c.blk_lsp_answer);
        from.lsp = help.link.lsp;
        from.value = value;
        var found: c.blk_reference = undefined;
        var count: u32 = 0;
        _ = c.blk_lsp_references_get(&from, &found, 1, &count);
        if (count == 0) {
            help.message = "Nothing defines it";
            return;
        }
        if (c.blk_lsp_document_find(from.lsp, found.file) != help.document) {
            const address = try gpa.dupe(u8, text_of(found.file));
            if (help.elsewhere) |old| gpa.free(old.address);
            help.elsewhere = .{ .address = address, .line = found.line, .unit = found.unit };
            return;
        }
        var place: u64 = 0;
        const position: c.blk_position = .{ .line = found.line, .column = found.unit };
        const text = c.blk_document_text(model.document);
        _ = c.blk_text_position_find(text, position, c.blk_lsp_encoding(from.lsp), &place);
        _ = model.run(c.BLK_DO_MOVE_TO, .{ .place = place });
    }

    fn read_words(help: *Help, value: u32) !void {
        var from = std.mem.zeroes(c.blk_lsp_answer);
        from.lsp = help.link.lsp;
        from.value = c.blk_lsp_value_of(from.lsp, value, "contents");
        const room = try help.words.addManyAsSlice(gpa, 16_384);
        var size: u32 = 0;
        var is_markdown: u32 = 0;
        _ = c.blk_lsp_words_get(&from, room.ptr, @intCast(room.len), &size, &is_markdown);
        help.words.shrinkRetainingCapacity(@min(size, room.len));
    }
};

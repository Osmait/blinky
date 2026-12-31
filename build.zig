//! For a project in Zig, as gpuzi. CMake is the build that everything is checked with; this one only
//! compiles the same files. An app adds the dependency and takes one module: `blinky`, which is
//! `include/blinky.h` read by Zig with the library inside, or `blinky_all`, which also has the
//! languages, the client of language servers, several people in one document, the keys of Vim and
//! what may still change. Not two of them: Zig gives the types of each header other names, so the
//! document of `blinky` is not the one that `blinky_vim` takes.
const std = @import("std");

// `cmake/check_zig.cmake` compares this list with the one of CMake.
const sources = [_][]const u8{
    "src/api/code_tokens.c",
    "src/api/colours.c",
    "src/api/convert.c",
    "src/api/decorations.c",
    "src/api/given.c",
    "src/api/pieces.c",
    "src/api/server_tokens.c",
    "src/api/signatures.c",
    "src/api/actions.c",
    "src/api/formatting.c",
    "src/api/next_edit.c",
    "src/api/next_edit_go.c",
    "src/api/next_edit_show.c",
    "src/api/hinting.c",
    "src/api/outline.c",
    "src/api/pairs.c",
    "src/api/pattern.c",
    "src/api/smaller.c",
    "src/api/suggestions.c",
    "src/api/document.c",
    "src/api/brackets.c",
    "src/api/completion.c",
    "src/api/document_colours.c",
    "src/api/growth.c",
    "src/api/editor.c",
    "src/api/finding.c",
    "src/api/layout.c",
    "src/api/text.c",
    "src/api/picks.c",
    "src/api/command_next.c",
    "src/api/version.c",
    "src/api/view.c",
    "src/api/view_brackets.c",
    "src/api/view_frame.c",
    "src/api/view_guides.c",
    "src/api/view_order.c",
    "src/api/folds.c",
    "src/api/indents.c",
    "src/api/view_items.c",
    "src/api/diff.c",
    "src/api/echoes.c",
    "src/api/headings.c",
    "src/api/growing.c",
    "src/api/scan.c",
    "src/api/sticky.c",
    "src/base/app_memory.c",
    "src/base/app_struct.c",
    "src/base/users.c",
    "src/base/arena.c",
    "src/base/assert.c",
    "src/base/bytes.c",
    "src/base/bidi.c",
    "src/base/direction.c",
    "src/base/fold.c",
    "src/base/letter_case.c",
    "src/base/grapheme.c",
    "src/base/divide.c",
    "src/base/pieces.c",
    "src/base/seen.c",
    "src/base/sort.c",
    "src/base/stretches.c",
    "src/base/tree.c",
    "src/base/tree_nodes.c",
    "src/base/utf8.c",
    "src/edit/brackets.c",
    "src/edit/brackets_kept.c",
    "src/edit/closing.c",
    "src/edit/colours.c",
    "src/edit/columns.c",
    "src/edit/compose.c",
    "src/edit/cursor.c",
    "src/edit/cursor_lines.c",
    "src/edit/counted.c",
    "src/edit/cursors.c",
    "src/edit/editor.c",
    "src/edit/edits.c",
    "src/edit/spots.c",
    "src/edit/tokens.c",
    "src/edit/executor.c",
    "src/edit/indentation.c",
    "src/edit/occurrences.c",
    "src/edit/indent.c",
    "src/edit/moves.c",
    "src/edit/pair_at.c",
    "src/edit/paste.c",
    "src/edit/path_name.c",
    "src/edit/reveals.c",
    "src/edit/shift.c",
    "src/edit/typing.c",
    "src/edit/undo.c",
    "src/edit/case_text.c",
    "src/edit/cases.c",
    "src/edit/snippet.c",
    "src/edit/snippet_change.c",
    "src/edit/snippet_insert.c",
    "src/edit/snippet_parse.c",
    "src/edit/snippet_session.c",
    "src/edit/snippet_variables.c",
    "src/edit/snippets.c",
    "src/edit/comments.c",
    "src/edit/cursor_undo.c",
    "src/edit/trim.c",
    "src/edit/drop.c",
    "src/edit/links.c",
    "src/edit/mark.c",
    "src/edit/next_value.c",
    "src/edit/value.c",
    "src/edit/lines.c",
    "src/edit/word_at.c",
    "src/edit/hint_place.c",
    "src/edit/words.c",
    "src/language/bracket_tree.c",
    "src/language/bracket_rest.c",
    "src/language/bracket_state.c",
    "src/language/bracket_walk.c",
    "src/language/bracket_lead.c",
    "src/language/bracket_pairs.c",
    "src/language/bracket_typing.c",
    "src/language/bracket_find.c",
    "src/language/bracket_guides.c",
    "src/language/bracket_match.c",
    "src/language/block_at.c",
    "src/features/completion.c",
    "src/features/completion_accept.c",
    "src/features/completion_list.c",
    "src/features/completion_model.c",
    "src/features/completion_near.c",
    "src/features/completion_order.c",
    "src/features/completion_picks.c",
    "src/features/completion_place.c",
    "src/features/completion_session.c",
    "src/features/completion_text.c",
    "src/features/completion_typed.c",
    "src/features/diff.c",
    "src/features/echoes.c",
    "src/features/far_boxes.c",
    "src/features/far_place.c",
    "src/features/find.c",
    "src/features/ghost_text.c",
    "src/features/headings.c",
    "src/features/outline.c",
    "src/features/actions.c",
    "src/features/formatting.c",
    "src/features/hint_labels.c",
    "src/features/edit_boxes.c",
    "src/features/edit_colours.c",
    "src/features/edit_life.c",
    "src/features/edit_lines.c",
    "src/features/edit_look.c",
    "src/features/edit_measure.c",
    "src/features/edit_piece.c",
    "src/features/next_edit.c",
    "src/features/rename_guess.c",
    "src/features/trigger_letters.c",
    "src/features/problems.c",
    "src/features/references.c",
    "src/features/letter_diff.c",
    "src/features/finding.c",
    "src/features/finding_seed.c",
    "src/features/matches.c",
    "src/features/query.c",
    "src/features/replace.c",
    "src/features/signatures.c",
    "src/features/smaller_edits.c",
    "src/features/suggestion_accept.c",
    "src/features/suggestions.c",
    "src/features/diff_align.c",
    "src/features/diff_join.c",
    "src/features/diff_lines.c",
    "src/features/diff_moves.c",
    "src/features/diff_refine.c",
    "src/features/diff_shift.c",
    "src/features/diff_side.c",
    "src/features/diff_slice.c",
    "src/features/diff_table.c",
    "src/features/diff_walk.c",
    "src/features/diff_words.c",
    "src/language/fold_commands.c",
    "src/language/fold_given.c",
    "src/language/fold_ranges.c",
    "src/language/fold_scan.c",
    "src/language/folds.c",
    "src/language/guides.c",
    "src/language/given_tokens.c",
    "src/language/grow.c",
    "src/language/grow_ranges.c",
    "src/language/addresses.c",
    "src/language/lookalikes.c",
    "src/language/server_tokens.c",
    "src/language/tint_forms.c",
    "src/language/tints.c",
    "src/language/tint_write.c",
    "src/language/indents.c",
    "src/view/folding.c",
    "src/features/fuzzy.c",
    "src/features/fuzzy_text.c",
    "src/view/escapes.c",
    "src/view/heights.c",
    "src/view/hints.c",
    "src/view/cursor_rows.c",
    "src/view/lanes.c",
    "src/view/bracket_looks.c",
    "src/view/layers.c",
    "src/view/line_rows.c",
    "src/view/line_walk.c",
    "src/view/long_lines.c",
    "src/view/projection.c",
    "src/view/scroll.c",
    "src/view/decorations.c",
    "src/view/row_order.c",
    "src/view/row_pieces.c",
    "src/view/row_marks.c",
    "src/view/row_text.c",
    "src/view/ruler.c",
    "src/view/frame.c",
    "src/view/row_guides.c",
    "src/view/reader_page.c",
    "src/view/near.c",
    "src/view/showing.c",
    "src/view/spans.c",
    "src/view/sticky.c",
    "src/view/vertical.c",
    "src/view/widths.c",
    "src/view/wrap_column.c",
    "src/view/wrapping.c",
    "src/rules/bracket_kinds.c",
    "src/rules/grammar.c",
    "src/rules/grammar_data.c",
    "src/rules/language.c",
    "src/rules/lexer.c",
    "src/rules/lexer_cut.c",
    "src/rules/lexer_line.c",
    "src/rules/lexer_text.c",
    "src/rules/names.c",
    "src/rules/pattern_build.c",
    "src/rules/pattern_hint.c",
    "src/rules/pattern_match.c",
    "src/rules/pattern_parse.c",
    "src/rules/pattern_set.c",
    "src/text/anchors.c",
    "src/text/append.c",
    "src/text/author.c",
    "src/text/blocks.c",
    "src/text/breaks.c",
    "src/text/guess.c",
    "src/text/document.c",
    "src/text/edit.c",
    "src/text/followers.c",
    "src/text/graphemes.c",
    "src/text/growers.c",
    "src/text/history.c",
    "src/text/letters.c",
    "src/text/marks.c",
    "src/text/positions.c",
    "src/text/reader.c",
    "src/text/recovery.c",
    "src/text/room.c",
    "src/text/saving.c",
    "src/text/search.c",
    "src/text/search_repeat.c",
    "src/text/snapshot.c",
    "src/text/source.c",
};

// The languages: the module `blinky_grammars`, for an app that wants them.
const grammars = [_][]const u8{
    "grammars/abap.c",
    "grammars/aes.c",
    "grammars/all.c",
    "grammars/apex.c",
    "grammars/azcli.c",
    "grammars/bat.c",
    "grammars/bicep.c",
    "grammars/c.c",
    "grammars/cameligo.c",
    "grammars/clojure.c",
    "grammars/cmake.c",
    "grammars/coffeescript.c",
    "grammars/cpp.c",
    "grammars/csharp.c",
    "grammars/csp.c",
    "grammars/css.c",
    "grammars/cypher.c",
    "grammars/dart.c",
    "grammars/dockerfile.c",
    "grammars/ecl.c",
    "grammars/elixir.c",
    "grammars/files.c",
    "grammars/flow9.c",
    "grammars/freemarker2.c",
    "grammars/freemarker2_tag_angle_interpolation_bracket.c",
    "grammars/freemarker2_tag_angle_interpolation_dollar.c",
    "grammars/freemarker2_tag_auto_interpolation_bracket.c",
    "grammars/freemarker2_tag_auto_interpolation_dollar.c",
    "grammars/freemarker2_tag_bracket_interpolation_bracket.c",
    "grammars/freemarker2_tag_bracket_interpolation_dollar.c",
    "grammars/fsharp.c",
    "grammars/go.c",
    "grammars/graphql.c",
    "grammars/handlebars.c",
    "grammars/hcl.c",
    "grammars/html.c",
    "grammars/ini.c",
    "grammars/java.c",
    "grammars/javascript.c",
    "grammars/json.c",
    "grammars/julia.c",
    "grammars/kotlin.c",
    "grammars/less.c",
    "grammars/lexon.c",
    "grammars/liquid.c",
    "grammars/lua.c",
    "grammars/m3.c",
    "grammars/makefile.c",
    "grammars/markdown.c",
    "grammars/mdx.c",
    "grammars/mips.c",
    "grammars/msdax.c",
    "grammars/mysql.c",
    "grammars/objective_c.c",
    "grammars/of_file.c",
    "grammars/pascal.c",
    "grammars/pascaligo.c",
    "grammars/perl.c",
    "grammars/pgsql.c",
    "grammars/php.c",
    "grammars/pla.c",
    "grammars/plaintext.c",
    "grammars/postiats.c",
    "grammars/powerquery.c",
    "grammars/powershell.c",
    "grammars/proto.c",
    "grammars/pug.c",
    "grammars/python.c",
    "grammars/qsharp.c",
    "grammars/r.c",
    "grammars/razor.c",
    "grammars/redis.c",
    "grammars/redshift.c",
    "grammars/restructuredtext.c",
    "grammars/ruby.c",
    "grammars/rust.c",
    "grammars/sb.c",
    "grammars/scala.c",
    "grammars/scheme.c",
    "grammars/scss.c",
    "grammars/shell.c",
    "grammars/sol.c",
    "grammars/sparql.c",
    "grammars/sql.c",
    "grammars/st.c",
    "grammars/swift.c",
    "grammars/systemverilog.c",
    "grammars/tcl.c",
    "grammars/toml.c",
    "grammars/twig.c",
    "grammars/typescript.c",
    "grammars/typespec.c",
    "grammars/vb.c",
    "grammars/verilog.c",
    "grammars/wgsl.c",
    "grammars/xml.c",
    "grammars/yaml.c",
    "grammars/zig.c",
};

// Files larger than memory: the module `blinky_large`.
const large = [_][]const u8{
    "modules/large/compare.c",
    "modules/large/copy.c",
    "modules/large/count.c",
    "modules/large/erase.c",
    "modules/large/file.c",
    "modules/large/find.c",
    "modules/large/find_module.c",
    "modules/large/follow.c",
    "modules/large/gone.c",
    "modules/large/history.c",
    "modules/large/module.c",
    "modules/large/open.c",
    "modules/large/pages.c",
    "modules/large/parts.c",
    "modules/large/places.c",
    "modules/large/source.c",
    "modules/large/store.c",
    "modules/large/undo.c",
    "modules/large/window.c",
};

// The client of language servers: the module `blinky_lsp`.
const lsp = [_][]const u8{
    "modules/lsp/answers.c",
    "modules/lsp/capabilities.c",
    "modules/lsp/client.c",
    "modules/lsp/documents.c",
    "modules/lsp/filter.c",
    "modules/lsp/frame.c",
    "modules/lsp/glance.c",
    "modules/lsp/glob.c",
    "modules/lsp/json.c","modules/lsp/method.c",
    "modules/lsp/module.c",
    "modules/lsp/notebooks.c",
    "modules/lsp/objects.c",
    "modules/lsp/offers.c",
    "modules/lsp/proposals.c",
    "modules/lsp/question.c",
    "modules/lsp/selector.c",
    "modules/lsp/sync.c","modules/lsp/write.c",
};

// Several people in one document: the module `blinky_together`.
const together = [_][]const u8{
    "modules/together/cursors.c",
    "modules/together/edits.c",
    "modules/together/inbox.c",
    "modules/together/join.c",
    "modules/together/letters.c",
    "modules/together/module.c",
    "modules/together/own.c",
    "modules/together/people.c",
    "modules/together/runs.c",
    "modules/together/saved.c",
    "modules/together/send.c",
    "modules/together/show.c",
    "modules/together/step.c",
    "modules/together/turn.c",
    "modules/together/wire.c",
};

// The keys of Vim: the module `blinky_vim`.
const vim = [_][]const u8{
    "modules/vim/area_keys.c",
    "modules/vim/answers.c",
    "modules/vim/behind.c",
    "modules/vim/blocks.c",
    "modules/vim/brackets.c",
    "modules/vim/calls.c",
    "modules/vim/changes.c",
    "modules/vim/comments.c",
    "modules/vim/edits.c",
    "modules/vim/events.c",
    "modules/vim/ex.c",
    "modules/vim/ex_lines.c",
    "modules/vim/ex_maps.c",
    "modules/vim/ex_notes.c",
    "modules/vim/ex_put.c",
    "modules/vim/ex_retab.c",
    "modules/vim/ex_range.c",
    "modules/vim/extensions.c",
    "modules/vim/far_marks.c",
    "modules/vim/folds.c",
    "modules/vim/follow.c",
    "modules/vim/global.c",
    "modules/vim/histories.c",
    "modules/vim/indents.c",
    "modules/vim/insert.c",
    "modules/vim/insert_block.c",
    "modules/vim/insert_break.c",
    "modules/vim/insert_edits.c",
    "modules/vim/insert_replace.c",
    "modules/vim/insert_pairs.c",
    "modules/vim/insert_places.c",
    "modules/vim/find_lines.c",
    "modules/vim/insert_type.c",
    "modules/vim/jumps.c",
    "modules/vim/kept.c",
    "modules/vim/last_line.c",
    "modules/vim/letters.c",
    "modules/vim/line.c",
    "modules/vim/line_marks.c",
    "modules/vim/lines.c",
    "modules/vim/mappings.c",
    "modules/vim/matches.c",
    "modules/vim/module.c",
    "modules/vim/motions.c",
    "modules/vim/names.c",
    "modules/vim/near.c",
    "modules/vim/normal.c",
    "modules/vim/notation.c",
    "modules/vim/numbers.c",
    "modules/vim/object_quotes.c",
    "modules/vim/object_tags.c",
    "modules/vim/object_texts.c",
    "modules/vim/objects.c",
    "modules/vim/operators.c",
    "modules/vim/options.c",
    "modules/vim/options_set.c",
    "modules/vim/patterns.c",
    "modules/vim/patterns_class.c",
    "modules/vim/pending.c",
    "modules/vim/prefixed.c",
    "modules/vim/put.c",
    "modules/vim/regions.c",
    "modules/vim/registers.c",
    "modules/vim/repeat.c",
    "modules/vim/room.c",
    "modules/vim/run.c",
    "modules/vim/scratch.c",
    "modules/vim/screen.c",
    "modules/vim/screen_rows.c",
    "modules/vim/screen_scroll.c",
    "modules/vim/search.c",
    "modules/vim/search_select.c",
    "modules/vim/seek.c",
    "modules/vim/shift.c",
    "modules/vim/sort.c",
    "modules/vim/substitute.c",
    "modules/vim/surround.c",
    "modules/vim/surround_again.c",
    "modules/vim/targets.c",
    "modules/vim/targets_far.c",
    "modules/vim/side.c",
    "modules/vim/typeahead.c",
    "modules/vim/undo.c",
    "modules/vim/undo_far.c",
    "modules/vim/values.c",
    "modules/vim/visual.c",
    "modules/vim/walk.c",
    "modules/vim/wrap.c",
};

pub fn build(b: *std.Build) void {
    const target = b.standardTargetOptions(.{});
    const optimize = b.standardOptimizeOption(.{});
    const header = b.addTranslateC(.{
        .root_source_file = b.path("include/blinky.h"),
        .target = target,
        .optimize = optimize,
    });
    // The names that may still change: the editor, the view and everything after them.
    if (b.option(bool, "unstable", "Also what may change between versions") orelse false) {
        header.defineCMacro("BLK_UNSTABLE", "1");
    }
    const module = header.addModule("blinky");
    const core = b.createModule(.{ .target = target, .optimize = optimize });
    core.addIncludePath(b.path("src"));
    core.addIncludePath(b.path("include"));
    // The assertions are in every build, also in this one.
    core.addCSourceFiles(.{
        .files = &sources,
        // The last bit of a number decides in some files: `CMakeLists.txt` says which ones.
        // And clang may not ask for `bcmp`, which not every platform has.
        .flags = &.{ "-std=c11", "-fno-common", "-fno-builtin-bcmp", "-ffp-contract=off" },
    });
    const library = b.addLibrary(.{ .name = "blinky", .root_module = core });
    module.linkLibrary(library);
    b.installArtifact(library);

    const grammars_header = b.addTranslateC(.{
        .root_source_file = b.path("grammars/blinky_grammars.h"),
        .target = target,
        .optimize = optimize,
    });
    grammars_header.addIncludePath(b.path("include"));
    const grammars_module = grammars_header.addModule("blinky_grammars");
    const data = b.createModule(.{ .target = target, .optimize = optimize });
    data.addIncludePath(b.path("grammars"));
    data.addIncludePath(b.path("include"));
    data.addCSourceFiles(.{ .files = &grammars, .flags = &.{ "-std=c11", "-fno-common" } });
    const grammars_library = b.addLibrary(.{ .name = "blinky_grammars", .root_module = data });
    grammars_module.linkLibrary(grammars_library);
    b.installArtifact(grammars_library);

    const large_header = b.addTranslateC(.{
        .root_source_file = b.path("include/blinky_large.h"),
        .target = target,
        .optimize = optimize,
    });
    large_header.addIncludePath(b.path("include"));
    large_header.defineCMacro("BLK_UNSTABLE", "1");
    const large_module = large_header.addModule("blinky_large");
    const window = b.createModule(.{ .target = target, .optimize = optimize });
    window.addIncludePath(b.path("src"));
    window.addIncludePath(b.path("include"));
    window.addIncludePath(b.path("modules"));
    window.addCSourceFiles(.{ .files = &large, .flags = &.{ "-std=c11", "-fno-common", "-fno-builtin-bcmp" } });
    const large_library = b.addLibrary(.{ .name = "blinky_large", .root_module = window });
    large_module.linkLibrary(large_library);
    large_module.linkLibrary(library);
    b.installArtifact(large_library);

    const lsp_header = b.addTranslateC(.{
        .root_source_file = b.path("include/blinky_lsp.h"),
        .target = target,
        .optimize = optimize,
    });
    lsp_header.addIncludePath(b.path("include"));
    lsp_header.defineCMacro("BLK_UNSTABLE", "1");
    const lsp_module = lsp_header.addModule("blinky_lsp");
    const client = b.createModule(.{ .target = target, .optimize = optimize });
    client.addIncludePath(b.path("src"));
    client.addIncludePath(b.path("include"));
    client.addIncludePath(b.path("modules"));
    client.addCSourceFiles(.{ .files = &lsp, .flags = &.{ "-std=c11", "-fno-common", "-fno-builtin-bcmp" } });
    const lsp_library = b.addLibrary(.{ .name = "blinky_lsp", .root_module = client });
    lsp_module.linkLibrary(lsp_library);
    lsp_module.linkLibrary(library);
    b.installArtifact(lsp_library);

    const vim_header = b.addTranslateC(.{
        .root_source_file = b.path("include/blinky_vim.h"),
        .target = target,
        .optimize = optimize,
    });
    vim_header.addIncludePath(b.path("include"));
    vim_header.defineCMacro("BLK_UNSTABLE", "1");
    const vim_module = vim_header.addModule("blinky_vim");
    const keys = b.createModule(.{ .target = target, .optimize = optimize });
    keys.addIncludePath(b.path("src"));
    keys.addIncludePath(b.path("include"));
    keys.addIncludePath(b.path("modules"));
    keys.addCSourceFiles(.{ .files = &vim, .flags = &.{ "-std=c11", "-fno-common", "-fno-builtin-bcmp" } });
    const vim_library = b.addLibrary(.{ .name = "blinky_vim", .root_module = keys });
    vim_module.linkLibrary(vim_library);
    vim_module.linkLibrary(library);
    b.installArtifact(vim_library);

    const together_header = b.addTranslateC(.{
        .root_source_file = b.path("include/blinky_together.h"),
        .target = target,
        .optimize = optimize,
    });
    together_header.addIncludePath(b.path("include"));
    together_header.defineCMacro("BLK_UNSTABLE", "1");
    const together_module = together_header.addModule("blinky_together");
    const people = b.createModule(.{ .target = target, .optimize = optimize });
    people.addIncludePath(b.path("src"));
    people.addIncludePath(b.path("include"));
    people.addIncludePath(b.path("modules"));
    people.addCSourceFiles(.{ .files = &together, .flags = &.{ "-std=c11", "-fno-common", "-fno-builtin-bcmp" } });
    const together_library = b.addLibrary(.{ .name = "blinky_together", .root_module = people });
    together_module.linkLibrary(together_library);
    together_module.linkLibrary(library);
    b.installArtifact(together_library);

    // All of it as one header. A program gets only what it uses of the libraries.
    const all_text = b.addWriteFiles().add("blinky_all.h",
        \\#include <blinky_grammars.h>
        \\#include <blinky_large.h>
        \\#include <blinky_lsp.h>
        \\#include <blinky_together.h>
        \\#include <blinky_vim.h>
        \\
    );
    const all_header = b.addTranslateC(.{
        .root_source_file = all_text,
        .target = target,
        .optimize = optimize,
    });
    all_header.addIncludePath(b.path("include"));
    all_header.addIncludePath(b.path("grammars"));
    all_header.defineCMacro("BLK_UNSTABLE", "1");
    const all_module = all_header.addModule("blinky_all");
    const libraries = [_]*std.Build.Step.Compile{
        library, grammars_library, large_library, lsp_library, together_library, vim_library,
    };
    for (libraries) |one| {
        all_module.linkLibrary(one);
    }

    const tests = b.addTest(.{ .root_module = b.createModule(.{
        .root_source_file = b.path("tests/outside/app.zig"),
        .target = target,
        .optimize = optimize,
        .imports = &.{
            .{ .name = "blinky", .module = module },
            .{ .name = "blinky_grammars", .module = grammars_module },
            .{ .name = "blinky_large", .module = large_module },
            .{ .name = "blinky_lsp", .module = lsp_module },
            .{ .name = "blinky_together", .module = together_module },
            .{ .name = "blinky_vim", .module = vim_module },
            .{ .name = "blinky_all", .module = all_module },
        },
    }) });
    b.step("test", "A document and its colours, from Zig").dependOn(&b.addRunArtifact(tests).step);
}

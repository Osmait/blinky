//! For a project in Zig, as gpuzi. CMake is the build that everything is checked with; this one only
//! compiles the same files. An app adds the dependency and takes the module `blinky`, which is
//! `include/blinky.h` read by Zig, and has the library inside.
const std = @import("std");

// `cmake/check_zig.cmake` compares this list with the one of CMake.
const sources = [_][]const u8{
    "src/api/colours.c",
    "src/api/convert.c",
    "src/api/document.c",
    "src/api/editor.c",
    "src/api/layout.c",
    "src/api/text.c",
    "src/base/arena.c",
    "src/base/assert.c",
    "src/base/bytes.c",
    "src/base/fold.c",
    "src/base/letter_case.c",
    "src/base/grapheme.c",
    "src/base/pool.c",
    "src/base/tree.c",
    "src/base/tree_nodes.c",
    "src/base/utf8.c",
    "src/edit/brackets.c",
    "src/edit/closing.c",
    "src/edit/colours.c",
    "src/edit/columns.c",
    "src/edit/compose.c",
    "src/edit/cursor.c",
    "src/edit/cursors.c",
    "src/edit/editor.c",
    "src/edit/edits.c",
    "src/edit/tokens.c",
    "src/edit/executor.c",
    "src/edit/indentation.c",
    "src/edit/occurrences.c",
    "src/edit/indent.c",
    "src/edit/moves.c",
    "src/edit/paste.c",
    "src/edit/path_name.c",
    "src/edit/shift.c",
    "src/edit/typing.c",
    "src/edit/undo.c",
    "src/edit/case_text.c",
    "src/edit/cases.c",
    "src/edit/snippet.c",
    "src/edit/snippet_change.c",
    "src/edit/snippet_parse.c",
    "src/edit/snippet_template.c",
    "src/edit/snippet_variables.c",
    "src/edit/comments.c",
    "src/edit/cursor_undo.c",
    "src/edit/trim.c",
    "src/edit/lines.c",
    "src/edit/words.c",
    "src/rules/grammar.c",
    "src/rules/grammar_data.c",
    "src/rules/language.c",
    "src/rules/lexer.c",
    "src/rules/lexer_line.c",
    "src/rules/lexer_text.c",
    "src/rules/names.c",
    "src/rules/pattern_build.c",
    "src/rules/pattern_match.c",
    "src/rules/pattern_parse.c",
    "src/rules/pattern_set.c",
    "src/text/anchors.c",
    "src/text/append.c",
    "src/text/blocks.c",
    "src/text/document.c",
    "src/text/edit.c",
    "src/text/graphemes.c",
    "src/text/history.c",
    "src/text/letters.c",
    "src/text/positions.c",
    "src/text/reader.c",
    "src/text/recovery.c",
    "src/text/room.c",
    "src/text/saving.c",
    "src/text/search.c",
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

pub fn build(b: *std.Build) void {
    const target = b.standardTargetOptions(.{});
    const optimize = b.standardOptimizeOption(.{});
    const header = b.addTranslateC(.{
        .root_source_file = b.path("include/blinky.h"),
        .target = target,
        .optimize = optimize,
    });
    const module = header.addModule("blinky");
    const core = b.createModule(.{ .target = target, .optimize = optimize });
    core.addIncludePath(b.path("src"));
    core.addIncludePath(b.path("include"));
    // The assertions are in every build, also in this one.
    core.addCSourceFiles(.{ .files = &sources, .flags = &.{ "-std=c11", "-fno-common" } });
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

    const tests = b.addTest(.{ .root_module = b.createModule(.{
        .root_source_file = b.path("tests/outside/app.zig"),
        .target = target,
        .optimize = optimize,
        .imports = &.{
            .{ .name = "blinky", .module = module },
            .{ .name = "blinky_grammars", .module = grammars_module },
        },
    }) });
    b.step("test", "A document and its colours, from Zig").dependOn(&b.addRunArtifact(tests).step);
}

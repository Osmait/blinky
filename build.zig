//! For a project in Zig, as gpuzi. CMake is the build that everything is checked with; this one only
//! compiles the same files. An app adds the dependency and takes the module `blinky`, which is
//! `include/blinky.h` read by Zig, and has the library inside.
const std = @import("std");

// `cmake/check_zig.cmake` compares this list with the one of CMake.
const sources = [_][]const u8{
    "src/api/convert.c",
    "src/api/document.c",
    "src/api/layout.c",
    "src/api/text.c",
    "src/base/arena.c",
    "src/base/assert.c",
    "src/base/bytes.c",
    "src/base/fold.c",
    "src/base/grapheme.c",
    "src/base/pool.c",
    "src/base/tree.c",
    "src/base/tree_nodes.c",
    "src/base/utf8.c",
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

    const tests = b.addTest(.{ .root_module = b.createModule(.{
        .root_source_file = b.path("tests/outside/app.zig"),
        .target = target,
        .optimize = optimize,
        .imports = &.{.{ .name = "blinky", .module = module }},
    }) });
    b.step("test", "A document from Zig").dependOn(&b.addRunArtifact(tests).step);
}

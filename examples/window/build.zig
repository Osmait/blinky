//! An editor in a window, over gpuzi. It is a project of its own, as the one of an app would be.
const std = @import("std");

pub fn build(b: *std.Build) void {
    const target = b.standardTargetOptions(.{});
    const optimize = b.standardOptimizeOption(.{});
    const gpuzi = b.dependency("gpuzi", .{ .target = target, .optimize = optimize });
    const blinky = b.dependency("blinky", .{ .target = target, .optimize = optimize });
    // The module `blinky` has what is stable. The editor and the view are not yet.
    const header = b.addTranslateC(.{
        .root_source_file = blinky.path("include/blinky.h"),
        .target = target,
        .optimize = optimize,
    });
    header.defineCMacro("BLK_UNSTABLE", "1");
    const module = header.createModule();
    module.linkLibrary(blinky.artifact("blinky"));
    const root = b.createModule(.{
        .root_source_file = b.path("src/main.zig"),
        .target = target,
        .optimize = optimize,
        .imports = &.{
            .{ .name = "gpuzi", .module = gpuzi.module("gpuzi") },
            .{ .name = "blinky", .module = module },
            .{ .name = "blinky_grammars", .module = blinky.module("blinky_grammars") },
        },
    });
    const app = b.addExecutable(.{ .name = "blinky_window", .root_module = root });
    b.installArtifact(app);

    const tests = b.addTest(.{ .root_module = root });
    b.step("test", "Use it without a screen").dependOn(&b.addRunArtifact(tests).step);
}

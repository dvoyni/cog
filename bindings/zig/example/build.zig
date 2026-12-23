//! Pop's build, as any game's in Zig: cog is a package it depends on, and `cog.addGame` builds the game over it.
//!
//!     zig build         builds Pop for -Dtarget into zig-out/pop/, the folder it ships in
//!     zig build run     builds it and runs it from there, on a desktop; the web's folder is served over HTTP instead
//!     zig build bundle  bundles Pop for players into zig-out/pop-bundle/

const std = @import("std");
const cog = @import("cog");

pub fn build(b: *std.Build) void {
    const target = b.standardTargetOptions(.{});
    const optimize = b.standardOptimizeOption(.{});
    const sdk = b.option([]const u8, "sdk", "Apple's SDK to build for macOS against, instead of the one xcrun finds");
    const is_smoke = b.option(bool, "smoke", "Build Pop to quit once it has drawn everything it loads, as cog's checks run it") orelse false;

    const game = cog.addGame(b, b.dependency("cog", .{ .target = target, .optimize = optimize, .sdk = sdk }), .{
        .name = "pop",
        .root_source_file = b.path("src/main.zig"),
        .files = b.path("files"),
        .data = b.path("data"),
    });
    const options = b.addOptions();
    options.addOption(bool, "is_smoke", is_smoke);
    game.module.addOptions("options", options);
    b.installDirectory(.{ .source_dir = game.folder, .install_dir = .prefix, .install_subdir = "pop" });

    // cogtool bundle's flags, as `cogtool` documents them: a file or a folder is watched, and a text is as it is.
    const bundle = cog.addBundle(b, .{
        .games = &.{game},
        .arguments = &.{
            .{ .text = "--name" },    .{ .text = "Pop" },
            .{ .text = "--id" },      .{ .text = "cog.example.pop" },
            .{ .text = "--version" }, .{ .text = "0.1.0" },
            .{ .text = "--icon" },    .{ .file = b.path("icon.png") },
            .{ .text = "--files" },   .{ .folder = game.files },
        },
    });
    b.step("bundle", "Bundle Pop for players into zig-out/pop-bundle").dependOn(
        &b.addInstallDirectory(.{ .source_dir = bundle, .install_dir = .prefix, .install_subdir = "pop-bundle" }).step,
    );

    const run = std.Build.Step.Run.create(b, "run pop");
    run.addFileArg(game.folder.path(b, game.program.out_filename));
    b.step("run", "Build Pop and run it").dependOn(&run.step);
}

//! Pop's build, as any game's in Zig: cog is a package it depends on, and `cog.addGame` builds the game over it.
//!
//!     zig build        builds Pop for -Dtarget into zig-out/pop/, the folder it ships in
//!     zig build run    builds it and runs it from there, on a desktop; the web's folder is served over HTTP instead

const std = @import("std");
const cog = @import("cog");

pub fn build(b: *std.Build) void {
    const target = b.standardTargetOptions(.{});
    const optimize = b.standardOptimizeOption(.{});
    const is_smoke = b.option(bool, "smoke", "Build Pop to quit once it has drawn everything it loads, as cog's checks run it") orelse false;

    const game = cog.addGame(b, b.dependency("cog", .{ .target = target, .optimize = optimize }), .{
        .name = "pop",
        .root_source_file = b.path("src/main.zig"),
        .files = b.path("files"),
        .data = b.path("data"),
    });
    const options = b.addOptions();
    options.addOption(bool, "is_smoke", is_smoke);
    game.module.addOptions("options", options);
    b.installDirectory(.{ .source_dir = game.folder, .install_dir = .prefix, .install_subdir = "pop" });

    const run = std.Build.Step.Run.create(b, "run pop");
    run.addFileArg(game.folder.path(b, game.program.out_filename));
    b.step("run", "Build Pop and run it").dependOn(&run.step);
}

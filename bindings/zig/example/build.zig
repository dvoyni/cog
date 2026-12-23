//! Pop's build, as any game's in Zig: cog is a package it depends on, and `cog.addGame` builds the game over it.
//!
//!     zig build         builds Pop for -Dtarget into zig-out/pop/, the folder it ships in
//!     zig build run     builds it and runs it from there, on a desktop; the web's folder is served over HTTP instead
//!     zig build bundle  bundles Pop for players into zig-out/pop-bundle/, for either Android target one APK of both CPUs

const std = @import("std");
const cog = @import("cog");

pub fn build(b: *std.Build) !void {
    const target = b.standardTargetOptions(.{});
    const optimize = b.standardOptimizeOption(.{});
    const sdk = b.option([]const u8, "sdk", "Apple's SDK to build for macOS or iOS against, instead of the one xcrun finds");
    const ndk = b.option([]const u8, "ndk", "Android's NDK; found as cog finds it when left out");
    const keystore = b.option(std.Build.LazyPath, "keystore", "Android's release key, named release, its password in POP_KEYSTORE_PASSWORD; the debug key when left out");
    const sign = b.option([]const u8, "sign", "The keychain identity that signs an iOS device's app, with -Dprofile; unsigned when left out");
    const profile = b.option(std.Build.LazyPath, "profile", "The provisioning profile of an iOS device's app, with -Dsign");
    const is_smoke = b.option(bool, "smoke", "Build Pop to quit once it has drawn everything it loads, as cog's checks run it") orelse false;

    const game = addPop(b, target, optimize, sdk, ndk, is_smoke);
    b.installDirectory(.{ .source_dir = game.folder, .install_dir = .prefix, .install_subdir = "pop" });

    const is_android = target.result.abi.isAndroid();
    const is_ios = target.result.os.tag == .ios;
    var games: std.ArrayList(cog.Game) = .empty;
    try games.append(b.allocator, game);
    // An APK holds a build for each of Android's CPUs, so the other one's joins the target's.
    if (is_android) try games.append(b.allocator, addPop(b, b.resolveTargetQuery(.{
        .cpu_arch = if (target.result.cpu.arch == .aarch64) .x86_64 else .aarch64,
        .os_tag = .linux,
        .abi = .android,
    }), optimize, sdk, ndk, is_smoke));

    // cogtool bundle's flags, as `cogtool` documents them: a file or a folder is watched, and a text is as it is.
    var arguments: std.ArrayList(cog.BundleArgument) = .empty;
    try arguments.appendSlice(b.allocator, &.{
        .{ .text = "--name" },    .{ .text = "Pop" },
        .{ .text = "--id" },      .{ .text = "com.dvoyni.cog.pop" },
        .{ .text = "--version" }, .{ .text = "0.1.0" },
        .{ .text = "--icon" },    .{ .file = b.path("icon.png") },
        .{ .text = "--files" },   .{ .folder = game.files },
    });
    if (is_android or is_ios)
        try arguments.appendSlice(b.allocator, &.{ .{ .text = "--orientation" }, .{ .text = "landscape" } });
    if (is_android) {
        if (keystore) |file| try arguments.appendSlice(b.allocator, &.{
            .{ .text = "--keystore" },          .{ .file = file },
            .{ .text = "--key-alias" },         .{ .text = "release" },
            .{ .text = "--keystore-password" }, .{ .text = "env:POP_KEYSTORE_PASSWORD" },
        });
    }
    if (is_ios) {
        if (target.result.abi == .simulator) try arguments.append(b.allocator, .{ .text = "--simulator" });
        if (sign) |identity| try arguments.appendSlice(b.allocator, &.{ .{ .text = "--sign" }, .{ .text = identity } });
        if (profile) |file| try arguments.appendSlice(b.allocator, &.{ .{ .text = "--profile" }, .{ .file = file } });
    }
    const bundle = cog.addBundle(b, .{ .games = games.items, .arguments = arguments.items });
    b.step("bundle", "Bundle Pop for players into zig-out/pop-bundle").dependOn(
        &b.addInstallDirectory(.{ .source_dir = bundle, .install_dir = .prefix, .install_subdir = "pop-bundle" }).step,
    );

    const run = std.Build.Step.Run.create(b, "run pop");
    run.addFileArg(game.folder.path(b, game.program.out_filename));
    b.step("run", "Build Pop and run it").dependOn(&run.step);
}

/// Pop for one target, over a cog built for it.
fn addPop(b: *std.Build, target: std.Build.ResolvedTarget, optimize: std.builtin.Optimize, sdk: ?[]const u8, ndk: ?[]const u8, is_smoke: bool) cog.Game {
    const game = cog.addGame(b, b.dependency("cog", .{ .target = target, .optimize = optimize, .sdk = sdk, .ndk = ndk }), .{
        .name = "pop",
        .root_source_file = b.path("src/main.zig"),
        .files = b.path("files"),
        .data = b.path("data"),
    });
    const options = b.addOptions();
    options.addOption(bool, "is_smoke", is_smoke);
    game.module.addOptions("options", options);
    return game;
}

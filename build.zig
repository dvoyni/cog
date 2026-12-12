const std = @import("std");
const builtin = @import("builtin");

/// The one Zig cog builds with. build.zig.zon's minimum is only advice, so
/// any other version stops here (architecture.md, Build).
const zig_version: std.SemanticVersion = .{ .major = 0, .minor = 17, .patch = 1 };

comptime {
    if (builtin.zig_version.order(zig_version) != .eq)
        @compileError(std.fmt.comptimePrint(
            "cog builds with Zig {f}, found {f}",
            .{ zig_version, builtin.zig_version },
        ));
}

/// cog's C sources, by directory under `src/`. A directory named after an
/// `OsDir` compiles only for that OS or group; any other, for every target.
const sources = [_]Sources{
    .{ .dir = "core", .files = &.{"build_checks.c"} },
};

/// The include directories of cog's own sources.
const include_dirs = [_][]const u8{ "include", "src" };

/// The flags every cog source compiles with. Symbols are hidden unless
/// `COG_API` marks them, so the dynamic library exports cog's API only.
const c_flags = [_][]const u8{ "-std=c23", "-fvisibility=hidden" };

/// Each module's test program, by directory under `tests/`. Every program is
/// built with the harness's `tests/test.c`, which holds its main
/// (architecture.md, Testing).
const test_programs = [_]Sources{
    .{ .dir = "harness", .files = &.{"harness_tests.c"} },
};

const Sources = struct {
    dir: []const u8,
    files: []const []const u8,
};

/// The directories that hold a module's code for one OS, or for several
/// (architecture.md, Repository).
const OsDir = enum {
    windows,
    linux,
    macos,
    ios,
    android,
    web,
    /// Linux, Android, macOS and iOS.
    posix,
    /// macOS and iOS.
    apple,
    /// Every target but the web.
    native,

    fn builds(dir: OsDir, t: std.Target) bool {
        const os = t.os.tag;
        return switch (dir) {
            .windows => os == .windows,
            .linux => os == .linux and !t.abi.isAndroid(),
            .macos => os == .macos,
            .ios => os == .ios,
            .android => t.abi.isAndroid(),
            .web => t.cpu.arch.isWasm(),
            .posix => os == .linux or os == .macos or os == .ios,
            .apple => os == .macos or os == .ios,
            .native => !t.cpu.arch.isWasm(),
        };
    }
};

pub fn build(b: *std.Build) void {
    const target = b.standardTargetOptions(.{});
    const optimize = b.standardOptimizeOption(.{});
    const t = target.result;
    const single_thread = b.option(bool, "single-thread", "Build cog in single-thread mode, as the web always is") orelse false;

    const options: Options = .{
        .target = target,
        .optimize = optimize,
        .single_thread = single_thread or OsDir.web.builds(t),
    };

    // libcog.a on every target: Zig's cog.lib on Windows is the DLL's import library's name.
    const static = cogLibrary(b, options, .static);
    b.getInstallStep().dependOn(&b.addInstallArtifact(static, .{ .dest_sub_path = "libcog.a" }).step);

    // iOS takes a dynamic library only as a signed framework, and the web
    // links nothing dynamically, so only these get one. Android's OS is Linux.
    switch (t.os.tag) {
        .windows, .linux, .macos => b.installArtifact(cogLibrary(b, options, .dynamic)),
        else => {},
    }

    addTests(b, options, static);
}

const Options = struct {
    target: std.Build.ResolvedTarget,
    optimize: std.builtin.Optimize,
    single_thread: bool,
};

/// `zig build test`: builds each module's test program against the static
/// library and runs it, passing `-Dtest-filter` on as its first argument.
fn addTests(b: *std.Build, o: Options, cog: *std.Build.Step.Compile) void {
    const filter = b.option([]const u8, "test-filter", "Run only the tests whose names contain this text");
    const step = b.step("test", "Build and run every module's test program");
    for (test_programs) |p| {
        const mod = b.createModule(.{
            .target = o.target,
            .optimize = o.optimize,
            .link_libc = true,
        });
        // Unit tests may include their module's private header.
        for (include_dirs) |dir| mod.addIncludePath(b.path(dir));
        mod.addIncludePath(b.path("tests"));
        if (o.single_thread) mod.addCMacro("COG_SINGLE_THREAD", "1");
        mod.addCSourceFile(.{ .file = b.path("tests/test.c"), .flags = &c_flags });
        mod.addCSourceFiles(.{ .root = b.path(b.fmt("tests/{s}", .{p.dir})), .files = p.files, .flags = &c_flags });
        mod.linkLibrary(cog);
        const run = b.addRunArtifact(b.addExecutable(.{ .name = b.fmt("test-{s}", .{p.dir}), .root_module = mod }));
        if (filter) |f| run.addArg(f);
        step.dependOn(&run.step);
    }
}

/// cog's sources for the target, as one kind of library.
fn cogLibrary(b: *std.Build, o: Options, linkage: std.builtin.LinkMode) *std.Build.Step.Compile {
    const t = o.target.result;
    const debug = o.optimize == .debug;
    const mod = b.createModule(.{
        .target = o.target,
        .optimize = o.optimize,
        .link_libc = true,
        .strip = !debug,
        // Trapping checks need no runtime in a library another toolchain links.
        .sanitize_c = if (debug) .trap else null,
        // A game may link libcog.a into a shared library of its own.
        .pic = if (OsDir.web.builds(t)) null else true,
    });
    for (include_dirs) |dir| mod.addIncludePath(b.path(dir));
    if (o.single_thread) mod.addCMacro("COG_SINGLE_THREAD", "1");
    // cog.h's COG_API exports what it marks while cog's dynamic library builds.
    if (linkage == .dynamic) mod.addCMacro("COG_EXPORTS", "1");
    for (sources) |s| {
        if (std.meta.stringToEnum(OsDir, std.fs.path.basename(s.dir))) |os_dir|
            if (!os_dir.builds(t)) continue;
        mod.addCSourceFiles(.{ .root = b.path(b.fmt("src/{s}", .{s.dir})), .files = s.files, .flags = &c_flags });
    }
    return b.addLibrary(.{ .name = "cog", .linkage = linkage, .root_module = mod });
}

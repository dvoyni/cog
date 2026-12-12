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
    .{ .dir = "core", .files = &.{"stubs.c"} },
    .{ .dir = "platform", .files = &.{"stubs.c"} },
    .{ .dir = "gfx", .files = &.{"stubs.c"} },
    .{ .dir = "audio", .files = &.{"stubs.c"} },
    .{ .dir = "scene", .files = &.{"stubs.c"} },
};

/// The include directories of cog's own sources.
const include_dirs = [_][]const u8{ "include", "src" };

/// The flags every cog source compiles with. Symbols are hidden unless
/// `COG_API` marks them, so the dynamic library exports cog's API only.
const c_flags = [_][]const u8{ "-std=c23", "-fvisibility=hidden" };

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
    const update_api_diff = b.option(bool, "update-api-diff", "check-headers: write tests/headers/api.diff instead of checking it") orelse false;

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
    const dynamic = switch (t.os.tag) {
        .windows, .linux, .macos => cogLibrary(b, options, .dynamic),
        else => null,
    };
    if (dynamic) |lib| b.installArtifact(lib);

    addHeaderChecks(b, options, static, dynamic, update_api_diff);
}

const Options = struct {
    target: std.Build.ResolvedTarget,
    optimize: std.builtin.Optimize,
    single_thread: bool,
};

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

/// `zig build check-headers`: the public headers against api.md, compiled as C11, alone and as C++, and against
/// the libraries, which must export exactly their functions, as stubs returning zero values while they are stubs.
fn addHeaderChecks(b: *std.Build, o: Options, static: *std.Build.Step.Compile, dynamic: ?*std.Build.Step.Compile, update_api_diff: bool) void {
    const step = b.step("check-headers", "Check the public headers against api.md, C11, C++ and the libraries");
    const headers = [_][]const u8{ "include/cog.h", "include/cog_math.h", "include/cog_test.h" };

    const api_check = b.addExecutable(.{
        .name = "api_check",
        .root_module = b.createModule(.{ .target = b.graph.host, .optimize = .Debug, .link_libc = true }),
    });
    api_check.root_module.addCSourceFile(.{ .file = b.path("tests/headers/api_check.c"), .flags = &.{"-std=c23"} });

    // api.md's code blocks and the headers differ only as tests/headers/api.diff records.
    const diff = b.addRunArtifact(api_check);
    diff.addArg("diff");
    diff.addFileArg(b.path("docs/api.md"));
    diff.addDirectoryArg(b.path("include"));
    diff.addFileArg(b.path("tests/headers/api.diff"));
    if (update_api_diff) diff.addArg("--update");
    step.dependOn(&diff.step);

    // The headers compile as a C11 game's, alone for math, and as a C++ game's.
    const strict = [_][]const u8{ "-Wall", "-Wextra", "-Wpedantic", "-Werror" };
    step.dependOn(&headerProgram(b, o, "c11", b.path("tests/headers/c11.c"), &(.{"-std=c11"} ++ strict), static).step);
    step.dependOn(&headerProgram(b, o, "math_alone", b.path("tests/headers/math_alone.c"), &(.{"-std=c11"} ++ strict), null).step);
    step.dependOn(&headerProgram(b, o, "cxx", b.path("tests/headers/cxx.cpp"), &(.{"-std=c++11"} ++ strict), static).step);

    // Every function's address links against each library, and every stub returns its zero value.
    const calls = b.addRunArtifact(api_check);
    calls.addArg("calls");
    calls.addDirectoryArg(b.path("include"));
    const calls_c = calls.addOutputFileArg("calls.c");
    for (sources) |s| for (s.files) |f| if (std.mem.eql(u8, f, "stubs.c"))
        calls.addFileArg(b.path(b.fmt("src/{s}/{s}", .{ s.dir, f })));
    for (headers) |h| calls.addFileInput(b.path(h));
    step.dependOn(&headerProgram(b, o, "calls_static", calls_c, &.{"-std=c23"}, static).step);
    const lib = dynamic orelse return;
    step.dependOn(&headerProgram(b, o, "calls_dynamic", calls_c, &.{"-std=c23"}, lib).step);

    // The dynamic library exports exactly the headers' functions. Windows' DLL exports are left to its CI job.
    const nm_args: []const []const u8 = switch (o.target.result.os.tag) {
        .macos => &.{ "nm", "-gU" },
        .linux => &.{ "nm", "-D", "--defined-only" },
        else => return,
    };
    const nm = b.addSystemCommand(nm_args);
    nm.addArtifactArg(lib);
    const exports = b.addRunArtifact(api_check);
    exports.addArg("exports");
    exports.addFileArg(nm.captureStdOut(.{}));
    exports.addDirectoryArg(b.path("include"));
    if (o.target.result.os.tag == .macos) exports.addArg("--macho");
    step.dependOn(&exports.step);
}

/// Builds a check program against the headers, linked against a cog library if one is given, and runs it on the
/// host, where it must succeed and print nothing.
fn headerProgram(b: *std.Build, o: Options, name: []const u8, file: std.Build.LazyPath, flags: []const []const u8, lib: ?*std.Build.Step.Compile) *std.Build.Step.Run {
    const mod = b.createModule(.{ .target = o.target, .optimize = o.optimize, .link_libc = true });
    mod.addIncludePath(b.path("include"));
    mod.addCSourceFile(.{ .file = file, .flags = flags });
    if (lib) |l| mod.linkLibrary(l);
    const run = b.addRunArtifact(b.addExecutable(.{ .name = name, .root_module = mod }));
    run.expectExitCode(0);
    run.expectStdOutEqual("");
    run.expectStdErrEqual("");
    run.skip_foreign_checks = true;
    return run;
}

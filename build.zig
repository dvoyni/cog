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

/// The files under `src/` that each compile one vendored C library with
/// internal linkage (architecture.md, Libraries), and the vendor/ folders
/// they include.
const vendor_sources = [_]Sources{
    .{ .dir = "audio", .files = &.{"miniaudio.c"} },
    .{ .dir = "gfx", .files = &.{"stb_truetype.c"} },
    .{ .dir = "gfx/native", .files = &.{"stb_image.c"} },
};
const vendor_include_dirs = [_][]const u8{ "vendor/miniaudio", "vendor/stb" };

/// wayland-scanner's private code in `vendor/wayland/protocols/`, one file per protocol.
const wayland_protocols = [_][]const u8{
    "wayland-protocol.c",
    "xdg-shell-protocol.c",
    "xdg-decoration-unstable-v1-protocol.c",
    "fifo-v1-protocol.c",
    "text-input-unstable-v3-protocol.c",
    "cursor-shape-v1-protocol.c",
    "tablet-v2-protocol.c",
    "relative-pointer-unstable-v1-protocol.c",
    "pointer-constraints-unstable-v1-protocol.c",
    "fractional-scale-v1-protocol.c",
    "viewporter-protocol.c",
    "idle-inhibit-unstable-v1-protocol.c",
};

/// The vendor/ folders of Linux's X11, xkbcommon and Wayland headers.
const linux_include_dirs = [_][]const u8{ "vendor/x11/include", "vendor/xkbcommon/include", "vendor/wayland/include" };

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

    addVendorChecks(b, options);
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
    for (include_dirs ++ vendor_include_dirs) |dir| mod.addIncludePath(b.path(dir));
    if (o.single_thread) mod.addCMacro("COG_SINGLE_THREAD", "1");
    // cog.h's COG_API exports what it marks while cog's dynamic library builds.
    if (linkage == .dynamic) mod.addCMacro("COG_EXPORTS", "1");
    for (sources ++ vendor_sources) |s| {
        if (std.meta.stringToEnum(OsDir, std.fs.path.basename(s.dir))) |os_dir|
            if (!os_dir.builds(t)) continue;
        mod.addCSourceFiles(.{ .root = b.path(b.fmt("src/{s}", .{s.dir})), .files = s.files, .flags = &c_flags });
    }
    return b.addLibrary(.{ .name = "cog", .linkage = linkage, .root_module = mod });
}

/// `zig build check-vendor`: the vendored C libraries leave no global symbol
/// in cog's libraries for `-Dtarget`, a program with its own copies links
/// against all of `libcog.a`, and the Linux headers and Wayland protocols
/// compile for both Linux CPUs. Needs llvm-nm or binutils' nm.
fn addVendorChecks(b: *std.Build, o: Options) void {
    const step = b.step("check-vendor", "Check the vendored libraries' linkage and the Linux headers");
    const t = o.target.result;

    const checker = b.addExecutable(.{
        .name = "vendor-symbols",
        .root_module = b.createModule(.{ .target = b.graph.host, .link_libc = true }),
    });
    checker.root_module.addCSourceFile(.{ .file = b.path("tests/vendor/symbols.c"), .flags = &c_flags });
    const nm = b.findProgramLazy(.{ .names = &.{ "llvm-nm", "nm" } });

    // The same libraries build() installs, which the cache builds once.
    const static = cogLibrary(b, o, .static);
    addSymbolCheck(b, step, checker, nm, static);
    switch (t.os.tag) {
        .windows, .linux, .macos => addSymbolCheck(b, step, checker, nm, cogLibrary(b, o, .dynamic)),
        else => {},
    }

    // The game's own copies compile apart, so an edit to cog only relinks them.
    const game = b.addObject(.{
        .name = "clash",
        .root_module = b.createModule(.{ .target = o.target, .optimize = o.optimize, .link_libc = true }),
    });
    for (vendor_include_dirs) |dir| game.root_module.addIncludePath(b.path(dir));
    game.root_module.addCSourceFile(.{ .file = b.path("tests/vendor/clash.c") });

    // The game's toolchain is zig cc here, linking for the same target. Zig
    // finds Apple's SDK itself only for the native target.
    const clash = b.addSystemCommand(&.{ b.graph.zig_exe, "cc" });
    if (!o.target.query.isNative()) clash.addArgs(&.{ "-target", t.zigTriple(b.allocator) catch @panic("OOM") });
    clash.addFileArg(game.getEmittedBin());
    if (t.os.tag.isDarwin()) {
        clash.addPrefixedFileArg("-Wl,-force_load,", static.getEmittedBin());
    } else {
        clash.addArg("-Wl,--whole-archive");
        clash.addFileArg(static.getEmittedBin());
        clash.addArg("-Wl,--no-whole-archive");
    }
    clash.addArg("-o");
    _ = clash.addOutputFileArg("clash");
    step.dependOn(&clash.step);

    for ([_]std.Target.Cpu.Arch{ .x86_64, .aarch64 }) |arch| {
        const mod = b.createModule(.{
            .target = b.resolveTargetQuery(.{ .cpu_arch = arch, .os_tag = .linux, .abi = .gnu }),
            .link_libc = true,
        });
        for (linux_include_dirs) |dir| mod.addIncludePath(b.path(dir));
        mod.addCSourceFile(.{ .file = b.path("tests/vendor/linux_headers.c"), .flags = &c_flags });
        mod.addCSourceFiles(.{ .root = b.path("vendor/wayland/protocols"), .files = &wayland_protocols, .flags = &c_flags });
        const lib = b.addLibrary(.{ .name = b.fmt("vendor-linux-{t}", .{arch}), .root_module = mod });
        step.dependOn(&lib.step);
    }
}

/// Fails `step` on any vendored library's symbol that `lib` defines globally.
fn addSymbolCheck(b: *std.Build, step: *std.Build.Step, checker: *std.Build.Step.Compile, nm: std.Build.LazyPath, lib: *std.Build.Step.Compile) void {
    const list = b.addRunFile(nm);
    list.addArgs(&.{ "--extern-only", "--defined-only" });
    // A stripped ELF library keeps its exports only in the dynamic table.
    if (lib.isDynamicLibrary() and lib.rootModuleTarget().ofmt == .elf) list.addArg("--dynamic");
    list.addArtifactArg(lib);
    // nm says on stderr when a library has no such symbols at all.
    _ = list.captureStdErr(.{});
    const check = b.addRunArtifact(checker);
    check.addFileArg(list.captureStdOut(.{}));
    step.dependOn(&check.step);
}

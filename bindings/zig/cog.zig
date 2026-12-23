//! cog for a game in Zig: `c`, cog.h translated whole under its C names, and beside it only what every Zig game needs and
//! the translation cannot give (architecture.md, A game in Zig). A game imports this one module, and names its main, its
//! panic and its log in its root file, where Zig looks for the last two:
//!
//!     const std = @import("std");
//!     const cog = @import("cog");
//!     const c = cog.c;
//!
//!     pub const panic = cog.panic;
//!     pub const std_options: std.Options = .{ .logFn = cog.log };
//!     comptime {
//!         cog.exportMain(start);
//!     }
//!
//! A new function, struct, constant or api of cog's needs no change here.

const std = @import("std");
const builtin = @import("builtin");

/// cog.h, translated for the game's target: `c.cog_transform`, `c.COG_UI_FILL`.
pub const c = @import("c");

/// An api's struct, `Api(c.cog_core_api)`, with its function pointers never null, which cog's headers promise and C cannot
/// say: a call is `core.log(...)`, not `core.log.?(...)`. In memory it is the translation's own struct.
pub fn Api(comptime Table: type) type {
    const table = @typeInfo(Table).@"struct";
    var types: [table.field_names.len]type = undefined;
    @setEvalBranchQuota(1000 + 10 * types.len); // Zig's own quota is less than a large api's functions take
    for (&types, table.field_types) |*Function, Optional| Function.* = @typeInfo(Optional).optional.child;
    return @Struct(.@"extern", null, table.field_names, &types, &@splat(.{}));
}

/// The registered api of that name, `"core"` or `"text_input"`, at the version of cog's headers. It panics, naming the api,
/// where none is registered, as when the game's composition left its plugin out. Valid until the process ends.
pub fn getApi(comptime name: []const u8) *const Api(@field(c, "cog_" ++ name ++ "_api")) {
    const table = @field(c, "cog_" ++ name ++ "_api_get")();
    if (table == null) @panic("no " ++ name ++ " api is registered");
    return @ptrCast(table);
}

/// The bytes of what `pointer` points at, one value, an array or a slice, for a call that takes a cog_bytes. They are the
/// pointer's own, not a copy, and leave out what ends a string: `makeBytes("ab")` is 2 bytes.
pub fn makeBytes(pointer: anytype) c.cog_bytes {
    const info = @typeInfo(@TypeOf(pointer)).pointer;
    const is_list = info.size == .slice or @typeInfo(info.child) == .array;
    const slice = if (is_list) std.mem.sliceAsBytes(pointer[0..]) else std.mem.asBytes(pointer);
    return .{ .ptr = slice.ptr, .size = slice.len };
}

/// What a function that gives an array and its count, its last argument, gives for `arguments`, those before the count, as
/// a slice: `getSlice(ecs.query_chunks, .{query})`. It is empty where cog gives NULL, and valid as long as the function's
/// array is.
pub fn getSlice(function: anytype, arguments: anytype) Slice(@TypeOf(function)) {
    var count: u32 = 0;
    const items = @call(.auto, function, arguments ++ .{&count});
    return if (count == 0) &.{} else items[0..count];
}

fn Slice(comptime Function: type) type {
    const items = @typeInfo(@typeInfo(@typeInfo(Function).pointer.child).@"fn".return_type.?).pointer;
    return if (items.attrs.@"const") []const items.child else []items.child;
}

/// The column of a chunk's `term`-th term, from 0, as a slice of its rows, `T` being the term's component. It is empty
/// where the chunk has none, as for a COG_TERM_OPTIONAL one it lacks. Valid as long as the chunk is.
pub fn getColumn(comptime T: type, chunk: *const c.cog_chunk, term: u32) []T {
    const column = c.cog_chunk_column(chunk, term) orelse return &.{};
    return @as([*]T, @ptrCast(@alignCast(column)))[0..chunk.count];
}

/// The entities of a chunk's rows. Valid as long as the chunk is.
pub fn getIds(chunk: *const c.cog_chunk) []c.cog_entity {
    return c.cog_chunk_ids(chunk)[0..chunk.count];
}

/// Records the creation of an entity with the components of `parts`, pairs of a component and its value,
/// `.{ .{ component, value }, ... }`, and gives the entity, alive once the buffer is drained. A tag's value is `{}`. The
/// values are copied. It panics where a value's size is not its component's.
pub fn createEntity(ecs: *const Api(c.cog_ecs_api), buffer: c.cog_command_buffer, parts: anytype) c.cog_entity {
    comptime var Values: [parts.len]type = undefined;
    inline for (&Values, parts) |*Value, part| Value.* = @TypeOf(part[1]);
    // A value known at compile time has no address, so each is stored first.
    var stored: @Tuple(&Values) = undefined;
    var components: [parts.len]c.cog_component = undefined;
    var values: [parts.len]?*const anyopaque = undefined;
    inline for (parts, 0..) |part, i| {
        var size: u32 = undefined;
        if (ecs.component_info(part[0], null, &size) and size != @sizeOf(Values[i]))
            @panic("createEntity: a value's size is not its component's: " ++ @typeName(Values[i]));
        stored[i] = part[1];
        components[i] = part[0];
        values[i] = &stored[i];
    }
    var entity: c.cog_entity = .{};
    ecs.command_buffer_create_entities(buffer, 1, &components, &values, parts.len, &entity);
    return entity;
}

/// A callback for cog, which gives each its payload as a `?*anyopaque`, from a function that takes the payload as a pointer
/// to the game's own type, `fn (*Game) void`, and the callback's other arguments, up to five, and its result as they are.
/// The payload registered beside it must be of that type, and NULL only where the function takes an optional pointer.
pub fn makeCallback(comptime function: anytype) *const @TypeOf(Callback(function).call) {
    return Callback(function).call;
}

fn Callback(comptime function: anytype) type {
    const info = @typeInfo(@TypeOf(function)).@"fn";
    const Result = info.return_type.?;
    const Arguments = info.param_types;
    return switch (Arguments.len) {
        1 => struct {
            fn call(payload: ?*anyopaque) callconv(.c) Result {
                return function(@ptrCast(@alignCast(payload)));
            }
        },
        2 => struct {
            fn call(payload: ?*anyopaque, first: Arguments[1].?) callconv(.c) Result {
                return function(@ptrCast(@alignCast(payload)), first);
            }
        },
        3 => struct {
            fn call(payload: ?*anyopaque, first: Arguments[1].?, second: Arguments[2].?) callconv(.c) Result {
                return function(@ptrCast(@alignCast(payload)), first, second);
            }
        },
        4 => struct {
            fn call(payload: ?*anyopaque, first: Arguments[1].?, second: Arguments[2].?, third: Arguments[3].?) callconv(.c) Result {
                return function(@ptrCast(@alignCast(payload)), first, second, third);
            }
        },
        5 => struct {
            fn call(payload: ?*anyopaque, first: Arguments[1].?, second: Arguments[2].?, third: Arguments[3].?, fourth: Arguments[4].?) callconv(.c) Result {
                return function(@ptrCast(@alignCast(payload)), first, second, third, fourth);
            }
        },
        6 => struct {
            fn call(payload: ?*anyopaque, first: Arguments[1].?, second: Arguments[2].?, third: Arguments[3].?, fourth: Arguments[4].?, fifth: Arguments[5].?) callconv(.c) Result {
                return function(@ptrCast(@alignCast(payload)), first, second, third, fourth, fifth);
            }
        },
        else => @compileError("makeCallback: a callback takes a payload and at most five arguments after it"),
    };
}

/// Exports the program's C `main`, which calls `function` and returns 0. Called once, in a `comptime` block of the game's
/// root file. Zig's own start code, around a `pub fn main`, would import WASI on the web and leave Android with no `main`.
pub fn exportMain(comptime function: fn () void) void {
    const start = struct {
        fn start(_: c_int, _: [*c][*c]u8) callconv(.c) c_int {
            function();
            return 0;
        }
    }.start;
    // What clang names a main that takes arguments on wasm.
    @export(&start, .{ .name = if (builtin.cpu.arch.isWasm()) "__main_argc_argv" else "main" });
}

/// Zig's panic, a failed safety check's among them, through cog's log at COG_LOG_FATAL, which ends the process: the game's
/// root file has `pub const panic = cog.panic;`. Zig's own would import WASI in a web debug build.
pub const panic = std.debug.FullPanic(struct {
    fn panic(message: []const u8, _: ?usize) noreturn {
        // A panic before the game registered core, as getApi's, is logged through cog's own.
        if (c.cog_core_api_get() == null) c.cog_core_builtin_register();
        if (c.cog_core_api_get() != null) writeLog(getApi("core"), c.COG_LOG_FATAL, message);
        @trap();
    }
}.panic);

/// `std.log`'s function, through cog's log at the same level, a scope's name before its message: the game's root file has
/// `pub const std_options: std.Options = .{ .logFn = cog.log };`. A message is cut to 2 KB, as cog's lines are. Two levels
/// apply: `std_options.log_level`, by default only errors in a release build, then core's, COG_LOG_INFO until set. Called
/// once core is registered. `std.log`'s own would import WASI in a web debug build.
pub fn log(comptime level: std.log.Level, comptime scope: @EnumLiteral(), comptime format: []const u8, arguments: anytype) void {
    var buffer: [2048]u8 = undefined;
    var writer: std.Io.Writer = .fixed(&buffer);
    const prefix = if (scope == .default) "" else @tagName(scope) ++ ": ";
    writer.print(prefix ++ format, arguments) catch {}; // full: the message is cut
    writeLog(getApi("core"), switch (level) {
        .err => c.COG_LOG_ERROR,
        .warn => c.COG_LOG_WARN,
        .info => c.COG_LOG_INFO,
        .debug => c.COG_LOG_DEBUG,
    }, writer.buffered());
}

fn writeLog(core: *const Api(c.cog_core_api), level: c.cog_log_level, message: []const u8) void {
    core.log(level, "%.*s", @as(c_int, @intCast(message.len)), message.ptr);
}

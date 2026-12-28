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
    var given: GivenComponents(@TypeOf(parts)) = undefined;
    given.fill("createEntity", ecs, parts);
    var entity: c.cog_entity = .{};
    ecs.command_buffer_create_entities(buffer, 1, &given.components, &given.values, parts.len, &entity);
    return entity;
}

/// Records one copy of a prefab, its root given the components of `parts`, as `createEntity`'s, each in place of the
/// prefab's own, whole, or beside them: `ecs.prefab_read` gives the prefab's value to begin from. It gives the root,
/// alive once the buffer is drained, or null where the prefab is not loaded, which starts loading it, or failed. Many
/// copies at once, the ids of other parts, and a part copied alone are `ecs.command_buffer_instantiate_prefab`'s.
pub fn instantiatePrefab(ecs: *const Api(c.cog_ecs_api), buffer: c.cog_command_buffer, prefab: c.cog_prefab, parts: anytype) ?c.cog_entity {
    var given: GivenComponents(@TypeOf(parts)) = undefined;
    given.fill("instantiatePrefab", ecs, parts);
    var root: c.cog_entity = .{};
    const is_made = ecs.command_buffer_instantiate_prefab(buffer, &.{
        .prefab = prefab,
        .count = 1,
        .components = &given.components,
        .values = &given.values,
        .component_count = parts.len,
        .roots = &root,
    });
    return if (is_made) root else null;
}

/// Pairs of a component and its value, of the type `Parts`, as cog's commands take them, once `fill` has run.
fn GivenComponents(comptime Parts: type) type {
    const Pairs = @typeInfo(Parts).@"struct".field_types;
    const Values = types: {
        var types: [Pairs.len]type = undefined;
        for (&types, Pairs) |*Value, Pair| Value.* = @typeInfo(Pair).@"struct".field_types[1];
        break :types types;
    };
    return struct {
        /// A value known at compile time has no address, so each is stored first.
        stored: @Tuple(&Values),
        components: [Pairs.len]c.cog_component,
        values: [Pairs.len]?*const anyopaque, // into stored

        fn fill(given: *@This(), comptime caller: []const u8, ecs: *const Api(c.cog_ecs_api), parts: Parts) void {
            inline for (parts, 0..) |part, i| {
                var size: u32 = undefined;
                if (ecs.component_info(part[0], null, &size) and size != @sizeOf(Values[i]))
                    @panic(caller ++ ": a value's size is not its component's: " ++ @typeName(Values[i]));
                given.stored[i] = part[1];
                given.components[i] = part[0];
                given.values[i] = &given.stored[i];
            }
        }
    };
}

/// Describes a component from its struct, so that files and saves hold it, an agent's tools show it and a prefab's
/// copies have its entities as their own: `_ = cog.describeComponent(ecs, component, Turret, .{})`. False where
/// `ecs.component_describe` refuses it, logged. It panics where the struct's size is not the component's. A tag is
/// described from `void`.
///
/// The struct is `extern`, laid out as C's are, and a field's default is the component's, zero where it has none. Its
/// type tells what it is: a number, a `bool`, a type of cog's, another extern struct, or an array of any of them, and
///   - an enum, by its names. One a file may give a number that has no name is `enum(u32) { ..., _ }`;
///   - a `packed struct(u32)`, whose `bool` fields are bits by their names, and the rest are bits with none;
///   - `?[*:0]const u8`, a string shared by all that hold it, and `?[*:0]u8`, one of the entity's own
///     (`COG_FIELD_STRING_REF` and `COG_FIELD_STRING_COPY` in cog/plugins/ecs.h).
/// `options` tells what it cannot (`DescribeOptions`). A field of another type is a compile error unless it is skipped,
/// a voice's handle, a pointer or an array of arrays among them. An enum of C's is an integer here, with no names.
pub fn describeComponent(ecs: *const Api(c.cog_ecs_api), component: c.cog_component, comptime T: type, comptime options: DescribeOptions) bool {
    var size: u32 = undefined;
    if (ecs.component_info(component, null, &size) and size != @sizeOf(T))
        @panic("describeComponent: the struct's size is not its component's: " ++ @typeName(T));
    const kept = struct { // cog keeps the pointers
        const desc = makeDesc(T, options);
    };
    return ecs.component_describe(component, &kept.desc);
}

/// What a struct's types do not tell of its fields, which are named as in it, one inside a nested struct by its path,
/// "track.start". A name that is no field's is a compile error.
const DescribeOptions = struct {
    /// The entity that is the parent of the one that has the component. scene's `cog_node` has the process's one, so
    /// only a game without scene names its own.
    parent: ?[]const u8 = null,
    /// The entity that is the next one below the same parent, by which a world's save keeps the order. It stands in the
    /// component that has the parent, and is inspected without being named there.
    next_sibling: ?[]const u8 = null,
    /// For an agent's tools alone, in no file or save.
    inspected: []const []const u8 = &.{},
    /// Left out: cog knows nothing of them.
    skipped: []const []const u8 = &.{},
    /// An `f32` that ecs fills with the world's time as the component comes onto an entity.
    spawn_times: []const []const u8 = &.{},
    /// The handle of a resource whose type is not cog's, or of one with a form, by which a file writes it in place.
    resources: []const Resource = &.{},

    const Resource = struct { field: []const u8, form: ?*const c.cog_resource_form = null };
};

fn makeDesc(comptime T: type, comptime options: DescribeOptions) c.cog_component_desc {
    @setEvalBranchQuota(1_000_000); // each option is looked for in each field
    if (T == void) return .{};
    if (@typeInfo(T) != .@"struct" or @typeInfo(T).@"struct".layout != .@"extern")
        @compileError(@typeName(T) ++ " is not laid out as C's structs are: declare it an extern struct");
    if (isHandle(T)) @compileError(@typeName(T) ++ " is a handle by itself: make the component a struct that has it");
    for (options.inspected) |name| checkField(T, name);
    if (options.parent) |name| checkField(T, name);
    if (options.next_sibling) |name| checkField(T, name);
    for (options.skipped ++ options.spawn_times) |path| checkPath(T, path);
    for (options.resources) |resource| checkPath(T, resource.field);

    const fields = makeFields(T, "", options, false);
    const inspected = makeFields(T, "", options, true);
    const default_value = makeDefault(T, @typeName(T));
    return .{
        .fields = fields.ptr,
        .field_count = fields.len,
        .inspected = inspected.ptr,
        .inspected_count = inspected.len,
        .default_value = &default_value,
    };
}

/// Fails the compile unless `name` names a field of `T` itself.
fn checkField(comptime T: type, comptime name: []const u8) void {
    if (!@hasField(T, name)) @compileError(@typeName(T) ++ " has no field " ++ name);
}

/// Fails the compile unless `path` names a field of `T`, or of a struct inside it.
fn checkPath(comptime T: type, comptime path: []const u8) void {
    var Struct = T;
    var names = std.mem.splitScalar(u8, path, '.');
    while (names.next()) |name| {
        if (@typeInfo(Struct) != .@"struct" or !@hasField(Struct, name)) @compileError(@typeName(T) ++ " has no field " ++ path);
        Struct = @FieldType(Struct, name);
        if (@typeInfo(Struct) == .array) Struct = @typeInfo(Struct).array.child;
    }
}

/// The table of `T`'s fields, `parent_path` before their names in the options: the inspected ones, or the rest.
fn makeFields(comptime T: type, comptime parent_path: []const u8, comptime options: DescribeOptions, comptime is_inspected: bool) []const c.cog_field {
    const info = @typeInfo(T).@"struct";
    var fields: []const c.cog_field = &.{};
    for (info.field_names, info.field_types) |name, Field| {
        const path = parent_path ++ name;
        if (hasName(options.skipped, path)) continue;
        // A nested struct's fields are all in the table their struct is.
        const is_next_sibling = if (options.next_sibling) |next| std.mem.eql(u8, next, path) else false;
        if (parent_path.len == 0 and (is_next_sibling or hasName(options.inspected, path)) != is_inspected) continue;
        var field = makeField(Field, path, @typeName(T) ++ "." ++ name, options);
        field.name = name;
        field.offset = @offsetOf(T, name);
        if (options.parent) |parent| field.is_parent = std.mem.eql(u8, parent, path);
        field.is_next_sibling = is_next_sibling;
        if (field.is_parent and Field != c.cog_entity) @compileError(@typeName(T) ++ "." ++ name ++ " is not one entity, as the parent is");
        if (is_next_sibling and Field != c.cog_entity) @compileError(@typeName(T) ++ "." ++ name ++ " is not one entity, as the next sibling is");
        fields = fields ++ .{field};
    }
    return fields;
}

fn hasName(comptime names: []const []const u8, comptime name: []const u8) bool {
    for (names) |each| if (std.mem.eql(u8, each, name)) return true;
    return false;
}

/// The types that tell a field's kind by themselves.
const plain_kinds = .{
    .{ f32, c.COG_FIELD_KIND_FLOAT },               .{ f64, c.COG_FIELD_KIND_DOUBLE },
    .{ bool, c.COG_FIELD_KIND_BOOL },               .{ c.cog_vec2, c.COG_FIELD_KIND_VEC2 },
    .{ c.cog_vec3, c.COG_FIELD_KIND_VEC3 },         .{ c.cog_vec4, c.COG_FIELD_KIND_VEC4 },
    .{ c.cog_quat, c.COG_FIELD_KIND_QUAT },         .{ c.cog_mat4, c.COG_FIELD_KIND_MAT4 },
    .{ c.cog_rect, c.COG_FIELD_KIND_RECT },         .{ c.cog_insets, c.COG_FIELD_KIND_INSETS },
    .{ c.cog_color, c.COG_FIELD_KIND_COLOR },       .{ c.cog_entity, c.COG_FIELD_KIND_ENTITY },
    .{ c.cog_prefab, c.COG_FIELD_KIND_PREFAB },     .{ ?[*:0]const u8, c.COG_FIELD_KIND_STRING_REF },
    .{ [*c]const u8, c.COG_FIELD_KIND_STRING_REF }, .{ ?[*:0]u8, c.COG_FIELD_KIND_STRING_COPY },
    .{ [*c]u8, c.COG_FIELD_KIND_STRING_COPY },
};

/// A field's row but for what its place gives: its name, its offset and whether it is the parent or the next sibling.
/// `title` names it in a compile error.
fn makeField(comptime Field: type, comptime path: []const u8, comptime title: []const u8, comptime options: DescribeOptions) c.cog_field {
    const Item, const count = switch (@typeInfo(Field)) {
        .array => |array| .{ array.child, array.len },
        else => .{ Field, 1 },
    };
    var field: c.cog_field = .{ .size = @sizeOf(Item), .count = count };
    if (hasName(options.spawn_times, path)) {
        if (Item != f32) @compileError(title ++ " is not an f32, as a spawn time is");
        field.kind = c.COG_FIELD_KIND_SPAWN_TIME;
        return field;
    }
    for (options.resources) |resource| {
        if (!std.mem.eql(u8, resource.field, path)) continue;
        if (!isHandle(Item) or Item == c.cog_prefab) @compileError(title ++ " is no resource's handle, a struct of one u64, id");
        field.kind = c.COG_FIELD_KIND_RESOURCE;
        field.form = resource.form;
        return field;
    }
    for (plain_kinds) |plain| if (Item == plain[0]) {
        field.kind = plain[1];
        return field;
    };
    switch (@typeInfo(Item)) {
        .int => |int| if (getIntegerKind(int)) |kind| {
            field.kind = kind;
            return field;
        },
        .@"enum" => |info| if (@sizeOf(Item) <= 8) {
            field.kind = c.COG_FIELD_KIND_ENUM;
            setNames(&field, info.field_names, info.field_values);
            return field;
        },
        .@"struct" => |info| if (info.layout == .@"packed" and @sizeOf(Item) <= 8) {
            field.kind = c.COG_FIELD_KIND_BITS;
            var names: []const [:0]const u8 = &.{};
            var bits: []const comptime_int = &.{};
            for (info.field_names, info.field_types) |name, Bit| if (Bit == bool) {
                names = names ++ .{name};
                bits = bits ++ .{@bitOffsetOf(Item, name)};
            };
            setNames(&field, names, bits);
            return field;
        } else if (info.layout == .@"extern" and isHandle(Item)) {
            if (!isResource(Item)) @compileError(title ++ " is a handle, but of no resource of cog's: name it in the options' resources or skipped");
            field.kind = c.COG_FIELD_KIND_RESOURCE;
            return field;
        } else if (info.layout == .@"extern" and @sizeOf(Item) > 0) {
            field.kind = c.COG_FIELD_KIND_STRUCT;
            const nested = makeFields(Item, path ++ ".", options, false);
            field.fields = nested.ptr;
            field.field_count = nested.len;
            return field;
        },
        else => {},
    }
    @compileError(title ++ " cannot be described, being of type " ++ @typeName(Field) ++ ": name it in the options' skipped");
}

fn getIntegerKind(comptime int: std.lang.Type.Int) ?u8 {
    const is_signed = int.signedness == .signed;
    return switch (int.bits) {
        8 => if (is_signed) c.COG_FIELD_KIND_INT8 else c.COG_FIELD_KIND_UINT8,
        16 => if (is_signed) c.COG_FIELD_KIND_INT16 else c.COG_FIELD_KIND_UINT16,
        32 => if (is_signed) c.COG_FIELD_KIND_INT32 else c.COG_FIELD_KIND_UINT32,
        64 => if (is_signed) c.COG_FIELD_KIND_INT64 else c.COG_FIELD_KIND_UINT64,
        else => null,
    };
}

/// Gives a row the names of values, an enum's or bits', in a table that begins at 0. Those below 0 or past 1023 get
/// none, and are written as their numbers, so that no value makes a table of millions.
fn setNames(comptime field: *c.cog_field, comptime names: []const [:0]const u8, comptime values: []const comptime_int) void {
    var count = 0;
    for (values) |value| if (value >= 0 and value <= 1023) {
        count = @max(count, value + 1);
    };
    var filled: [count][*c]const u8 = @splat(null);
    for (names, values) |name, value| if (value >= 0 and value < count) {
        filled[value] = name;
    };
    const table = filled;
    field.names = &table;
    field.name_count = table.len;
}

/// Whether a type is a handle, as every one of cog's is: a struct of one `u64`, `id`.
fn isHandle(comptime T: type) bool {
    if (@typeInfo(T) != .@"struct") return false;
    const info = @typeInfo(T).@"struct";
    return info.field_names.len == 1 and std.mem.eql(u8, info.field_names[0], "id") and info.field_types[0] == u64;
}

/// Whether a handle's type is a resource's of cog's: one a function of an api creates into a `cog_resource`, as
/// `gfx.sprite_get`'s is by `gfx.atlas_insert`. A voice's is created into none.
fn isResource(comptime Handle: type) bool {
    @setEvalBranchQuota(10_000_000); // every function of every api
    if (Handle == c.cog_resource) return true;
    for (@typeInfo(c).@"struct".decl_names) |name| {
        if (!std.mem.startsWith(u8, name, "cog_") or !std.mem.endsWith(u8, name, "_api")) continue;
        for (@typeInfo(Api(@field(c, name))).@"struct".field_types) |Function| {
            const function = @typeInfo(@typeInfo(Function).pointer.child).@"fn";
            if (function.return_type == Handle and function.param_types.len > 0 and function.param_types[0] == c.cog_resource) return true;
        }
    }
    return false;
}

/// A value of the defaults of its struct's fields, and of the structs' inside it, zero where there is none.
fn makeDefault(comptime T: type, comptime title: []const u8) T {
    switch (@typeInfo(T)) {
        .@"struct" => |info| {
            var value: T = undefined;
            for (info.field_names, info.field_types, info.field_attrs) |name, Field, attributes|
                @field(value, name) = attributes.defaultValue(Field) orelse makeDefault(Field, title ++ "." ++ name);
            return value;
        },
        .array => |array| return @splat(makeDefault(array.child, title)),
        .@"enum" => |info| if (info.mode == .exhaustive and std.mem.findScalar(comptime_int, info.field_values, 0) == null)
            @compileError(title ++ " needs a default, since none of its enum's values is 0"),
        .pointer => |pointer| if (pointer.size != .c and !pointer.attrs.@"allowzero")
            @compileError(title ++ " needs a default, since a pointer that is not optional is never null"),
        else => {},
    }
    return std.mem.zeroes(T);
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

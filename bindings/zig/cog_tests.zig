//! The binding's tests (architecture.md, Testing), built as a game's source is and run by cog's own harness, tests/test.h,
//! so on every system it runs on. Each runs in a child process of its own, over the headless implementations, with no
//! window. exportMain's is a program of its own, main_test.zig.
//!
//! A test is named for the declaration of the binding it covers, `<name>_...`, and one with no test does not compile, so
//! `zig build check-headers`, which compiles this file for every target, compiles all of the binding.

const std = @import("std");
const cog = @import("cog");
const c = cog.c;

pub const panic = cog.panic;
pub const std_options: std.Options = .{ .logFn = cog.log, .log_level = .debug };

const Test = struct {
    name: [:0]const u8,
    /// What the child runs once the headless implementations are registered.
    body: fn () CheckError!void,
    /// All the child writes.
    output: [:0]const u8 = "",
    is_aborted: bool = false,
    /// Whether the child registers nothing before its body.
    is_empty: bool = false,
};

const tests = [_]Test{
    .{ .name = "Api_has_no_function_that_may_be_null", .body = checkApiTypes },
    .{ .name = "getApi_gives_every_api", .body = getEveryApi },
    .{ .name = "getApi_panics_naming_an_api_not_registered", .body = getMissingApi, .output = "FATAL: no ui api is registered\n", .is_aborted = true, .is_empty = true },
    .{ .name = "getApi_panics_with_no_core_to_log_through", .body = getMissingCore, .output = "FATAL: no core api is registered\n", .is_aborted = true, .is_empty = true },
    .{ .name = "makeBytes_gives_what_a_pointer_or_a_slice_points_at", .body = makeEachBytes },
    .{ .name = "getSlice_gives_an_array_and_its_count_or_nothing_for_null", .body = getEachSlice },
    .{ .name = "getColumn_gives_each_terms_rows_or_nothing", .body = getColumns },
    .{ .name = "getIds_gives_the_rows_entities", .body = getRowIds },
    .{ .name = "createEntity_takes_values_known_at_compile_time_and_at_run_time", .body = createEntities },
    .{ .name = "createEntity_panics_on_a_value_of_another_size", .body = createWrongEntity, .output = "FATAL: createEntity: a value's size is not its component's: u64\n", .is_aborted = true },
    .{ .name = "makeCallback_gives_the_payload_typed_and_the_rest_as_it_is", .body = callEachCallback },
    .{ .name = "panic_logs_the_message_as_it_is_and_ends_the_process", .body = panicWithPercent, .output = "FATAL: 100%s of it\n", .is_aborted = true },
    .{ .name = "log_writes_each_level_and_scope_through_cog", .body = logEachLevel, .output = "ERROR: one 1\nWARN: two\nINFO: game: three\nDEBUG: 100%s\n" },
    .{ .name = "log_cuts_a_message_too_long", .body = logLongMessage },
};

comptime {
    for (@typeInfo(cog).@"struct".decl_names) |name| {
        // The translation, compiled by check-headers itself, and exportMain, main_test.zig's.
        if (std.mem.eql(u8, name, "c") or std.mem.eql(u8, name, "exportMain")) continue;
        for (tests) |each| {
            if (std.mem.startsWith(u8, each.name, name ++ "_")) break;
        } else @compileError("cog." ++ name ++ " has no test in cog_tests.zig");
    }
}

// The harness's, in C: tests/test.h's struct test and what its macros call, and tests/zig/zig_tests.c's.

const HarnessTest = extern struct {
    name: [*:0]const u8,
    run: *const fn () callconv(.c) void,
    next: ?*HarnessTest = null,
};

extern fn test_register(registered: *HarnessTest) void;
extern fn test_register_child(child: *HarnessTest) void;
extern fn test_register_headless() void;
extern fn test_check(is_ok: bool, file: [*:0]const u8, line: c_int, expression: [*:0]const u8) bool;
extern fn zig_test_run_child(name: [*:0]const u8, output: [*:0]const u8, is_aborted: bool) void;

export fn zig_tests_register() void {
    inline for (tests) |each| {
        const registered = struct {
            var parent: HarnessTest = .{ .name = each.name, .run = runParent };
            var child: HarnessTest = .{ .name = each.name, .run = runChild };

            fn runParent() callconv(.c) void {
                zig_test_run_child(each.name, each.output, each.is_aborted);
            }

            fn runChild() callconv(.c) void {
                if (!each.is_empty) test_register_headless();
                each.body() catch {}; // the harness has the failure
            }
        };
        test_register(&registered.parent);
        test_register_child(&registered.child);
    }
}

const CheckError = error{CheckFailed};

/// Fails the test at `source`, `@src()`, unless `expected`, taken as `actual`'s type, equals it.
fn checkEqual(source: std.lang.SourceLocation, expected: anytype, actual: anytype) CheckError!void {
    const expected_value: @TypeOf(actual) = expected;
    if (!test_check(std.meta.eql(expected_value, actual), source.file, @intCast(source.line), "the values are equal")) return error.CheckFailed;
}

/// Fails the test unless the two slices hold equal items.
fn checkEqualItems(source: std.lang.SourceLocation, comptime T: type, expected: []const T, actual: []const T) CheckError!void {
    try checkEqual(source, expected.len, actual.len);
    for (expected, actual) |expected_item, actual_item| try checkEqual(source, expected_item, actual_item);
}

/// The name of every api cog.h has, as getApi takes it: that of each `COG_<NAME>_API_VERSION`.
const api_names = names: {
    @setEvalBranchQuota(1_000_000);
    const suffix = "_API_VERSION";
    var names: []const []const u8 = &.{};
    for (@typeInfo(c).@"struct".decl_names) |name| {
        if (!std.mem.startsWith(u8, name, "COG_") or !std.mem.endsWith(u8, name, suffix)) continue;
        var lower: [name.len - "COG_".len - suffix.len]u8 = undefined;
        _ = std.ascii.lowerString(&lower, name["COG_".len .. name.len - suffix.len]);
        const lowered = lower;
        names = names ++ .{&lowered};
    }
    if (names.len == 0) @compileError("cog.h has no COG_<NAME>_API_VERSION");
    break :names names;
};

fn checkApiTypes() CheckError!void {
    @setEvalBranchQuota(100_000); // every function of every api
    inline for (api_names) |name| {
        const Table = @field(c, "cog_" ++ name ++ "_api");
        try checkEqual(@src(), @sizeOf(Table), @sizeOf(cog.Api(Table)));
        inline for (@typeInfo(Table).@"struct".field_names, @typeInfo(cog.Api(Table)).@"struct".field_types) |field, Function| {
            try checkEqual(@src(), @offsetOf(Table, field), @offsetOf(cog.Api(Table), field));
            comptime std.debug.assert(@typeInfo(Function) == .pointer);
        }
    }
}

fn getEveryApi() CheckError!void {
    // MCP's, which no composition registers for a game. On the web that warns that no agent can attach.
    cog.getApi("core").set_log_level(c.COG_LOG_ERROR);
    c.cog_mcp_builtin_register(0, "test", null);
    inline for (api_names) |name|
        try checkEqual(@src(), @intFromPtr(@field(c, "cog_" ++ name ++ "_api_get")()), @intFromPtr(cog.getApi(name)));
}

fn getMissingApi() CheckError!void {
    c.cog_core_builtin_register();
    _ = cog.getApi("ui");
}

fn getMissingCore() CheckError!void {
    _ = cog.getApi("core");
}

fn makeEachBytes() CheckError!void {
    const number: u32 = 7;
    const numbers = [_]u16{ 1, 2, 3 };
    const rows = [_][2]u8{ .{ 1, 2 }, .{ 3, 4 } };
    const slice: []const u16 = numbers[1..];
    const text = "ab";
    const cases = [_]struct { c.cog_bytes, *const anyopaque, usize }{
        .{ cog.makeBytes(&number), &number, 4 },
        .{ cog.makeBytes(&numbers), &numbers, 6 },
        .{ cog.makeBytes(&rows), &rows, 4 },
        .{ cog.makeBytes(slice), &numbers[1], 4 },
        .{ cog.makeBytes(text), text, 2 },
    };
    for (cases) |case| {
        const bytes, const pointer, const size = case;
        try checkEqual(@src(), @intFromPtr(pointer), @intFromPtr(bytes.ptr));
        try checkEqual(@src(), size, bytes.size);
    }
    try checkEqual(@src(), 0, cog.makeBytes(slice[0..0]).size);
}

/// A world of three entities, the first two with a mass alone and the last with a mass, a speed and a tag, and a query of
/// all of them, the speed optional.
const World = struct {
    ecs: *const cog.Api(c.cog_ecs_api),
    world: c.cog_world,
    mass: c.cog_component,
    speed: c.cog_component,
    entities: [3]c.cog_entity,
    query: c.cog_query,

    const Speed = extern struct { x: f32, y: f32 };

    fn make() World {
        const ecs = cog.getApi("ecs");
        const world = ecs.world_create();
        const mass = ecs.component_register("mass", @sizeOf(u32));
        const speed = ecs.component_register("speed", @sizeOf(Speed));
        const tag = ecs.component_register("tag", 0);
        const buffer = ecs.world_get_command_buffer(world);
        var runtime_mass: u32 = 2;
        _ = &runtime_mass;
        const entities: [3]c.cog_entity = .{
            cog.createEntity(ecs, buffer, .{.{ mass, @as(u32, 1) }}),
            cog.createEntity(ecs, buffer, .{.{ mass, runtime_mass }}),
            cog.createEntity(ecs, buffer, .{ .{ mass, runtime_mass + 1 }, .{ speed, Speed{ .x = 4, .y = 5 } }, .{ tag, {} } }),
        };
        ecs.world_submit(world, buffer);
        _ = ecs.world_drain_buffers(world);
        const terms = [_]c.cog_term{ .{ .component = mass }, .{ .component = speed, .flags = c.COG_TERM_OPTIONAL } };
        return .{ .ecs = ecs, .world = world, .mass = mass, .speed = speed, .entities = entities, .query = ecs.query_create(world, &terms, terms.len) };
    }

    fn readComponent(world: World, comptime T: type, entity: c.cog_entity, component: c.cog_component) ?T {
        const value = world.ecs.entity_read(world.world, entity, component) orelse return null;
        return @as(*const T, @ptrCast(@alignCast(value))).*;
    }
};

fn getEachSlice() CheckError!void {
    const world: World = .make();
    const chunks = cog.getSlice(world.ecs.query_chunks, .{world.query});
    comptime std.debug.assert(@TypeOf(chunks) == []c.cog_chunk);
    try checkEqual(@src(), 2, chunks.len);
    // A query no chunk matches, and a list of a type cog gives const: both NULL.
    const none = world.ecs.query_create(world.world, &[_]c.cog_term{.{ .component = world.ecs.component_register("none", 4) }}, 1);
    try checkEqual(@src(), 0, cog.getSlice(world.ecs.query_chunks, .{none}).len);
    const touches = cog.getSlice(cog.getApi("platform").get_touches, .{});
    comptime std.debug.assert(@TypeOf(touches) == []const c.cog_touch);
    try checkEqual(@src(), 0, touches.len);
}

fn getColumns() CheckError!void {
    const world: World = .make();
    for (cog.getSlice(world.ecs.query_chunks, .{world.query})) |*chunk| {
        const has_speed = chunk.count == 1;
        try checkEqualItems(@src(), u32, if (has_speed) &.{3} else &.{ 1, 2 }, cog.getColumn(u32, chunk, 0));
        try checkEqualItems(@src(), World.Speed, if (has_speed) &.{.{ .x = 4, .y = 5 }} else &.{}, cog.getColumn(World.Speed, chunk, 1));
        for (cog.getColumn(u32, chunk, 0)) |*mass| mass.* += 10; // the chunk's own rows, not a copy
    }
    try checkEqual(@src(), 11, world.readComponent(u32, world.entities[0], world.mass));
}

fn getRowIds() CheckError!void {
    const world: World = .make();
    for (cog.getSlice(world.ecs.query_chunks, .{world.query})) |*chunk|
        try checkEqualItems(@src(), c.cog_entity, if (chunk.count == 1) world.entities[2..] else world.entities[0..2], cog.getIds(chunk));
}

fn createEntities() CheckError!void {
    const world: World = .make();
    for (world.entities, [_]u32{ 1, 2, 3 }) |entity, mass| try checkEqual(@src(), mass, world.readComponent(u32, entity, world.mass));
    try checkEqual(@src(), World.Speed{ .x = 4, .y = 5 }, world.readComponent(World.Speed, world.entities[2], world.speed));
}

fn createWrongEntity() CheckError!void {
    const world: World = .make();
    _ = cog.createEntity(world.ecs, world.ecs.world_get_command_buffer(world.world), .{.{ world.mass, @as(u64, 1) }});
}

/// A game's own type, as its callbacks take it, and what each was called with.
const Payload = struct {
    updates: u32 = 0,
    items: std.atomic.Value(u32) = .init(0),
    slot: u32 = 0,
    is_connected: bool = false,
    size: c.cog_size = .{},

    fn update(payload: *Payload) void {
        payload.updates += 1;
    }

    fn finishItem(payload: *Payload, index: u32) bool {
        _ = payload.items.fetchAdd(index + 1, .monotonic);
        return true;
    }

    fn noteGamepad(payload: *Payload, slot: u32, is_connected: bool) void {
        payload.slot = slot;
        payload.is_connected = is_connected;
    }

    fn halve(payload: *Payload, pixels: [*c]const u8, size: c.cog_size, out_size: [*c]c.cog_size) ?*anyopaque {
        payload.size = size;
        out_size.* = .{ .w = @divExact(size.w, 2), .h = @divExact(size.h, 2) };
        return @constCast(pixels);
    }

    fn load(payload: ?*Payload, _: c.cog_resource, id: [*c]const u8, file: c.cog_bytes, traits: c.cog_bytes, is_reload: bool) void {
        if (payload) |own| own.updates += id[0] + @as(u32, @intCast(file.size + traits.size)) + @intFromBool(is_reload);
    }

    fn addAll(payload: *const Payload, a: u32, b: u32, d: u32, e: u32, f: u32) u32 {
        return payload.slot + a + b * 2 + d * 3 + e * 4 + f * 5;
    }
};

fn callEachCallback() CheckError!void {
    var payload: Payload = .{};
    const update: c.cog_update_fn = cog.makeCallback(Payload.update);
    update.?(&payload);
    try checkEqual(@src(), 1, payload.updates);

    // cog's own calls, their result read.
    const core = cog.getApi("core");
    core.job_wait(core.job_run(cog.makeCallback(Payload.finishItem), &payload, 3, c.COG_JOB_HIGH));
    try checkEqual(@src(), 6, payload.items.load(.monotonic));

    const connect: c.cog_gamepad_fn = cog.makeCallback(Payload.noteGamepad);
    connect.?(&payload, 3, true);
    try checkEqual(@src(), .{ 3, true }, .{ payload.slot, payload.is_connected });

    const transform: c.cog_gfx_image_transform_fn = cog.makeCallback(Payload.halve);
    const pixels = [_]u8{0};
    var size: c.cog_size = .{};
    try checkEqual(@src(), @intFromPtr(&pixels), @intFromPtr(transform.?(&payload, &pixels, .{ .w = 4, .h = 2 }, &size)));
    try checkEqual(@src(), c.cog_size{ .w = 2, .h = 1 }, size);
    try checkEqual(@src(), c.cog_size{ .w = 4, .h = 2 }, payload.size);

    const load: c.cog_resource_loader_fn = cog.makeCallback(Payload.load);
    load.?(&payload, .{}, "\x02", cog.makeBytes("ab"), cog.makeBytes("c"), true);
    load.?(null, .{}, "\x02", cog.makeBytes("ab"), .{}, true);
    try checkEqual(@src(), 7, payload.updates);

    // The most arguments a callback may take, more than any of cog's does.
    try checkEqual(@src(), 3 + 1 + 4 + 9 + 16 + 25, cog.makeCallback(Payload.addAll)(&payload, 1, 2, 3, 4, 5));
}

fn panicWithPercent() CheckError!void {
    @panic("100%s of it");
}

fn logEachLevel() CheckError!void {
    std.log.err("one {d}", .{1});
    std.log.warn("two", .{});
    std.log.scoped(.game).info("three", .{});
    std.log.debug("below core's level", .{});
    cog.getApi("core").set_log_level(c.COG_LOG_DEBUG);
    std.log.debug("100%s", .{});
}

fn logLongMessage() CheckError!void {
    const Heard = struct {
        length: usize = 0,

        fn hear(heard: *@This(), _: c.cog_log_level, message: [*c]const u8) void {
            heard.length = std.mem.len(message);
        }
    };
    var heard: Heard = .{};
    cog.getApi("core").on_log(cog.makeCallback(Heard.hear), &heard);
    std.log.err("{s}{d}", .{ @as([2000]u8, @splat('a')), std.math.maxInt(u256) });
    try checkEqual(@src(), true, heard.length > 2000);
}

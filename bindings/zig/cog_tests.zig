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
    .{ .name = "instantiatePrefab_gives_a_copys_root_its_parts_or_null_for_one_not_loaded", .body = instantiatePrefabs },
    .{ .name = "instantiatePrefab_panics_on_a_value_of_another_size", .body = instantiateWrongPrefab, .output = "FATAL: instantiatePrefab: a value's size is not its component's: u64\n", .is_aborted = true },
    .{ .name = "describeComponent_makes_the_table_from_the_struct", .body = describeTurret },
    .{ .name = "describeComponent_takes_the_structs_defaults", .body = describeDefaults },
    .{ .name = "describeComponent_tells_a_parent_a_next_sibling_and_a_tag", .body = describeParent, .is_empty = true },
    .{ .name = "describeComponent_reads_a_component_of_a_file_into_the_struct", .body = readTurret },
    .{ .name = "describeComponent_panics_on_a_struct_of_another_size", .body = describeWrongComponent, .output = "FATAL: describeComponent: the struct's size is not its component's: cog_tests.World.Speed\n", .is_aborted = true },
    .{ .name = "c_writes_a_world_and_reads_it_back_or_refuses_one_cut_off", .body = saveWorld, .output = "ERROR: cog_world_read_json: line 1: expected , or ]\n" },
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
    // And skeletal_anim's, a 3D game's alone.
    c.cog_plugin_register_builtins_3d();
    // And terrain's, which a game registers by its own call.
    c.cog_terrain_builtin_register();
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

fn instantiatePrefabs() CheckError!void {
    const world: World = .make();
    const ecs = world.ecs;
    const recording = ecs.prefab_get_command_buffer();
    const root = cog.createEntity(ecs, recording, .{ .{ world.mass, @as(u32, 7) }, .{ world.speed, World.Speed{ .x = 1, .y = 2 } } });
    const prefab = ecs.prefab_create(cog.getApi("core").new_resource_id(), recording, root);

    const buffer = ecs.world_get_command_buffer(world.world);
    var runtime_mass: u32 = 8;
    _ = &runtime_mass;
    const plain = cog.instantiatePrefab(ecs, buffer, prefab, .{}).?;
    const given = cog.instantiatePrefab(ecs, buffer, prefab, .{.{ world.mass, runtime_mass }}).?;
    try checkEqual(@src(), null, cog.instantiatePrefab(ecs, buffer, .{}, .{.{ world.mass, runtime_mass }}));
    ecs.world_submit(world.world, buffer);
    _ = ecs.world_drain_buffers(world.world);
    try checkEqual(@src(), 7, world.readComponent(u32, plain, world.mass));
    try checkEqual(@src(), 8, world.readComponent(u32, given, world.mass));
    try checkEqual(@src(), World.Speed{ .x = 1, .y = 2 }, world.readComponent(World.Speed, given, world.speed));
}

fn instantiateWrongPrefab() CheckError!void {
    const world: World = .make();
    _ = cog.instantiatePrefab(world.ecs, world.ecs.world_get_command_buffer(world.world), .{}, .{.{ world.mass, @as(u64, 1) }});
}

/// A field of each kind, and of each way to tell one.
const Turret = extern struct {
    const Aim = enum(i16) { nearest, weakest = 2, none = -1, _ };
    const Targets = packed struct(u32) { ground: bool = true, armour: u3 = 0, air: bool = false, rest: u27 = 0 };
    const Barrel = extern struct {
        length: f32 = 2,
        heat: f32 = 0,
        placed: f32 = 0,
        tip: c.cog_entity = .{},
    };
    /// A resource of a plugin's own.
    const Model = extern struct { id: u64 = 0 };

    hits: u8,
    aim: Aim = .weakest,
    range: f64 = 4,
    targets: Targets = .{},
    muzzles: [2]c.cog_vec2,
    barrels: [3]Barrel,
    tint: c.cog_color = .{ .r = 255, .a = 255 },
    target: c.cog_entity,
    shot: c.cog_sound,
    label: c.cog_gfx_text,
    bullet: c.cog_prefab,
    model: Model,
    title: ?[*:0]const u8 = "turret",
    owner: ?[*:0]u8,
    voice: c.cog_voice,
    heat: f32,
};

const text_form: c.cog_resource_form = .{ .label = "text", .size = 1, .make = makeNoText, .read = readNoText };

fn makeNoText(_: ?*anyopaque, _: c.cog_resource, _: ?*const anyopaque) callconv(.c) bool {
    return false;
}

fn readNoText(_: ?*anyopaque, _: u64, _: ?*anyopaque) callconv(.c) bool {
    return false;
}

/// Registers the turret, describes it, and gives its id and what ecs has of it.
fn registerTurret(ecs: *const cog.Api(c.cog_ecs_api)) CheckError!struct { c.cog_component, c.cog_component_desc } {
    const component = ecs.component_register("turret", @sizeOf(Turret));
    try checkEqual(@src(), true, cog.describeComponent(ecs, component, Turret, .{
        .inspected = &.{"heat"},
        .skipped = &.{ "voice", "barrels.heat" },
        .spawn_times = &.{"barrels.placed"},
        .resources = &.{ .{ .field = "label", .form = &text_form }, .{ .field = "model" } },
    }));
    var desc: c.cog_component_desc = undefined;
    try checkEqual(@src(), true, ecs.component_get_desc(component, &desc));
    return .{ component, desc };
}

fn checkFields(source: std.lang.SourceLocation, comptime T: type, fields: []const c.cog_field, comptime expected: anytype) CheckError!void {
    try checkEqual(source, expected.len, fields.len);
    inline for (expected, 0..) |row, i| {
        const name, const kind, const count = row;
        try checkEqual(source, true, std.mem.eql(u8, name, std.mem.span(fields[i].name)));
        try checkEqual(source, @offsetOf(T, name), @as(usize, fields[i].offset));
        try checkEqual(source, @sizeOf(@FieldType(T, name)), @as(usize, fields[i].size) * count);
        try checkEqual(source, count, fields[i].count);
        try checkEqual(source, @as(u8, kind), fields[i].kind);
        try checkEqual(source, false, fields[i].is_parent);
    }
}

/// `expected` holds null for a value or a bit with no name.
fn checkNames(source: std.lang.SourceLocation, field: c.cog_field, expected: []const ?[]const u8) CheckError!void {
    try checkEqual(source, expected.len, @as(usize, field.name_count));
    for (expected, field.names[0..field.name_count]) |expected_name, name| {
        try checkEqual(source, expected_name == null, name == null);
        if (expected_name) |given| try checkEqual(source, true, std.mem.eql(u8, given, std.mem.span(name)));
    }
}

fn describeTurret() CheckError!void {
    _, const desc = try registerTurret(cog.getApi("ecs"));
    const fields = desc.fields[0..desc.field_count];
    try checkFields(@src(), Turret, fields, .{
        .{ "hits", c.COG_FIELD_KIND_UINT8, 1 },
        .{ "aim", c.COG_FIELD_KIND_ENUM, 1 },
        .{ "range", c.COG_FIELD_KIND_DOUBLE, 1 },
        .{ "targets", c.COG_FIELD_KIND_BITS, 1 },
        .{ "muzzles", c.COG_FIELD_KIND_VEC2, 2 },
        .{ "barrels", c.COG_FIELD_KIND_STRUCT, 3 },
        .{ "tint", c.COG_FIELD_KIND_COLOR, 1 },
        .{ "target", c.COG_FIELD_KIND_ENTITY, 1 },
        .{ "shot", c.COG_FIELD_KIND_RESOURCE, 1 },
        .{ "label", c.COG_FIELD_KIND_RESOURCE, 1 },
        .{ "bullet", c.COG_FIELD_KIND_PREFAB, 1 },
        .{ "model", c.COG_FIELD_KIND_RESOURCE, 1 },
        .{ "title", c.COG_FIELD_KIND_STRING_REF, 1 },
        .{ "owner", c.COG_FIELD_KIND_STRING_COPY, 1 },
    });
    try checkFields(@src(), Turret, desc.inspected[0..desc.inspected_count], .{.{ "heat", c.COG_FIELD_KIND_FLOAT, 1 }});
    try checkFields(@src(), Turret.Barrel, fields[5].fields[0..fields[5].field_count], .{
        .{ "length", c.COG_FIELD_KIND_FLOAT, 1 },
        .{ "placed", c.COG_FIELD_KIND_SPAWN_TIME, 1 },
        .{ "tip", c.COG_FIELD_KIND_ENTITY, 1 },
    });
    try checkNames(@src(), fields[1], &.{ "nearest", null, "weakest" });
    try checkNames(@src(), fields[3], &.{ "ground", null, null, null, "air" });
    try checkEqual(@src(), @intFromPtr(&text_form), @intFromPtr(fields[9].form));
    try checkEqual(@src(), 0, @intFromPtr(fields[8].form));
}

fn describeDefaults() CheckError!void {
    _, const desc = try registerTurret(cog.getApi("ecs"));
    const value = @as(*const Turret, @ptrCast(@alignCast(desc.default_value))).*;
    try checkEqual(@src(), 0, value.hits);
    try checkEqual(@src(), .weakest, value.aim);
    try checkEqual(@src(), 4, value.range);
    try checkEqual(@src(), Turret.Targets{ .ground = true }, value.targets);
    try checkEqual(@src(), c.cog_vec2{}, value.muzzles[1]);
    try checkEqual(@src(), 2, value.barrels[2].length); // the nested struct's own default
    try checkEqual(@src(), c.cog_color{ .r = 255, .a = 255 }, value.tint);
    try checkEqual(@src(), true, std.mem.eql(u8, "turret", std.mem.span(value.title.?)));
    try checkEqual(@src(), null, value.owner);
}

fn describeParent() CheckError!void {
    // With no scene, whose cog_node has the process's one parent.
    c.cog_core_builtin_register();
    c.cog_ecs_builtin_register();
    const ecs = cog.getApi("ecs");
    const Link = extern struct { target: c.cog_entity, parent: c.cog_entity, next: c.cog_entity };
    const link = ecs.component_register("link", @sizeOf(Link));
    try checkEqual(@src(), true, cog.describeComponent(ecs, link, Link, .{ .parent = "parent", .next_sibling = "next" }));
    var desc: c.cog_component_desc = undefined;
    try checkEqual(@src(), true, ecs.component_get_desc(link, &desc));
    try checkEqual(@src(), .{ false, true }, .{ desc.fields[0].is_parent, desc.fields[1].is_parent });
    try checkEqual(@src(), .{ 2, 1 }, .{ desc.field_count, desc.inspected_count });
    try checkEqual(@src(), true, desc.inspected[0].is_next_sibling);

    const tag = ecs.component_register("tag", 0);
    try checkEqual(@src(), true, cog.describeComponent(ecs, tag, void, .{}));
    try checkEqual(@src(), true, ecs.component_get_desc(tag, &desc));
    try checkEqual(@src(), 0, desc.field_count);
}

fn readTurret() CheckError!void {
    const component, const desc = try registerTurret(cog.getApi("ecs"));
    var value = @as(*const Turret, @ptrCast(@alignCast(desc.default_value))).*;
    var in = c.cog_json_open(cog.makeBytes(
        \\{"hits": 3, "aim": -1, "targets": ["air", 2], "muzzles": [[0, 1], [2, 3]], "barrels": [{}, {"length": 5}],
        \\ "tint": "#00ff00", "title": "Tower"}
    ));
    const Reading = struct {
        fn readEntity(_: *u32, _: [*c]c.cog_json) c.cog_entity {
            return .{};
        }

        fn warn(warnings: *u32, _: [*c]c.cog_json, _: [*c]const u8) void {
            warnings.* += 1;
        }
    };
    var warnings: u32 = 0;
    var reading: c.cog_component_reading = .{
        .payload = &warnings,
        .read_entity = cog.makeCallback(Reading.readEntity),
        .warn = cog.makeCallback(Reading.warn),
    };
    try checkEqual(@src(), true, c.cog_component_read_json(component, &in, &value, &reading));
    try checkEqual(@src(), true, c.cog_json_close(&in));
    try checkEqual(@src(), 0, warnings);
    try checkEqual(@src(), 3, value.hits);
    try checkEqual(@src(), .none, value.aim);
    try checkEqual(@src(), 4, value.range);
    try checkEqual(@src(), Turret.Targets{ .ground = false, .armour = 1, .air = true }, value.targets);
    try checkEqual(@src(), c.cog_vec2{ .x = 2, .y = 3 }, value.muzzles[1]);
    try checkEqual(@src(), .{ 2, 5, 2 }, .{ value.barrels[0].length, value.barrels[1].length, value.barrels[2].length });
    try checkEqual(@src(), c.cog_color{ .g = 255, .a = 255 }, value.tint);
    try checkEqual(@src(), true, std.mem.eql(u8, "Tower", std.mem.span(value.title.?)));
}

/// A game's save, its own count beside the world, written and read as a game does, then cut off.
fn saveWorld() CheckError!void {
    const core = cog.getApi("core");
    const ecs = cog.getApi("ecs");
    const Unit = extern struct { target: c.cog_entity = .{}, health: f32 = 100 };
    const unit = ecs.component_register("game.unit", @sizeOf(Unit));
    try checkEqual(@src(), true, cog.describeComponent(ecs, unit, Unit, .{}));
    const unsaved = ecs.component_register("game.unsaved", 0);
    const world = ecs.world_create();
    const buffer = ecs.world_get_command_buffer(world);
    const first = cog.createEntity(ecs, buffer, .{.{ unit, Unit{ .health = 40 } }});
    _ = cog.createEntity(ecs, buffer, .{.{ unit, Unit{ .target = first } }});
    _ = cog.createEntity(ecs, buffer, .{ .{ unit, Unit{} }, .{ unsaved, {} } });
    ecs.world_submit(world, buffer);
    _ = ecs.world_drain_buffers(world);

    var out: c.cog_json_writer = .{};
    c.cog_json_writer_begin_object(&out, null);
    c.cog_json_write_uint64(&out, "score", 120);
    c.cog_world_write_json(&out, "world", world, &.{ .unsaved = unsaved });
    c.cog_json_writer_end_object(&out);
    defer core.free(out.ptr);
    const text = out.ptr[0..out.size]; // for the game's file

    const loaded_world = ecs.world_create();
    const score, const loaded = readSave(text, loaded_world);
    try checkEqual(@src(), 120, score);
    try checkEqual(@src(), true, loaded.state == c.COG_RESOURCE_READY);
    ecs.world_submit(loaded_world, loaded.buffer);
    _ = ecs.world_drain_buffers(loaded_world);
    try checkEqual(@src(), 2, loaded.root_count);
    const roots = loaded.roots[0..loaded.root_count];
    const units = [_]Unit{ .{ .health = 40 }, .{ .target = roots[0] } };
    for (roots, units) |root, expected| {
        const value = ecs.entity_read(loaded_world, root, unit).?;
        try checkEqual(@src(), expected, @as(*const Unit, @ptrCast(@alignCast(value))).*);
    }

    _, const refused = readSave(text[0 .. text.len - 2], loaded_world);
    try checkEqual(@src(), true, refused.state == c.COG_RESOURCE_FAILED);
}

fn readSave(text: []const u8, world: c.cog_world) struct { u64, c.cog_world_recording } {
    var score: u64 = 0;
    var loaded: c.cog_world_recording = .{};
    var name: c.cog_json_string = undefined;
    var in = c.cog_json_open(cog.makeBytes(text));
    c.cog_json_begin_object(&in);
    while (c.cog_json_take_field(&in, &name)) {
        if (c.cog_json_is_equal(name, "score")) {
            score = c.cog_json_read_uint64(&in);
        } else if (c.cog_json_is_equal(name, "world")) {
            loaded = c.cog_world_read_json(world, &in);
        } else c.cog_json_skip(&in);
    }
    return .{ score, loaded };
}

fn describeWrongComponent() CheckError!void {
    const ecs = cog.getApi("ecs");
    _ = cog.describeComponent(ecs, ecs.component_register("small", 4), World.Speed, .{});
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

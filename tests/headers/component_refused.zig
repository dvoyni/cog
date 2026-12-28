//! Components cog.describeComponent refuses as they compile, one build each: `zig build check-headers` names one in
//! the options' `component` and expects its error (build.zig, refused_components).

const std = @import("std");
const cog = @import("cog");
const c = cog.c;

const refused = std.meta.stringToEnum(enum {
    automatic_layout,
    pointer,
    nested_pointer,
    array_of_arrays,
    voice,
    unknown_field,
    parent,
    next_sibling,
    spawn_time,
    resource,
    enum_default,
}, @import("options").component).?;

/// Only the one the options name is compiled.
export fn describeRefused(ecs: *const cog.Api(c.cog_ecs_api)) bool {
    return switch (refused) {
        .automatic_layout => cog.describeComponent(ecs, 1, struct { number: f32 }, .{}),
        .pointer => cog.describeComponent(ecs, 1, extern struct { number: f32, next: ?*u32 }, .{}),
        .nested_pointer => cog.describeComponent(ecs, 1, extern struct { inner: extern struct { next: ?*u32 } }, .{}),
        .array_of_arrays => cog.describeComponent(ecs, 1, extern struct { rows: [2][3]f32 }, .{}),
        .voice => cog.describeComponent(ecs, 1, extern struct { voice: c.cog_voice }, .{}),
        .unknown_field => cog.describeComponent(ecs, 1, extern struct { inner: extern struct { number: f32 } }, .{ .skipped = &.{"inner.nubmer"} }),
        .parent => cog.describeComponent(ecs, 1, extern struct { above: [2]c.cog_entity }, .{ .parent = "above" }),
        .next_sibling => cog.describeComponent(ecs, 1, extern struct { beside: u64 }, .{ .next_sibling = "beside" }),
        .spawn_time => cog.describeComponent(ecs, 1, extern struct { spawned: f64 }, .{ .spawn_times = &.{"spawned"} }),
        .resource => cog.describeComponent(ecs, 1, extern struct { bullet: c.cog_prefab }, .{ .resources = &.{.{ .field = "bullet" }} }),
        .enum_default => cog.describeComponent(ecs, 1, extern struct { aim: enum(u8) { nearest = 1 } }, .{}),
    };
}

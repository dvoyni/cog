//! A game over the binding, for what the binding's other tests cannot call in a program with a main of its own:
//! exportMain. `zig build test` runs it on the host, where it logs two lines and exits with 0, and `zig build check-web`
//! checks that built for the web, in Debug too, its log and its panics import nothing from WASI (architecture.md, Testing).

const std = @import("std");
const cog = @import("cog");
const c = cog.c;

pub const panic = cog.panic;
pub const std_options: std.Options = .{ .logFn = cog.log, .log_level = .debug };
comptime {
    cog.exportMain(start);
}

const Game = struct {
    platform: *const cog.Api(c.cog_platform_api),
    updates: u32 = 0,

    fn update(state: *Game) void {
        state.updates += 1;
        if (state.updates > 1) @panic("an update came after the one that quit");
        std.log.scoped(.game).warn("update {d}", .{state.updates});
        state.platform.quit();
    }
};

// Outlives start: on the web and on iOS the updates come after cog_run has returned.
var game: Game = undefined;

fn start() void {
    c.cog_core_builtin_register();
    c.cog_platform_headless_register();
    game = .{ .platform = cog.getApi("platform") };
    std.log.info("started", .{});
    game.platform.on_update(cog.makeCallback(Game.update), &game);
    c.cog_run();
}

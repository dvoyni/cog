//! Pop, the example of a game in Zig: discs drift about the window, and a click pops one, with a sound. The best score is
//! kept in a save. In it are a component of the game's own, described so that a file may hold it, copies of a prefab,
//! sprites, a text in the scene, a panel with a button, and the files a game ships: hint.txt as it is, and pop.wav and
//! disc.prefab.json in data.pack.

const std = @import("std");
const cog = @import("cog");
const options = @import("options");
const c = cog.c;

pub const panic = cog.panic;
// The level is named, since a release build would drop all but errors.
pub const std_options: std.Options = .{ .logFn = cog.log, .log_level = .info };
comptime {
    cog.exportMain(start);
}

// Got right after the composition.
var core: *const cog.Api(c.cog_core_api) = undefined;
var platform: *const cog.Api(c.cog_platform_api) = undefined;
var fs: *const cog.Api(c.cog_fs_api) = undefined;
var gfx: *const cog.Api(c.cog_gfx_api) = undefined;
var audio: *const cog.Api(c.cog_audio_api) = undefined;
var ecs: *const cog.Api(c.cog_ecs_api) = undefined;
var scene: *const cog.Api(c.cog_scene_api) = undefined;
var ui: *const cog.Api(c.cog_ui_api) = undefined;

const app_name = "cog-example-pop"; // names the save folder, so a shipped game never changes it
const save_path = "saves/best.bin";
const hint_path = "hint.txt"; // from files/
const pop_path = "pop.wav"; // from data/, so from data.pack
const disc_path = "disc.prefab.json"; // from data/ too

const update_seconds = 1.0 / 60.0;
const disc_count = 12;
const disc_pixels = 64;
const view_height = 720; // the world's units the camera shows from top to bottom

/// The game's own component. In the prefab's file it is the fastest disc, and one of the middle size.
const Disc = extern struct {
    velocity: c.cog_vec2, // units a second
    radius: f32,
};

const Save = extern struct { version: u32 = 1, best: u32 };

const ink = makeColor(236, 236, 244, 255);
const disc_colors = [_]c.cog_color{
    makeColor(250, 200, 80, 255), makeColor(80, 200, 230, 255), makeColor(220, 60, 90, 255), makeColor(120, 200, 80, 255),
};
const button_looks: c.cog_ui_looks = .{ .looks = .{
    .{ .states = c.COG_UI_HOVERED, .color = makeColor(104, 118, 184, 255) },
    .{ .states = c.COG_UI_FOCUSED, .color = makeColor(196, 150, 64, 255) },
    .{ .states = c.COG_UI_PRESSED, .color = makeColor(140, 156, 226, 255) },
    .{},
} };

fn makeColor(r: u8, g: u8, b: u8, a: u8) c.cog_color {
    return .{ .r = r, .g = g, .b = b, .a = a };
}

fn makeTransform(x: f32, y: f32, scale: f32) c.cog_transform {
    return .{ .position = .{ .x = x, .y = y }, .rotation = c.cog_quat_identity(), .scale = .{ .x = scale, .y = scale, .z = scale } };
}

fn makeText(string: [*:0]const u8, size: f32) c.cog_gfx_text {
    return gfx.text_create(core.new_resource_id(), gfx.font_get("cog:fonts/default"), string, &.{ .size = size });
}

/// Shows a string of at most 63 bytes in `text`.
fn updateText(text: c.cog_gfx_text, comptime format: []const u8, arguments: anytype) void {
    var buffer: [64]u8 = undefined;
    const string = std.fmt.bufPrintSentinel(&buffer, format, arguments, 0) catch @panic("a text is longer than 63 bytes");
    gfx.text_update(text, string, null);
}

/// A white disc with a soft edge, which each disc's colour multiplies.
fn makeDiscSprite() c.cog_gfx_sprite {
    const half = disc_pixels / 2.0;
    var pixels: [disc_pixels][disc_pixels][4]u8 = undefined;
    for (&pixels, 0..) |*row, y| for (row, 0..) |*pixel, x| {
        const dx = @as(f32, @floatFromInt(x)) + 0.5 - half;
        const dy = @as(f32, @floatFromInt(y)) + 0.5 - half;
        const alpha = std.math.clamp(half - @sqrt(dx * dx + dy * dy), 0, 1);
        pixel.* = .{ 255, 255, 255, @intFromFloat(255 * alpha) };
    };
    const atlas = gfx.atlas_create(core.new_resource_id(), &.{
        .format = c.COG_GFX_FORMAT_RGBA8_SRGB,
        .filter = c.COG_GFX_FILTER_LINEAR,
    });
    return gfx.atlas_insert(core.new_resource_id(), atlas, cog.makeBytes(&pixels), .{ .w = disc_pixels, .h = disc_pixels }, null);
}

fn addElement(buffer: c.cog_command_buffer, parent: c.cog_entity, element: c.cog_ui_element) c.cog_entity {
    return cog.createEntity(ecs, buffer, .{
        .{ scene.node_component(), c.cog_node{ .parent = parent } },
        .{ ui.element_component(), element },
    });
}

fn addLabel(buffer: c.cog_command_buffer, parent: c.cog_entity, string: [*:0]const u8, size: f32) c.cog_gfx_text {
    const text = makeText(string, size);
    _ = addElement(buffer, parent, .{ .text = text, .color = ink, .flags = c.COG_UI_AUTO_SIZE });
    return text;
}

const Game = struct {
    world: c.cog_world,
    scene: c.cog_scene,
    ui: c.cog_ui,
    random: c.cog_rng,
    disc_component: c.cog_component,
    discs: c.cog_query, // each chunk's transforms, then its discs
    disc_prefab: c.cog_prefab,
    disc_sprite: c.cog_gfx_sprite,
    pop_sound: c.cog_sound,
    hint_text: c.cog_gfx_text,
    camera: c.cog_entity = .{},
    reset_button: c.cog_entity = .{},
    score_text: c.cog_gfx_text = .{},
    best_text: c.cog_gfx_text = .{},
    loading: c.cog_file = .{},
    saving: c.cog_file = .{},
    score: u32 = 0,
    best: u32 = 0,
    is_loaded: bool = false,

    /// Makes the camera, the hint and the panel. The discs come once their prefab is loaded.
    fn addEntities(game: *Game) void {
        const buffer = ecs.world_get_command_buffer(game.world);
        game.camera = cog.createEntity(ecs, buffer, .{
            .{ scene.node_component(), c.cog_node{} },
            .{ scene.transform_component(), makeTransform(0, 0, 1) },
            .{ scene.camera_component(), c.cog_camera{
                .projection = c.COG_CAMERA_ORTHOGRAPHIC,
                .height = view_height,
                .clear_color = makeColor(24, 24, 40, 255),
            } },
        });
        _ = cog.createEntity(ecs, buffer, .{
            .{ scene.transform_component(), makeTransform(0, -320, 1) },
            .{ scene.text_component(), c.cog_text{ .text = game.hint_text, .color = makeColor(150, 154, 176, 255) } },
        });

        const root = addElement(buffer, game.camera, .{
            .flags = c.COG_UI_FILL,
            .padding = .{ .left = 16, .top = 16, .right = 16, .bottom = 16 },
        });
        const panel = addElement(buffer, root, .{
            .color = makeColor(40, 44, 66, 230),
            .flags = c.COG_UI_AUTO_SIZE,
            .layout = c.COG_UI_VERTICAL,
            .padding = .{ .left = 14, .top = 14, .right = 14, .bottom = 14 },
            .gap_y = 8,
        });
        game.score_text = addLabel(buffer, panel, "", 28);
        game.best_text = addLabel(buffer, panel, "", 18);
        game.reset_button = addElement(buffer, panel, .{
            .color = makeColor(78, 88, 140, 255),
            .flags = c.COG_UI_FOCUSABLE | c.COG_UI_AUTO_SIZE,
            .padding = .{ .left = 12, .top = 6, .right = 12, .bottom = 6 },
        });
        ecs.command_buffer_add(buffer, &game.reset_button, 1, ui.looks_component(), &button_looks);
        _ = addLabel(buffer, game.reset_button, "Start over", 18);
        ecs.world_submit(game.world, buffer);
        _ = ecs.world_drain_buffers(game.world);
        game.showScore();
    }

    /// Puts a copy of the prefab somewhere in the window, of a size, a speed and a colour of its own.
    fn addDisc(game: *Game, buffer: c.cog_command_buffer) void {
        const scale = game.pickBetween(0.6, 1.4);
        var disc = game.readPrefab(Disc, game.disc_component);
        disc.radius *= scale;
        disc.velocity.x *= game.pickBetween(-1, 1);
        disc.velocity.y *= game.pickBetween(-1, 1);
        const transform = makeTransform(game.pickBetween(-400, 400), game.pickBetween(-250, 250), scale);
        var sprite = game.readPrefab(c.cog_sprite, scene.sprite_component());
        sprite.sprite = game.disc_sprite;
        sprite.color = disc_colors[@intCast(core.rng_range(&game.random, 0, disc_colors.len - 1))];
        _ = cog.instantiatePrefab(ecs, buffer, game.disc_prefab, .{
            .{ game.disc_component, disc },
            .{ scene.transform_component(), transform },
            .{ scene.sprite_component(), sprite },
        });
    }

    /// A component of the disc's prefab, once it is loaded.
    fn readPrefab(game: *Game, comptime T: type, component: c.cog_component) T {
        const value = ecs.prefab_read(game.disc_prefab, .{}, component) orelse
            std.debug.panic("{s} has no {s}", .{ disc_path, @typeName(T) });
        return @as(*const T, @ptrCast(@alignCast(value))).*;
    }

    fn pickBetween(game: *Game, low: f32, high: f32) f32 {
        return c.cog_lerp(low, high, core.rng_float(&game.random));
    }

    fn showScore(game: *Game) void {
        updateText(game.score_text, "Score {d}", .{game.score});
        updateText(game.best_text, "Best {d}", .{game.best});
    }

    fn update(game: *Game) void {
        game.pollSave();
        ui.input(game.ui);
        for (cog.getSlice(ui.get_interactions, .{game.ui})) |interaction|
            if (interaction.kind == c.COG_UI_CLICK and c.cog_entity_equal(interaction.entity, game.reset_button)) {
                game.score = 0;
                game.showScore();
            };

        const buffer = ecs.world_get_command_buffer(game.world);
        game.pollShippedFiles(buffer);
        game.moveDiscs();
        if (platform.is_mouse_button_pressed(c.COG_MOUSE_LEFT) and !ui.is_pointer_taken(game.ui)) {
            var ray: c.cog_ray = undefined;
            if (scene.camera_get_ray(game.scene, game.camera, platform.get_mouse_position(), &ray))
                game.popAt(ray.origin.x, ray.origin.y, buffer);
        }
        if (platform.is_key_pressed(c.COG_KEY_ESCAPE)) platform.quit();
        ecs.world_submit(game.world, buffer);
        _ = ecs.world_drain_buffers(game.world);
        ui.update(game.ui);
        scene.update(game.scene);
    }

    /// Shows the hint and adds the discs once the files are read. A file of the game's own that does not load ends it.
    fn pollShippedFiles(game: *Game, buffer: c.cog_command_buffer) void {
        if (game.is_loaded) return;
        for ([_][*:0]const u8{ hint_path, pop_path, disc_path }) |path| switch (core.get_resource_state(path)) {
            c.COG_RESOURCE_READY => {},
            c.COG_RESOURCE_FAILED => std.debug.panic("{s}, which Pop ships, did not load", .{path}),
            else => return,
        };
        const hint = core.data_get(hint_path);
        const string = @as([*]const u8, @ptrCast(hint.ptr))[0..hint.size];
        updateText(game.hint_text, "{s}", .{std.mem.trimEnd(u8, string, "\r\n")});
        for (0..disc_count) |_| game.addDisc(buffer);
        game.is_loaded = true;
        std.log.info("{s}, {s} and {s} are loaded", .{ hint_path, pop_path, disc_path });
    }

    /// Takes in the best score once its read is done, and closes a write that is.
    fn pollSave(game: *Game) void {
        if (game.loading.id != 0) switch (fs.poll(game.loading)) {
            c.COG_FILE_PENDING => {},
            else => |state| {
                // The first run finds no save.
                if (state == c.COG_FILE_FAILED) std.log.warn("{s} was not read", .{save_path});
                if (state == c.COG_FILE_READY) game.takeSave(fs.get_data(game.loading));
                fs.close(game.loading);
                game.loading = .{};
            },
        };
        if (game.saving.id != 0) switch (fs.poll(game.saving)) {
            c.COG_FILE_PENDING => {},
            else => |state| {
                if (state == c.COG_FILE_READY)
                    std.log.info("the best score is saved: {d}", .{game.best})
                else
                    std.log.warn("{s} was not written", .{save_path});
                fs.close(game.saving);
                game.saving = .{};
            },
        };
    }

    fn takeSave(game: *Game, data: c.cog_bytes) void {
        if (data.size != @sizeOf(Save)) return;
        const save = @as(*align(1) const Save, @ptrCast(data.ptr)).*;
        if (save.version != 1) return;
        std.log.info("the best score is read back: {d}", .{save.best});
        game.best = @max(game.best, save.best);
        game.showScore();
    }

    fn writeSave(game: *Game) void {
        // A write closed while pending still completes.
        if (game.saving.id != 0) fs.close(game.saving);
        game.saving = fs.write(save_path, cog.makeBytes(&Save{ .best = game.best }));
    }

    /// Moves the discs, each turning back at the window's edges.
    fn moveDiscs(game: *Game) void {
        const window = platform.get_window_size();
        const half_height: f32 = view_height / 2;
        const half_width = half_height * @as(f32, @floatFromInt(window.w)) / @as(f32, @floatFromInt(@max(window.h, 1)));
        for (cog.getSlice(ecs.query_chunks, .{game.discs})) |*chunk|
            for (cog.getColumn(c.cog_transform, chunk, 0), cog.getColumn(Disc, chunk, 1)) |*transform, *disc| {
                const position = &transform.position;
                position.x += disc.velocity.x * update_seconds;
                position.y += disc.velocity.y * update_seconds;
                if (@abs(position.x) > half_width - disc.radius) disc.velocity.x = -std.math.copysign(disc.velocity.x, position.x);
                if (@abs(position.y) > half_height - disc.radius) disc.velocity.y = -std.math.copysign(disc.velocity.y, position.y);
            };
    }

    /// Pops the disc at a point of the world, if there is one, and makes another.
    fn popAt(game: *Game, x: f32, y: f32, buffer: c.cog_command_buffer) void {
        for (cog.getSlice(ecs.query_chunks, .{game.discs})) |*chunk|
            for (cog.getIds(chunk), cog.getColumn(c.cog_transform, chunk, 0), cog.getColumn(Disc, chunk, 1)) |*id, transform, disc| {
                const away: c.cog_vec2 = .{ .x = transform.position.x - x, .y = transform.position.y - y };
                if (c.cog_vec2_length(away) > disc.radius) continue;
                ecs.command_buffer_destroy_entities(buffer, id, 1);
                game.addDisc(buffer);
                _ = audio.sound_play(game.pop_sound, &.{ .pitch = 40 / disc.radius }); // a small disc's is higher
                game.score += 1;
                std.log.info("a disc is popped: score {d}", .{game.score});
                if (game.score > game.best) {
                    game.best = game.score;
                    game.writeSave();
                }
                game.showScore();
                return;
            };
    }

    /// The smoke run's render: cog's own, then the end once the frame shows all that Pop loads.
    fn renderSmoke(game: *Game, target: c.cog_gfx_texture) void {
        scene.render_forward(game.scene, target);
        if (!game.is_loaded or gfx.sprite_get_state(game.disc_sprite) != c.COG_RESOURCE_READY) return;
        std.log.info("everything is drawn", .{});
        platform.quit();
    }
};

// Outlives start: on the web and on iOS the updates come after cog_run has returned.
var game_state: Game = undefined;

fn start() void {
    c.cog_plugin_register_builtins();
    c.cog_decoder_register_builtins();
    core = cog.getApi("core");
    platform = cog.getApi("platform");
    fs = cog.getApi("fs");
    gfx = cog.getApi("gfx");
    audio = cog.getApi("audio");
    ecs = cog.getApi("ecs");
    scene = cog.getApi("scene");
    ui = cog.getApi("ui");
    platform.set_window_title("Pop");

    // cog mounts the folder the game ships in by itself; data.pack goes over it.
    fs.mount_read_only(fs.create_pack("data.pack"), "", 10);
    fs.mount_read_write(fs.rw_create_disk(app_name, ""), "saves/", 0);

    const world = ecs.world_create();
    const game_scene = scene.create(world);
    const disc_component = ecs.component_register("pop.disc", @sizeOf(Disc));
    _ = cog.describeComponent(ecs, disc_component, Disc, .{}); // before a file with one is loaded
    const terms = [_]c.cog_term{ .{ .component = scene.transform_component() }, .{ .component = disc_component } };
    _ = core.data_get(hint_path); // starts loading it
    const game = &game_state;
    game.* = .{
        .world = world,
        .scene = game_scene,
        .ui = ui.create(game_scene),
        .random = core.rng_seed(7),
        .disc_component = disc_component,
        .discs = ecs.query_create(world, &terms, terms.len),
        .disc_prefab = ecs.prefab_get(disc_path),
        .disc_sprite = makeDiscSprite(),
        .pop_sound = audio.sound_get(pop_path),
        .hint_text = makeText("", 28),
        .loading = fs.read(save_path),
    };
    game.addEntities();

    platform.on_update(cog.makeCallback(Game.update), game);
    if (options.is_smoke) platform.on_render(cog.makeCallback(Game.renderSmoke), game);
    c.cog_run();
}

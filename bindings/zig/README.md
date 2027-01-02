# cog for a game in Zig

cog is a game engine in C. A game in Zig names it as a package, imports it as one module, `cog`, and builds with `zig build` for Windows, Linux, macOS, iOS, Android and the web. This page starts one from an empty folder.

It needs exactly Zig 0.17.1, cog's own version: any other stops the build, naming both. The first build for each system but the web downloads its `wgpu-native`, so it needs the network.

## A first game

1. Make the game's folder and its build files:

   ```sh
   mkdir hello && cd hello
   zig init --minimal
   ```

2. Add cog, in one of two ways. By the git tag of a release, v0.2.0 the first with a binding for Zig:

   ```sh
   zig fetch --save git+https://github.com/dvoyni/cog#<tag>
   ```

   Or by the path of a checkout, relative to the game's folder, written into `build.zig.zon` by hand:

   ```zig
   .dependencies = .{
       .cog = .{ .path = "../cog" },
   },
   ```

3. Replace `build.zig`:

   ```zig
   const std = @import("std");
   const cog = @import("cog");

   pub fn build(b: *std.Build) void {
       const target = b.standardTargetOptions(.{});
       const optimize = b.standardOptimizeOption(.{});
       const game = cog.addGame(b, b.dependency("cog", .{ .target = target, .optimize = optimize }), .{
           .name = "hello",
           .root_source_file = b.path("src/main.zig"),
       });
       b.installDirectory(.{ .source_dir = game.folder, .install_dir = .prefix, .install_subdir = "hello" });

       const run = std.Build.Step.Run.create(b, "run hello");
       run.addFileArg(game.folder.path(b, game.program.out_filename));
       b.step("run", "Run the game").dependOn(&run.step);
   }
   ```

4. Write `src/main.zig`:

   ```zig
   const std = @import("std");
   const cog = @import("cog");
   const c = cog.c;

   pub const panic = cog.panic;
   pub const std_options: std.Options = .{ .logFn = cog.log, .log_level = .info };
   comptime {
       cog.exportMain(start);
   }

   var core: *const cog.Api(c.cog_core_api) = undefined;
   var platform: *const cog.Api(c.cog_platform_api) = undefined;
   var gfx: *const cog.Api(c.cog_gfx_api) = undefined;
   var ecs: *const cog.Api(c.cog_ecs_api) = undefined;
   var scene: *const cog.Api(c.cog_scene_api) = undefined;

   const Game = struct {
       world: c.cog_world,
       scene: c.cog_scene,
       greeting: c.cog_entity,
       angle: f32 = 0,

       fn update(game: *Game) void { // 60 times a second
           if (platform.is_key_pressed(c.COG_KEY_ESCAPE)) platform.quit();
           game.angle += 0.01;
           const transform = ecs.entity_write(game.world, game.greeting, scene.transform_component());
           @as(*c.cog_transform, @ptrCast(@alignCast(transform))).rotation = c.cog_quat_from_euler(0, 0, game.angle);
           scene.update(game.scene);
       }
   };

   // Not a local of start: on the web and on iOS the updates come after cog_run has returned.
   var game_state: Game = undefined;

   fn start() void {
       c.cog_plugin_register_builtins();
       c.cog_decoder_register_builtins();
       core = cog.getApi("core");
       platform = cog.getApi("platform");
       gfx = cog.getApi("gfx");
       ecs = cog.getApi("ecs");
       scene = cog.getApi("scene");
       platform.set_window_title("Hello");

       const world = ecs.world_create();
       const game_scene = scene.create(world);
       const transform: c.cog_transform = .{ .rotation = c.cog_quat_identity(), .scale = .{ .x = 1, .y = 1, .z = 1 } };
       const text = gfx.text_create(core.new_resource_id(), gfx.font_get("cog:fonts/default"), "Hello from Zig", &.{ .size = 64 });

       const buffer = ecs.world_get_command_buffer(world);
       _ = cog.createEntity(ecs, buffer, .{
           .{ scene.transform_component(), transform },
           .{ scene.camera_component(), c.cog_camera{
               .projection = c.COG_CAMERA_ORTHOGRAPHIC,
               .clear_color = .{ .r = 24, .g = 24, .b = 40, .a = 255 },
           } },
       });
       const greeting = cog.createEntity(ecs, buffer, .{
           .{ scene.transform_component(), transform },
           .{ scene.text_component(), c.cog_text{ .text = text, .color = .{ .r = 250, .g = 200, .b = 80, .a = 255 } } },
       });
       ecs.world_submit(world, buffer);
       _ = ecs.world_drain_buffers(world);

       game_state = .{ .world = world, .scene = game_scene, .greeting = greeting };
       platform.on_update(cog.makeCallback(Game.update), &game_state);
       std.log.info("the game starts", .{});
       c.cog_run();
   }
   ```

5. Run it on a desktop. A window shows the words, turning, and Escape closes it:

   ```sh
   zig build run
   ```

   `zig build` alone writes the game into `zig-out/hello/`, the folder it ships in.

6. Build it for the web, into a folder of its own, and serve that:

   ```sh
   zig build -Dtarget=wasm32-wasi -Doptimize=ReleaseSmall --prefix zig-out/web
   python3 -m http.server --bind 127.0.0.1 --directory zig-out/web/hello
   ```

   Any static server does. Open `http://localhost:8000` in a [browser with WebGPU](https://github.com/dvoyni/cog/blob/main/docs/architecture.md#targets).

[Pop](example/), a whole small game, has the rest: a component of its own, copies of a prefab from a file, sprites, a click, sound, a panel with a button, and a save. Its folder is a game's folder; only its path to cog differs.

## Calling cog

- `cog.c` is `cog.h`, translated, under its C names, so [api.md](https://github.com/dvoyni/cog/blob/main/docs/api.md), the [headers](../../include/cog/) and the C examples read the same for you. C's `scene_api->update(scene)` is `scene.update(scene)` on what `cog.getApi("scene")` gives.
- [`cog.zig`](cog.zig) adds what the translation cannot give: slices from cog's arrays, entities and copies of a prefab from component and value pairs, components described from their structs, callbacks that take your own type. Each function's comment says how to use it.
- **The main** is a function given to `cog.exportMain`, never a `pub fn main`, whose start code breaks the web and Android.
- **The panic and the log** are named in the root file, as above, so that both go to cog's log on every system. Without them a debug build does not run on the web.
- **`log_level`** is named too, since a release build otherwise drops every `std.log` line below an error. For debug lines, name `.debug` and call `core.set_log_level(c.COG_LOG_DEBUG)`.
- **A 3D game** calls `c.cog_plugin_register_builtins_3d()` after `c.cog_plugin_register_builtins()`. Then `ecs.prefab_get("hero.glb")` gives a glTF model as a prefab, which `cog.instantiatePrefab` puts into a world (see [Models](https://github.com/dvoyni/cog/blob/main/docs/architecture.md#models)).
- **Other packages** are added to `game.module`, as to any module: `game.module.addImport("name", module)`.

### What cannot be called

| In C | In Zig |
|---|---|
| `COG_ASSERT` | `std.debug.assert` |
| `COG_STATIC_ASSERT` | `std.debug.assert` in a `comptime` block |
| `COG_BYTES` | `cog.makeBytes`; the macro compiles, but points at a copy |
| `COG_GFX_SET_GROUP` | `gfx.set_group` |
| `COG_ARENA_ALLOC`, `COG_ARENA_ALLOC_ARRAY` | `core.arena_alloc` |
| `COG_FIELD_FLOAT` and the other `COG_FIELD_*` | `cog.describeComponent` |
| `cog_world_record` | `ecs.entity_read` |
| `cog_gfx_sprite_placement`, `cog_handle_get` | Only a plugin replacing a part of cog needs them: call them from a small C file of its own |

## Components and prefabs

A component of your own is an `extern struct`. Describe it once, right after it is registered and before a file with it is loaded, and prefabs' files hold it by its fields' names:

```zig
const Turret = extern struct {
    const Aim = enum(u32) { nearest, weakest, _ };
    const Targets = packed struct(u32) { ground: bool = true, air: bool = false, _: u30 = 0 };

    aim: Aim = .nearest,          // "weakest" in a file
    targets: Targets = .{},       // ["ground", "air"]
    range: f32 = 4,               // a file that gives none has 4
    muzzles: [2]c.cog_vec2 = @splat(.{}),
    barrel: c.cog_entity = .{},   // an entity of the same prefab
    bullet: c.cog_prefab = .{},   // another prefab, by its id
    title: ?[*:0]const u8 = null, // a string
    heat: f32 = 0,
    hum: c.cog_voice = .{},
};

turret_component = ecs.component_register("game.turret", @sizeOf(Turret));
_ = cog.describeComponent(ecs, turret_component, Turret, .{
    .inspected = &.{"heat"}, // an agent's tools show it, and no file has it
    .skipped = &.{"hum"}, // cog knows nothing of it
});
```

What cannot be described does not compile until you skip it: a pointer, or a handle of what is no resource, as a voice. An enum of C's is an integer in the translation, so a file has its number; an enum of yours has names. End yours with `_` where a file may hold a number it does not name. The other options, and how a string of the entity's own is told, are in the comments of `describeComponent` in [`cog.zig`](cog.zig).

One copy of a prefab is made as an entity is, its root given components in place of the prefab's own:

```zig
const turret_prefab = ecs.prefab_get("turret.prefab.json"); // starts loading it
...
const turret = cog.instantiatePrefab(ecs, buffer, turret_prefab, .{
    .{ scene.transform_component(), transform },
}) orelse return; // not loaded yet
```

For many copies at once call `ecs.command_buffer_instantiate_prefab`. Pop's discs are copies of [`disc.prefab.json`](example/data/disc.prefab.json). What a file holds is in [A prefab's file](https://github.com/dvoyni/cog/blob/main/docs/architecture.md#a-prefabs-file).

## Playing a motion

The clips of a glTF model are motions, had by the names an artist gave them. A game asks for `mesh_anim` once the 3D plugins are registered, in `start`:

```zig
c.cog_plugin_register_builtins_3d(); // after c.cog_plugin_register_builtins()
...
mesh_anim = cog.getApi("mesh_anim"); // *const cog.Api(c.cog_mesh_anim_api)
hero_prefab = ecs.prefab_get("hero.glb"); // starts loading it, its motions too
walk = mesh_anim.motion_get("hero.glb#motion/Walk");
```

The root of a copy is the character as a rule, and plays once the copy is in the world:

```zig
const buffer = ecs.world_get_command_buffer(game.world);
const hero = cog.instantiatePrefab(ecs, buffer, hero_prefab, .{
    .{ scene.transform_component(), transform },
}) orelse return ecs.command_buffer_discard(buffer); // not loaded yet
ecs.world_submit(game.world, buffer);
_ = ecs.world_drain_buffers(game.world);
_ = mesh_anim.motion_play(game.scene, hero, null, walk, c.COG_MOTION_LOOP, 0.2); // faded in over 0.2 s
```

`null` is the whole body, and a joint's name, such as `"spine"`, that joint with all below it. Mixes, turned heads and things held in a hand are in [Skeletal animation](https://github.com/dvoyni/cog/blob/main/docs/architecture.md#skeletal-animation), and the [`characters` example](../../examples/characters/main.c), in C, shows each once.

## Moving a face

A model's morph targets, Blender's shape keys, are had by their names too. A weight is set once, on the character, and its head, its teeth and all else it wears that has the target follow:

```zig
_ = mesh_anim.morph_set_weight(game.scene, hero, "Smile", 0.7); // 0 is none of it, 1 all
```

A clip that moves a face plays over what the body does, on a part of its own:

```zig
talk = mesh_anim.motion_get("hero.glb#motion/Talk"); // in start, beside walk
...
_ = mesh_anim.motion_play(game.scene, hero, c.COG_BODY_PART_MORPHS, talk, c.COG_MOTION_LOOP, 0.2);
```

The game's weight stands in place of the clip's, target by target, until it is let go:

```zig
_ = mesh_anim.morph_clear_weight(game.scene, hero, "Smile"); // or null, for all that hero was given
```

Meshes with targets made in code, and a shader of the game's own that draws them, are in [Morph targets](https://github.com/dvoyni/cog/blob/main/docs/architecture.md#morph-targets), and the [`faces` example](../../examples/faces/main.c), in C, shows each once.

## Making a terrain

A game registers terrain by a call of its own, beside the 3D plugins, whose loader reads the material's file, in `start`:

```zig
c.cog_plugin_register_builtins_3d(); // after c.cog_plugin_register_builtins()
c.cog_terrain_builtin_register(); // neither of the two does
...
terrain = cog.getApi("terrain"); // *const cog.Api(c.cog_terrain_api)
```

A terrain is made of heights, here a hill of 128 by 128 metres, and drawn by an entity that has it and a material:

```zig
const side = 65; // points, one more than the squares
var heights: [side * side]u16 = undefined;
for (&heights, 0..) |*height, i| {
    const x = @as(f32, @floatFromInt(i % side)) / (side - 1);
    const z = @as(f32, @floatFromInt(i / side)) / (side - 1);
    height.* = @intFromFloat(65535 * @sin(x * std.math.pi) * @sin(z * std.math.pi));
}
const hill = terrain.create(core.new_resource_id(), &.{
    .squares = side - 1,
    .grid_step = 2,
    .lowest = 0, // metres: a height of 0
    .highest = 30, // and one of 65535
    .heights = &heights, // copied
});
_ = cog.createEntity(ecs, buffer, .{
    .{ scene.transform_component(), transform }, // of its corner; it is never turned nor scaled
    .{ terrain.component(), hill },
    .{ scene.material_component(), scene.material_get("hill.material.json") },
});
```

Ask for a material on `cog:shaders/terrain`, as this one is, after a terrain is made or asked for, never before: the shader is there from then on. `hill.material.json` names an image for each ground:

```json
{
  "shader": "cog:shaders/terrain",
  "textures": { "base_color_texture": ["grass.png", "rock.png"] },
  "vars": { "repeat_every": [4, 8] }
}
```

This hill is all grass, the first ground. `splat_maps` tell where each is, and `terrain.write_ground` paints one while the game runs. Larger lands, drawn elsewhere and cut by `cogtool cut-landscape`, holes, digging and walking are in [Terrain](https://github.com/dvoyni/cog/blob/main/docs/architecture.md#terrain), and the [`terrain` example](../../examples/terrain/main.c), in C, shows each once.

## Levels of detail

A glTF model is drawn simpler the smaller it stands on the screen, with nothing to call: by the levels its artist made, or else by those cog makes as it loads. A game sets how finely all is drawn, a phone's less so:

```zig
var detail = scene.get_detail_settings();
detail.detail = 0.5; // everything counts as half as large; 1 by default
detail.fade = 0.1; // one level fades into the next over a tenth of its size; 0.2 by default
scene.set_detail_settings(&detail);
```

A thing that stands under 1 pixel large is not drawn. One that must stay in sight says so on its entity:

```zig
_ = cog.createEntity(ecs, buffer, .{
    .{ scene.transform_component(), transform },
    .{ scene.mesh_component(), beacon },
    .{ scene.smallest_size_component(), c.cog_smallest_size{ .pixels = 0 } }, // always drawn
});
```

Meshes of the game's own go into a list, the full one first, which stands in the place of the entity's mesh:

```zig
const rocks = scene.mesh_lods_create(core.new_resource_id(), &[_]c.cog_mesh_lod{
    .{ .mesh = full },
    .{ .mesh = simpler, .pixels = 200 }, // drawn under 200 pixels
}, 2);
_ = cog.createEntity(ecs, buffer, .{
    .{ scene.transform_component(), transform },
    .{ scene.mesh_lods_component(), rocks },
});
```

`c.cog_mesh_lods_make` takes one mesh and makes the simpler ones itself. An artist's levels, cards that turn to the camera and a shader of the game's own that fades are in [Levels of detail](https://github.com/dvoyni/cog/blob/main/docs/architecture.md#levels-of-detail), and the [`lods` example](../../examples/lods/main.c), in C, shows an artist's levels, such cards and cog's own.

## Shadows

Shadows need nothing of their own in Zig. They come with `c.cog_plugin_register_builtins_3d()`, and a light says that it casts:

```zig
_ = cog.createEntity(ecs, buffer, .{
    .{ scene.transform_component(), transform },
    .{ scene.light_component(), c.cog_light{ .type = c.COG_LIGHT_DIRECTIONAL, .intensity = 3, .cast_shadows = true } },
});
```

A game that minds their cost or their look changes the settings, beginning from those it reads, since a struct filled from nothing is not the defaults:

```zig
var shadows = scene.get_shadow_settings();
shadows.camera.distance = 150; // metres; 500 by default
shadows.sun_edge.samples = 1; // a hard edge; 3 by default
scene.set_shadow_settings(&shadows);
```

What casts, each setting and a shader of the game's own that asks for a shadow are in [Shadows](https://github.com/dvoyni/cog/blob/main/docs/architecture.md#shadows), and the [`shadows` example](../../examples/shadows/main.c), in C, has the settings to try.

## Fog

Fog needs nothing of its own in Zig either. It is a component of the camera's entity, beginning from cog's defaults, since one filled from nothing has no fog:

```zig
var fog = scene.get_default_fog();
fog.half_distance = 400; // metres at which a thing is half hidden; 250 by default
_ = cog.createEntity(ecs, buffer, .{
    .{ scene.transform_component(), transform },
    .{ scene.camera_component(), c.cog_camera{ .clear_color = fog.color } },
    .{ scene.fog_component(), fog },
});
```

Fog by height, things that take less of it, a sky and a shader of the game's own are in [Fog](https://github.com/dvoyni/cog/blob/main/docs/architecture.md#fog), and the [`terrain` example](../../examples/terrain/main.c), in C, has haze, mist and the water's.

## Saving

A world is saved by two of cog's own calls, which need no helper in Zig. `cog_world_write_json` writes its entities, with every component described, into JSON beside data of your own, and you write the file:

```zig
fn save(game: *Game) void {
    var out: c.cog_json_writer = .{};
    c.cog_json_writer_begin_object(&out, null);
    c.cog_json_write_uint64(&out, "score", game.score);
    c.cog_world_write_json(&out, "world", game.world, &.{ .unsaved = unsaved_tag });
    c.cog_json_writer_end_object(&out);
    fs.close(fs.write("saves/quick.json", cog.makeBytes(out.ptr[0..out.size]))); // the bytes are copied
    core.free(out.ptr);
}
```

An entity with `unsaved_tag`, a component of your own of size 0, is left out with all below it: the camera, the score on the screen. `saves/` is a folder you mount, as [Pop](example/src/main.zig) does.

`cog_world_read_json` reads it into a command buffer, and the world is untouched until you submit that. So load into a new world, and keep the old one until the save is known to be whole:

```zig
/// Whether `text` was loaded into `new_world`, which is empty. One damaged or cut off is refused, logged.
fn load(game: *Game, new_world: c.cog_world, text: c.cog_bytes) bool {
    var score: u64 = 0;
    var loaded: c.cog_world_recording = .{};
    var name: c.cog_json_string = undefined;
    var in = c.cog_json_open(text);
    c.cog_json_begin_object(&in);
    while (c.cog_json_take_field(&in, &name)) {
        if (c.cog_json_is_equal(name, "score")) {
            score = c.cog_json_read_uint64(&in);
        } else if (c.cog_json_is_equal(name, "world")) {
            loaded = c.cog_world_read_json(new_world, &in);
        } else c.cog_json_skip(&in);
    }
    if (!c.cog_json_close(&in) or loaded.state != c.COG_RESOURCE_READY) {
        ecs.command_buffer_discard(loaded.buffer);
        return false;
    }
    ecs.world_submit(new_world, loaded.buffer);
    _ = ecs.world_drain_buffers(new_world);
    game.score = score;
    return true;
}
```

What a save holds, and what is yours to do after a load, is in [A world's save](https://github.com/dvoyni/cog/blob/main/docs/architecture.md#a-worlds-save). The [`prefabs` example](../../examples/prefabs/main.c), in C, saves and loads by a key.

## Files

`addGame` takes two folders, either of which may be left out:

```zig
.files = b.path("files"), // copied beside the program as they are
.data = b.path("data"),   // packed into data.pack, beside the program
```

cog reads `files/hint.txt` as `"hint.txt"` with no setup. For `data/pop.wav` to be read as `"pop.wav"`, mount the pack once, in `start`:

```zig
const fs = cog.getApi("fs");
fs.mount_read_only(fs.create_pack("data.pack"), "", 10);
```

A build can ship files of its own under the same names, such as music in a smaller format on the web: put `song.@web.ogg` beside `song.ogg` in `data/`, and name the set where it is wanted.

```zig
.resource_set = if (target.result.os.tag == .wasi) "web" else null, // data.pack holds song.@web.ogg as song.ogg
```

The game reads `"song.ogg"` in every build, and cog tells the format by the bytes. The set is for `data` alone: for `files`, give `--resource-set` to `addBundle`, below. How versions are named is in [Pack files](https://github.com/dvoyni/cog/blob/main/docs/architecture.md#files).

On the web, `.page = b.path("index.html")` puts a page of your own in cog's place. It is for the folder you serve alone: a bundle's page is always cog's.

## An agent playing your game

An AI assistant can attach to your game while it runs, look at it and play it, through cog's MCP plugin. It goes under an option of your own, since players' builds should not have it. In `build.zig`, after `addGame`:

```zig
const options = b.addOptions();
options.addOption(bool, "has_mcp", b.option(bool, "mcp", "Let an agent on this machine play the game") orelse false);
game.module.addOptions("options", options);
```

In `src/main.zig`, `registerMcp` registers it, then cog's own tools, then one of the game's:

```zig
const options = @import("options");

var mcp: *const cog.Api(c.cog_mcp_api) = undefined;

fn registerMcp() void {
    c.cog_mcp_builtin_register(0, "hello", "Hello: words that turn. Escape ends it.");
    c.cog_plugin_register_builtin_mcp_tools();
    mcp = cog.getApi("mcp");
    mcp.tool_register(&.{
        .name = "hello_angle",
        .description = "How far the words have turned, in radians.",
        .call = cog.makeCallback(describeAngle),
        .payload = &game_state,
        .is_read_only = true,
    });
}

fn describeAngle(game: *Game, _: ?*anyopaque, call: c.cog_mcp_call) bool {
    mcp.call_write_number(call, "angle", game.angle);
    return true; // answered; false to be called again next frame
}
```

Call it in `start`, just before `c.cog_run()`:

```zig
if (options.has_mcp) registerMcp();
```

`zig build run -Dmcp` then logs the address it listens on. A build without `-Dmcp` holds none of it. The callback's second argument is the call's own bytes, `state_size` of them, or null where that is 0. On Android the bundle also needs `.{ .text = "--permission" }, .{ .text = "android.permission.INTERNET" }`; on the web no agent can attach. Connecting an agent, and what makes a good tool, are in [An agent playing your game](https://github.com/dvoyni/cog/blob/main/docs/mcp.md).

## Each system

Name the target of whatever you ship. A build that names none is for the machine it runs on, its CPU and its system's version: on a Mac, players with an older macOS could not start it.

| System | `-Dtarget` | What its build needs |
|---|---|---|
| Linux | `x86_64-linux-gnu`, `aarch64-linux-gnu` | Nothing more |
| Windows | `x86_64-windows-gnu`, `aarch64-windows-gnu` | Nothing more |
| Web | `wasm32-wasi` | Nothing more |
| macOS | `aarch64-macos` | A Mac with Xcode |
| iOS | `aarch64-ios`, `aarch64-ios-simulator` | A Mac with Xcode |
| Android | `aarch64-linux-android`, `x86_64-linux-android` | The NDK, named by `ANDROID_NDK_HOME`; to bundle, also the SDK, named by `ANDROID_HOME`, with build-tools 35 or later and platform 35, and a JDK |

`-Doptimize=ReleaseFast` is the release mode, and `ReleaseSmall` the web's.

## Bundling

`cog.addBundle` makes what players get. Add to `build`:

```zig
const bundle = cog.addBundle(b, .{
    .games = &.{game},
    .arguments = &.{
        .{ .text = "--name" },    .{ .text = "Hello" },
        .{ .text = "--id" },      .{ .text = "com.example.hello" },
        .{ .text = "--version" }, .{ .text = "0.2.0" },
        .{ .text = "--files" },   .{ .folder = game.files },
    },
});
b.step("bundle", "Bundle the game for players").dependOn(
    &b.addInstallDirectory(.{ .source_dir = bundle, .install_dir = .prefix, .install_subdir = "bundle" }).step,
);
```

Then, with a target from the table:

```sh
zig build bundle -Dtarget=x86_64-windows-gnu -Doptimize=ReleaseFast --prefix zig-out/windows
```

The arguments are those of `cogtool bundle`, which [Shipping](https://github.com/dvoyni/cog/blob/main/docs/architecture.md#shipping) lists for each system; `addBundle` fills in the system, the program, `--cog` and `--out`. A file or a folder is given as `.file` or `.folder`, so that a change in it bundles again. `--icon` with a square PNG gives the game an icon in place of cog's. **Without `--files` the bundle lacks your files, and nothing says so.**

| System | The bundle | To know |
|---|---|---|
| Linux | A folder, with a `.desktop` entry and icons | |
| Windows | A folder | The icon and version are linked into the game's program, so a game bundled twice in one build does not link |
| Web | A folder to serve over HTTPS | |
| macOS | `Hello.app` | Signed ad hoc without `--sign`; `--notarize` for a download |
| iOS | `Hello.app` | The Simulator's needs `--simulator`. A device's needs `--sign` and `--profile`, and is unsigned without them |
| Android | `Hello.apk` | Signed with the debug key without `--keystore`. For both CPUs in one APK, call `addGame` for each and give both in `games` |

[Pop's `build.zig`](example/build.zig) shows Android's two builds and the signing options.

The design, and why it is so, is in [A game in Zig](https://github.com/dvoyni/cog/blob/main/docs/architecture.md#a-game-in-zig). The links into cog's docs go to `main`: read them at your own tag.

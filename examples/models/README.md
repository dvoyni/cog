# The models example

A small level from a glTF file: a yard with a sun, a lantern and a pond, its own camera, and places marked in it where the game puts crates. A model loads as a prefab, so it is put into the world and copied as any other (see [the prefabs example](../prefabs/README.md)). `zig build run-models`, from cog's root, runs it, and `main.c` opens with what to look for.

What each part shows:

| Part | Shows |
|---|---|
| `cog_plugin_register_builtins_3d` in `main` | the one call that gives a game glTF. The images need `cog_decoder_register_builtins` too. |
| `data/level.gltf` | a level in one file: its tree of nodes, its materials, and its shapes and images in files beside it. |
| its nodes `Sun` and `Lamp` | lights from the file, as bright as Blender would show them. The scene's ambient light is in no file, so `main` sets it. |
| its node `Camera` | a camera marked for the game by the custom property `cog_camera`, which also gives the colour of the sky. Without the property it would draw nothing. `show_level` asks for its copy by its name, to turn a click into a ray. |
| its nodes `Spawn.001` to `Spawn.005`, `fill_places` | places for the game, by a custom property that is a component of the game's own: `"game.spawn": {"prefab": "crate.gltf", "color": "#6fb1ff"}`. The game describes `game.spawn` before the level loads, finds the places by a query, and puts a copy below each. The fifth leaves its colour out, and gets the default. |
| `data/level.gltf.traits`, `data/water.wgsl` | a material on a shader of the game's own, named in the traits by the material's name, `Water`. The shader gets the file's values under the names of cog's `lit`, and one texture of its own. |
| the property `cog_tint` on the node `Water` | a component of cog's own from the file, which the shader reads by `cog_tint_get`. |
| `record_copy`, a click | a colour for each copy, by a `cog_tint` given with it. All crates share one material and one draw. |
| `load_level`, `show_progress` | the level loaded ahead with the crate its places name, and how far that is, from `core_api->on_resource_progress`. |
| `data/tiles_normal.png.traits` | an image that is data and not colour, as a normal map is, which only its traits can say. |

**The progress is hard to see.** The files are about 20 KB, so on a desktop the bar shows for a few frames, and nothing in the example holds it longer. Each value is in the log, `loading: 82%`. What cog loads for itself as the game starts counts too, so the first value may be high already, and it steps back as the files name more to load. When the bar is gone, parts of the level may come a few frames later than others, while their shaders compile.

**On a desktop it shows Khronos' sample models too,** where they are fetched, to compare how cog draws them with how they should look. `tests/gltf/fetch_models.sh` fetches them, 656 MB, into `tests/gltf/models/`, which `zig build run-models` gives the program as its argument. Then run `zig-out/bin/cogtool write-traits tests/gltf/models`, which marks the images that are data: without it normal maps are drawn wrong, with a warning. Right and Left turn from the level to the first model or the last, and on through all 190 files, by name. Each is framed by its bounds in the left half, under one same sun and ambient light and what lights its file has, and its screenshot is in the right half. A screenshot that is a `.gif` or an animated `.webp` cog cannot show, and the page says so. A model with clips, as 28 of the samples have, plays its first over and over, and Space goes to the next, and from the last to the first. The clip is named at the bottom as a game asks for its motion, `#motion/Walk`, or by its number where it has no name, and one that moves only what cog does not play, such as a colour, is said to move nothing. The names are read from the file with cog's JSON reader, since no api lists them. The view widens as a clip moves things out of it, and stays so until the page is turned. With many morph targets on it is wider than the model needs, as in the clip `Pulse` of MorphStressTest, since a box counts all that each target may move. A model is unloaded as its page is turned. Many look different for a reason known, listed in [architecture.md, How Khronos' models look](../../docs/architecture.md#how-khronos-models-look). `pages.c` does all of it; with nothing fetched, on a phone and on the web, the example is the level alone.

**Where the files come from.** All are cog's own, and nothing is downloaded. `level.gltf`, `crate.gltf`, `water.wgsl` and the traits are written by hand. `art.py` works out the shapes' vertices, `shapes.bin`, and the five images, of 32 by 32 pixels, and needs only Python: `python3 examples/models/art.py` writes them again, the same.

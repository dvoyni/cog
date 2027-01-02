# The terrain example

An island of 512 × 512 metres in the sea, to fly over, walk, dig and paint: a beach, grass with pines, a mountain with a cliff, earthen paths, and a hole that leads into a cave. It is four terrains, of `terrain_api`, cut from one land as the example is built. `zig build run-terrain`, from cog's root, runs it, and `main.c` opens with what to look for.

What each part shows:

| Part | Shows |
|---|---|
| `cog_terrain_builtin_register` in `main` | the call that gives a game terrain, beside `cog_plugin_register_builtins_3d`, whose loader reads the materials' files. |
| `landscape/`, `load_files` | one land drawn whole and cut by `cogtool cut-landscape` into 2 × 2 terrains and a prefab of them, so the game puts one prefab into the world. Nothing shows where they meet. |
| `choose_places`, `settle_things` | what stands on the ground, by `get_points`: 2000 places asked at once, the pines put on level grass and the stones off it, as the ground lies, and all of them set down again once it has been dug. |
| a click, `dig` | heights and a ground read, changed and written back over an area of the world, whichever terrains it lies in. A crater over the corner of all four is one call. |
| the right button or `Paint`, `paint` | a ground painted while the game runs, across the edges too. |
| the hole, `cave.glb` | the squares left out of the land, where a mesh goes in: stairs, and a room under the hill with a lamp. The sun and the lamp have layers of their own, since no light casts a shadow yet. |
| `find_floor`, `walk` | walking: the ground by `terrain_api->raycast` and the stairs by `scene_api->raycast`, the nearer of the two. |
| `Winter`, `show_look` | the same land in another material, `data/looks/winter.material.json`, whose grounds have the same numbers as summer's. |
| `Triplanar`, `Hide repeats`, `make_look` | the two features of terrain's shader. Features are fixed once a material is made, so each choice is a material of its own. |
| `Detail`, `set_detail` | how fine the land far away is drawn, by `detail` in `scene_api->set_detail_settings`. |
| `Picture`, `set_picture` | where one picture of the whole land takes the grounds' place, by `terrain_api->set_settings`, for all four terrains at once and with nothing compiled. |

**The land blinks once for each new choice of features.** Its shader is compiled for them as it is first drawn, and until then, a few frames, the land is not there. The next time it is. A game keeps one choice as a rule, and never shows this once its land is there.

**The picture of the whole land is out of sight,** until `Picture` is drawn to the left. It is `landscape/colors.png`, cut into the terrains as their `color_picture`. It belongs to the terrain and not to the material, so it is summer's, and winter keeps it out of sight. A crater or a path is not in it, and goes where the picture is. So a game whose land changes has the picture begin further off than a change is seen, and one whose land stays may have it begin nearer, where it is cheaper.

**What is dug stays only while the example runs.** The changes live as long as the terrains do, and a world's save holds none.

**Where the files come from.** All are cog's own, and nothing is downloaded. `art.py` works them out from the numbers in it, and needs only Python: `python3 examples/terrain/art.py` writes them again, the same, in some 10 seconds. They are 350 KB:

- `landscape/` has the land: `heights.png`, 257 × 257 heights of 16 bits 2 metres apart, `grounds_0.png` and `grounds_1.png`, how much there is of each of the six grounds, `colors.png`, their colours together in summer, and `island.landscape.json`, which names them for `cogtool cut-landscape`. It is not shipped: what is cut from it is.
- `data/looks/` has eight patterns of 128 × 128 pixels, each a colour, a normal and a height map, and the two materials, each of six of them: grass, rock, sand, gravel, path and burnt ground for summer, and snow and a trodden path in place of two in winter.
- `data/pine.glb`, `data/stone.glb` and `data/cave.glb` have the meshes, in colours of their corners alone.

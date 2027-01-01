# The lods example

A meadow to walk or fly over, where what stands far away is drawn by a simpler mesh and what is too small is not drawn: trees, a statue, rocks, columns, grass and figures that walk. `zig build run-lods`, from cog's root, runs it, and `main.c` opens with what to look for.

What each part shows:

| Part | Shows |
|---|---|
| `load_models` | levels of detail come with a model's prefab, an artist's or cog's. Nothing in `main.c` names them. |
| the trees, `tree.glb` | an artist's levels, told by their objects' names, `Tree_LOD0` to `Tree_LOD3`, and each by its `lod_pixels`: under how many pixels it takes over. Each fades into the next. The trunk and the leaves are two parts of two materials, and change together. |
| its last level | a card, a flat mesh with a picture of the tree and its normal map. `tree.glb.traits` gives its material the feature `FACE_CAMERA`, and it turns to the camera. |
| the lone tree to the right, `crossed_tree.glb` | the same tree, whose last level is two cards that cross and stand still, with nothing in its traits. |
| the rocks and the statue | one object in the file each, which cog makes the simpler levels of as it loads. |
| the columns | the same for an object of two materials, and so of two parts, each with levels of its own. It is 26 metres long, so seen close the stone and the roof change at different places. An artist who minds makes the levels. |
| the figures, `walker.glb` | cog's levels of a mesh that joints bend: far off they are a few plain shapes, and the elbows and knees bend still. |
| the strip of grass | what is too small to be drawn, which fades out. A tuft has 90 triangles, too few for cog to make levels of. |
| `Detail`, `scene_api->set_detail` | everything counted smaller or larger than it stands. Drawn to the left it brings the simplest levels, the cards among them, before the camera. |
| `Fade`, `scene_api->set_detail_fade` | how long one level takes to fade into the next. At 0 they switch. |
| `Smallest size`, `scene_api->set_smallest_size` | under how many pixels a thing is not drawn. |
| `Crowd`, `add_crowd` | 10,000 more trees, rocks and tufts on a desktop, 2000 on a phone and on the web. |
| `show_counts` | the frames a second, and `cog.scene.drawn` and `cog.gfx.triangles` of cog's metrics, for which `main` calls `cog_core_metrics_register`. The things are entities, so a tree near by is two, and the controls are some twenty of them. |

**At which distance a level comes depends on the window.** A tree's card takes over under 70 pixels: about 75 metres away in a window 600 pixels high, and 135 in one of 1080.

**10,000 is for a release build.** On a desktop run it with `-Doptimize=ReleaseFast`, as a game ships.

**Where the files come from.** All are cog's own, and nothing is downloaded. `art.py` works them out from the numbers in it, and needs only Python: `python3 examples/lods/art.py` writes them again, the same bytes each time, and prints each one's size and triangles. Their objects are named as an artist names them in Blender, and the files hold what its exporter writes:

- `data/tree.glb` has the tree in three levels and the card, whose picture the script draws from the first. `data/crossed_tree.glb` has the same with crossed cards, each of them two, back to back, since a card seen from behind is lit wrongly.
- `data/rock.glb`, `data/statue.glb` and `data/colonnade.glb` have one object each.
- `data/walker.glb` has the figure, its 13 joints and the motion `Walk`, whose feet stand still at 1.1 metres a second, as the script prints.
- `data/grass.glb` and `data/meadow.glb` have the tuft and the ground.

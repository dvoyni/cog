# The shadows example

A yard under the sun, a street by night and a room, to fly through, with the main settings of cog's shadows to try. `zig build run-shadows`, from cog's root, runs it, and `main.c` opens with what to look for.

What each part shows:

| Part | Shows |
|---|---|
| `make_sun_light`, `make_lamp_light` | a light with `cast_shadows` casts, and nothing else is needed but `cog_plugin_register_builtins_3d` in `main`. |
| the yard | the sun's shadows, near by and to 500 metres, of whatever stands there: a statue, steps, poles of 3 to 15 cm, a wire net whose holes are cut out by a cutoff, trees, whose levels of detail fade, and figures, whose shadows walk as they do. |
| the sun's slider, `turn_sun` | a sun from 4 to 80 degrees high. Low, it meets the ground at a flat angle, where shadows are hardest to keep free of stripes. |
| the plate in the yard, `data/glow.wgsl` | a shader of the example's own that asks `cog_shadow` how much of each light arrives, and glows where none does. `places.glb.traits` gives it to the model's material `Glow`. |
| the plate's `cog_no_shadow`, in `places.glb` | a thing that casts nothing, as an artist says it in Blender, by a custom property. |
| the street | 16 lamps that all ask for a shadow. The 8 largest on the screen have one, and a shadow fades in or out where that changes. `Lamps` sets how many. |
| the room | walls of one side, which are seen from inside alone and keep the sun out all the same, since both faces of everything cast. |
| the button with L: `Sun on`, `First lamp on`, `Lamp on` | the light of each place switched on and off, by its entity's `cog_visibility`. |
| the lamps' bulbs | a light inside a small ball that shines: nothing nearer to a lamp than a hundredth of its range casts in it. |
| `SETTINGS`, `apply_settings` | the settings a game sets most, by `scene_api->set_shadow_settings`. |
| `render`, `show_counts` | the frames a second, and how many shadow maps a frame draws in the mean and how many it keeps from the one before, since nothing in them has moved. Both are cog's metrics, for which `main` calls `cog_core_metrics_register`. |

**The settings.** Each button takes its setting's next value, and is orange where that is not cog's own:

| Button | Sets | What to see |
|---|---|---|
| `Edge samples` | `sun_edge.samples`, `spot_edge.samples` | 1 is a hard edge in steps; more is softer, and dearer |
| `Spacing` | `sun_edge.spacing`, `spot_edge.spacing` | texels between the samples: a wider edge with no more samples, which come apart at 4. 3 samples are read the cheapest way at a spacing of 1 alone |
| `Distance` | `camera.distance` | where the sun's shadows end. A short one makes the near ones finer too |
| `Cascades` | `camera.cascades` | fewer are coarser near by, and 0 is a sun with no shadows |
| `Sun's map`, `Lamp's map` | `sun_size`, `spot_size` | texels a side: smaller is coarser |
| `Level` | `level_choice` | `simplest` has the simplest level cast, so dark patches may lie on the trees' crowns |
| `Smallest` | `smallest_size` | under how many pixels a thing casts nothing: first the pebbles, then the ball |
| `Lamps` | `most_spots` | how many lamps cast at once |

**Phone** sets what suits a phone: one cascade to 50 metres, edges of 1 sample, maps of 1024, the simplest level, and one lamp that casts. What each saves is in [What shadows cost](../../docs/architecture.md#what-shadows-cost). cog does not choose them by itself, so the example starts with cog's own values on a phone too.

**A thin line of light where the room's walls meet is right.** They have no thickness, so the sun finds the seam, and by the phone's settings a wider one. A wall with thickness has none.

**Where the files come from.** All are cog's own, and nothing is downloaded. `art.py` works them out from the numbers in it, and needs only Python: `python3 examples/shadows/art.py` writes them again, the same bytes each time.

- `data/places.glb` has the yard, the street and the room, an object each with what stands in it below it, and one street lamp, which `record_lamps` puts there 16 times. Its pictures are drawn by the script.
- `data/statue.glb`, `data/tree.glb` and `data/walker.glb` are those of [`examples/lods`](../lods/README.md), written by that example's script, which `art.py` calls.

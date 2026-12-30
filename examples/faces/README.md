# The faces example

A head in a knitted hat that talks, with sliders for what its face does, and a flag that waves. Both change their shape by morph targets, through `mesh_anim_api`. `zig build run-faces`, from cog's root, runs it, and `main.c` opens with what to look for.

What each part shows:

| Part | Shows |
|---|---|
| `cog_plugin_register_builtins_3d` in `main` | the one call that gives a game glTF models, with their morph targets and their clips. |
| `hold_weight` | a weight set once, by the target's name, on the character. Each of its meshes that has the target follows: the teeth have `JawOpen`, the brows and the hat `Size`, as the head has. |
| `Size`, from -1 to 1 | one target for two opposites, a thin head and a round one, since weights are not held to 0 to 1. |
| `show_face` | a motion of the whole body, `Nod`, which turns the neck and blinks. |
| the button Talk, `switch_talk` | a motion on `COG_BODY_PART_MORPHS`, over the nod, with a fade of its own. `Talk` says nothing of `Blink`, so the nod's blinks show through it. |
| a slider moved as it talks | the game's weight in the place of a motion's, for that target alone. |
| the button Let go, `let_go` | a target given back to the motions with no jump: cleared, asked for what they give, and set on its way there. |
| the thumbs, `show_controls` | `morph_get_weight`, what a target shows, whoever moves it. |
| the flag, `make_flag_mesh` | a mesh with targets made in code, by `morph_mesh_create`. Each wave is two targets that stand still, and run along the cloth by weights that are a cosine and a sine of the time. |
| `data/flag.wgsl` | a shader of the game's own that draws a mesh's moved shape, by one call, `cog_morph`. |

**Where the model comes from.** It is cog's own, and nothing is downloaded. `art.py` works it out from the numbers in it, and needs only Python: `python3 examples/faces/art.py` writes it again, the same, in some seconds. Each shape there is a function of the weights, and a target is what a weight of 1 changes in it. `data/face.glb`, 710 KB, has the head of 5800 vertices on a joint at the neck, its teeth, its brows and its hat as meshes of their own, the ten targets `Smile`, `JawOpen`, `Blink`, `Size`, `LipsRound`, `LipsWide`, `LipUp`, `CheeksPuffed`, `BrowsUp` and `BrowsDown`, each kept only where it moves something, and the motions `Nod` and `Talk`. `Talk` is written for the head alone: the teeth and the brows follow it by the targets' names.

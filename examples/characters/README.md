# The characters example

A figure of boxes that stands, walks, runs and shoots, with a sword in its hand, a chest that opens, and a crowd of a hundred or a thousand. All of it moves by joints, through `skeletal_anim_api`. `zig build run-characters`, from cog's root, runs it, and `main.c` opens with what to look for.

What each part shows:

| Part | Shows |
|---|---|
| `cog_plugin_register_builtins_3d` in `main` | the one call that gives a game glTF models and skeletal animation. |
| `load_files`, `show_characters` | a model with a skeleton is a prefab as any other, and its clips are motions, had by their names: `"figure.glb#motion/Walk"`. A copy's root is the character. |
| the slider, `play_gait`, `set_pace` | three motions mixed as one, from standing to a walk to a run. They keep step at every pace, and new weights, given at each move of the slider, never start them over. |
| a click, `shoot` | a motion on a part of the body, the joint `"spine"` and all that hangs from it, over legs that run on. It gives the body back at its end, with nothing to watch or to stop. |
| `update_shot` | something that happens at a moment of a motion, by its time, at a joint's place, which `joint_get_transform` gives. |
| `turn_head` | a joint the game turns, after all that plays: the head looks where the pointer's ray crosses a plane between the figure and the camera. |
| the sword | what an artist hung on a bone stays in the hand, with no code: it stands below `hand.r` in the file. |
| a click on the chest, `switch_chest` | plain nodes that move, with no skin: the lid plays by the same calls. Its motion is played once and held, and its speed, 1 or -1, opens or shuts it from wherever it is. |
| `is_chest_hit` | picking among characters: a figure's box is loose, so the chest is looked for among all that the ray meets. |
| the button or C, `add_crowd` | many copies at once, each at a pace of its own: 100 on a phone and on the web, 1000 on a desktop. |
| `GAME_PROFILING` | what a frame costs, at the top left, in a build with `-Dprofiling`: how many characters and joints were posed, and the time it took, are in `cog.skeletal_anim`'s lines. |

**The figure stays where it is.** Its motions are made in place, as a game's are: the game moves the character's entity, and no motion does. Its walk covers 1.03 metres a second and its run 2.46, which `art.py` prints, so a game that moved it so fast would see its feet stand still on the ground.

**1000 is for a release build.** On a desktop run it with `-Doptimize=ReleaseFast`, as a game ships.

**Where the files come from.** Both are cog's own, and nothing is downloaded. `art.py` works them out from the numbers in it, the boxes, the 16 joints and every key of the motions, and needs only Python: `python3 examples/characters/art.py` writes them again, the same. `data/figure.glb`, 64 KB, has the figure, its pistol among its boxes, its sword, and the motions `Stand`, `Walk`, `Run` and `Shoot`. The walk and the run both start as the left foot comes down, so that they mix, and the script prints how far their feet are from the ground. `data/chest.glb`, 12 KB, has the chest, its lid and the motion `Open`.

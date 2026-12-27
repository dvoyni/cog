# The prefabs example

Turrets that aim at the mouse and fire, a tower that holds two of them, and a target, all copies of prefabs. A prefab is a set of entities with their components, kept outside the world, from which a game puts copies into it. `zig build run-prefabs`, from cog's root, runs it, and `main.c` opens with what to look for.

What each part shows:

| Part | Shows |
|---|---|
| `files/turret.prefab.json` | a prefab in a file of its own: a base, a barrel and a label below it, by cog's components and the game's own, `game.turret`. The label's words are in the file, in `cog_text`. |
| `register_components` in `main.c` | the game's components described, so that a file can hold them. `barrel` is an entity of the same prefab, so in each copy it is that copy's own barrel. `wait` is not described, so no file holds it. |
| a click, `place` | a copy put into the world by `command_buffer_instantiate_prefab`, its transform given in the call in place of the file's. |
| `files/bullet.prefab.json`, `aim_turrets` | a prefab named by a component: `game.turret` has its bullet's, and the turret copies it as it fires, knowing nothing else of it. |
| `load_prefabs`, `has_loaded` | prefabs loaded ahead: `prefabs_load` is given the turret and the tower, and follows what they name, so the bullet is there before the first shot. |
| `spawned` in `bullet` | the time the bullet appeared, which ecs fills in each copy, so a bullet knows its age. |
| `files/tower.prefab.json` | prefabs inside a prefab: two turrets, each `"prefab": "turret.prefab.json"` and moved. `"part": "barrel", "of": 3` names the second one's barrel, and changes its colour and nothing else. |
| M, `place_crowd` | 1000 copies by one call, each with its own transform. |
| `make_target` | a prefab made in code, by the commands that put entities into a world. |
| W, `write_target` | that prefab written as a file's text by `cog_prefab_serialize`. The game puts it into its save folder, as `target.prefab.json`, and logs it. |

To change what it shows, edit a file under `files/` and run it again: a colour, a size, a turret's `period`, or a third turret in the tower. A field or a component misspelt is warned of in the log, with the file and the line, and the rest still loads.

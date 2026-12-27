// Wickwalk, cog's release game: one small game exercising the whole release at once. A lamplighter walks a walled yard
// at night, lighting its five lanterns with sparks while shadow wisps drift about it. Light them all and the next
// level loads; a wisp's touch costs a life, and losing the last lays the yard out again.
//
// - WASD or the arrows walk, by key position, so they work on every keyboard layout. Until the lamplighter first walks
//   in a yard, a prompt names those keys as the layout labels them.
// - A left click throws a spark at the cursor. It crackles as it flies, and the crackle follows it from side to side.
//   It lights the first dark lantern it reaches, with a chime, and scores 10; the last one rings an arpeggio.
// - A wisp's touch thuds, tints the lamplighter red for a second, during which wisps pass through it, and puts out one
//   of the flames on the wall at the top left.
// - A gamepad of the standard layout walks with its left stick or D-pad, throws with south the way the lamplighter
//   faces, and pauses with start; a pad leaving pauses the game. On a touch screen, a stick in the safe area's lower
//   left walks while a button in its lower right throws, each read by its finger, so both work at once; they move with
//   the safe area and the window's size. A hit rumbles the pads and vibrates the phone. The help and the prompts name
//   the controls of the input last used, a pad's buttons as its maker labels them, by its name.
// - It starts on a title screen over the yard: Play, Settings, and Quit but on iOS and the web. The settings set the
//   music's and the effects' volumes on sliders and list the controls of the input last used.
// - Esc or P, or a pad's start, pauses, and so does losing focus or coming back from the background: the pause menu
//   offers Resume, Restart, which lays the yard out again with the score it began with, and Quit to title, which saves
//   first. Every menu works by the mouse, touch, a gamepad and the keys: the arrows, the D-pad or the left stick move
//   between its buttons, Enter or south presses one, and Esc, P, east or start go back. Closing the window asks whether
//   to save first: Y saves and quits, N quits, Esc plays on, and closing again quits.
// - Progress, the level, the yard and the score as it began, is saved as the app goes to the background, on a quit
//   that saves and on Quit to title, into the game's own folder in the user's data folder, and the next run starts
//   from it. It plays in landscape on phones. A low memory warning unloads the level loaded ahead.
// - F9, or three fingers down at once, loses the GPU device, a debug control the checklist uses: the game carries on,
//   its resources and the atlas's sprites coming back by their ids under the loading screen.
// - H draws every hitbox. F11, or Alt+Enter, toggles fullscreen.
// - Three levels, played in turn and round again with more wisps each round, each a level file and a map read from
//   data.pack by a loader the game registers, its stones' materials loading with it. The next is loaded ahead while a
//   yard is played, under a loading screen following the progress event if it is not ready by then, and the one before
//   is unloaded once it is ready; a level that fails to load is named on screen, and the game goes on to the one after
//   it.
// - Music: a streamed loop on a bus of its own, from data.pack, started once it reads ready, which plays on through every
//   load: Ogg Vorbis, and on the web Ogg Opus, which cog's build packs in its place, under its name.
// - Two lines of help, drawn in its walls' art pixels so they stay crisp at every zoom and never hide the yard: what to
//   do along the top wall, right of the lives, and the controls along the bottom one. The level's name and the score
//   at the floor's top corners, and the prompt and the loading screen in its middle, in the same font as a distance
//   field, outlined.
// - Standing stones, the built-in cube and sphere in lit materials, drawn in perspective between the floor and the
//   sprites, lit by the moon, by the lamplighter's lantern as it passes, and by the night's ambient light.
//
// Every sprite is drawn in code by loaders the game registers, into one atlas, gotten by id while it still loads; the
// effects are synthesised in code. Its files are in data/, packed into data.pack, which the game mounts: Micro 5, a
// pixel font under the SIL Open Font License, with its licence and where it came from; the levels and their maps; and
// the music, Night Rounds, made for it by music.py beside this file.
//
// Built with GAME_MCP, a flag of its own that cog's build sets with -Dmcp, an agent can play it, by cog's tools and
// one of the game's own (mcp.c). Without it, as players get it, the game carries none of that. Built with
// GAME_PROFILING, which -Dprofiling sets, alone or beside it, cog counts what each frame costs, which core_metrics tells
// an agent.

#include "game.h"

const cog_core_api *core_api;
const cog_platform_api *platform_api;
const cog_fs_api *fs_api;
const cog_gfx_api *gfx_api;
const cog_audio_api *audio_api;
const cog_ecs_api *ecs_api;
const cog_scene_api *scene_api;
const cog_ui_api *ui_api;
#ifdef GAME_MCP
const cog_mcp_api *mcp_api;
#endif

int main(void) {
    cog_plugin_register_builtins();
#ifdef GAME_PROFILING
    cog_core_metrics_register(); // before MCP and before the game gets core_api
#endif
    // Its effects are WAVs and its music, under one name in every build, Opus on the web and Vorbis elsewhere, so each
    // build links the decoders of its own and no other.
    cog_decoder_register_wav();
#ifdef __wasm__
    cog_decoder_register_opus();
#else
    cog_decoder_register_vorbis();
#endif
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    fs_api = cog_fs_api_get();
    gfx_api = cog_gfx_api_get();
    audio_api = cog_audio_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    ui_api = cog_ui_api_get();
#ifdef GAME_MCP
    // MCP after the composition, then cog's tools and the game's own, all before cog_run.
    cog_mcp_builtin_register(0, "wickwalk",
                             "Wickwalk: walk a yard at night and light its five lanterns, which ends the level 90 "
                             "updates after the last is lit, and keep away from the wisps, whose touch costs a life. "
                             "Click Play first. W, A, S and D walk while they are held. A left click throws a spark "
                             "at the cursor, one at a time, which flies for up to 90 updates and lights the first "
                             "lantern it reaches.");
    cog_plugin_register_builtin_mcp_tools();
    mcp_api = cog_mcp_api_get();
    yard_tool_register();
#endif
    // The game's data, its font, levels and music, packed at build time into data.pack, which ships beside it; it
    // loads on its first read, from the disk beneath it.
    game_start(fs_api->create_pack("data.pack"));
    cog_run();
    return 0;
}

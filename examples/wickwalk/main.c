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
// - H draws every hitbox. F11, or Alt+Enter, toggles fullscreen. Closing the window, or Cmd-Q, ends it.
// - Three levels, played in turn and round again with more wisps each round, each a level file and a map read from
//   data.pack by a loader the game registers, its stones' materials loading with it. The next loads under a loading
//   screen following the progress event, and the one before is unloaded once it is ready; a level that fails to load
//   is named on screen, and the game goes on to the one after it.
// - Music: a streamed Ogg Vorbis loop on a bus of its own, from data.pack, started once it reads ready, which plays on
//   through every load.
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

#include "game.h"

int main(void) {
    game_start();
    cog_run();
    return 0;
}

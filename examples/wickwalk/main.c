// Wickwalk, cog's release game: one small game exercising the whole release at once. A lamplighter walks a walled yard
// at night, lighting its five lanterns with sparks while shadow wisps drift about it. Light them all and the next yard
// has one wisp more; a wisp's touch costs a life, and losing the last lays the yard out again.
//
// - WASD or the arrows walk, by key position, so they work on every keyboard layout.
// - A left click throws a spark at the cursor. It crackles as it flies, and the crackle follows it from side to side.
//   It lights the first dark lantern it reaches, with a chime; the last one rings an arpeggio.
// - A wisp's touch thuds, tints the lamplighter red for a second, during which wisps pass through it, and puts out one
//   of the flames on the wall at the top left.
// - H draws every hitbox. F11, or Alt+Enter, toggles fullscreen. Closing the window, or Cmd-Q, ends it.
// - Two lines of help, drawn in its walls' art pixels so they stay crisp at every zoom and never hide the yard: what to
//   do along the top wall, right of the lives, and the controls along the bottom one.
//
// Every sprite is drawn in code by loaders the game registers, into one atlas, gotten by id while it still loads; the
// effects are synthesised in code. The help's font is its one file: Micro 5, a pixel font under the SIL Open Font
// License, in data/fonts/ with its licence and where it came from, packed into data.pack, which the game mounts.

#include "game.h"

int main(void) {
    game_start();
    cog_run();
    return 0;
}

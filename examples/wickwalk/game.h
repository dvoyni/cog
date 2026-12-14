// Wickwalk, cog's release game: a lamplighter lights the lanterns of a walled yard at night while shadow wisps drift
// about it. What its files share, and what its tests read: the yard's measures, the game's state, and the calls that
// set it up. main.c runs it with cog_run; its tests, in cog's tests/wickwalk/, with cog_test_run instead.

#pragma once

#include <cog.h>

// Updates per second; each moves the game on by one step of 1/RATE seconds.
enum { RATE = 60 };

// The yard in art pixels, its walls included, +Y up, the origin at its centre. The camera shows all of it at the largest
// whole zoom that fits the window, so every art pixel is a square of screen pixels.
enum { YARD_WIDTH = 320, YARD_HEIGHT = 180, WALL = 8 };

// The lamplighter walks this many art pixels a second, in any of eight directions.
constexpr float WALK_SPEED = 90;

enum { LIVES = 3, LANTERNS = 5, MOST_WISPS = 8 };

// The lamplighter's walk: a sheet whose loader draws its frames into sub-ids and makes the flipbook of them into the
// sheet's own id, each frame shown for its duration in seconds.
#define WALK_SHEET "art/lamplighter.sheet"
enum { WALK_FRAMES = 4 };
extern const float walk_durations[WALK_FRAMES];

// Colours tests look for: the lamplighter's cloak, in the middle of every frame of the walk; the yard wall's outermost
// pixels; and the night outside the yard, which the camera clears to.
extern const cog_color cloak_color, wall_outline_color, night_color;

// The help the walls show, each line a text node under the stage, so it is drawn in art pixels at the zoom: what to do
// along the top wall, right of the lives, and the controls along the bottom one. Its font is the game's one file, a
// pixel font read from data.pack, whose em is FONT_PIXELS design pixels: drawn at that size in art pixels, each of
// its pixels is one art pixel, crisp at every zoom.
#define HELP_FONT "fonts/Micro5-Regular.ttf"
enum { FONT_PIXELS = 11 };
extern const char goal_text[], controls_text[];
extern const cog_color goal_color, controls_color;
extern const cog_gfx_text_style help_style;   // each line's block hangs from its node at the middle of its top edge
extern const cog_vec2 goal_at, controls_at;   // where the lines' nodes are, in art pixels

// Something in the yard: its node, its place in art pixels and its velocity in art pixels a second.
typedef struct thing {
    cog_node node;
    cog_vec2 at, velocity;
} thing;

typedef struct game_state {
    cog_scene scene;
    cog_node camera, stage;   // the stage is scaled by the zoom; everything in the yard is under it
    int zoom;
    uint32_t yard;            // which yard, from 1; each adds a wisp and lays its lanterns out anew

    thing player;
    bool walking, facing_left;
    int lives, hurt;          // hurt: the updates left during which a hit tints the player and wisps pass through
    cog_animation walk;

    thing lanterns[LANTERNS];
    bool lit[LANTERNS];
    int lit_count, cleared;   // cleared: the updates left before the next yard, once every lantern is lit

    thing wisps[MOST_WISPS];
    int wisp_count;

    thing spark;              // thrown at the cursor; its crackle follows it
    int spark_left;           // updates before it fizzles; 0 while none flies
    cog_voice crackle;

    cog_node life_icons[LIVES];
    bool hitboxes;            // H draws every hitbox

    cog_gfx_font font;        // HELP_FONT
    cog_node goal, controls;  // the help's two lines

    cog_bus effects;
    struct {
        cog_sound hit, light, clear, crackle;
    } sounds;
} game_state;

extern game_state game;

// Sets everything up as main() does before cog_run: the window, the loaders, the effects, the scene and the update.
void game_start(void);

// art.c: registers the loaders that draw the game's sprites into the atlas.
void art_register(cog_gfx_atlas atlas);

// sounds.c: the effects, made in code and decoded up front.
cog_sound sound_hit(void);
cog_sound sound_light(void);
cog_sound sound_clear(void);
cog_sound sound_crackle(void);   // loops without a seam

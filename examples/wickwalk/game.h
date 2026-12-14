// Wickwalk, cog's release game: a lamplighter lights the lanterns of a walled yard at night while shadow wisps drift
// about it. What its files share, and what its tests read: the yard's measures, its levels, the game's state, and the
// calls that set it up. main.c runs it with cog_run; its tests, in cog's tests/wickwalk/, with cog_test_run instead.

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
// along the top wall, right of the lives, and the controls along the bottom one. Its font is a pixel font read from
// data.pack, whose em is FONT_PIXELS design pixels: drawn at that size in art pixels, each of its pixels is one art
// pixel, crisp at every zoom.
#define HELP_FONT "fonts/Micro5-Regular.ttf"
enum { FONT_PIXELS = 11 };

// The same font as a distance field, made from the same file by the same loader into a sub-id, so it takes an
// outline: the level's name and the score at the floor's top corners, and the message in its middle, in art pixels at
// HUD_SIZE, each design pixel two art pixels, in hud_color outlined in hud_outline_color.
#define HUD_FONT HELP_FONT "#distance-field"
enum { HUD_SIZE = 2 * FONT_PIXELS };
extern const cog_color hud_color, hud_outline_color;
extern const cog_gfx_text_style score_style;   // its block hangs from its node at its top right
extern const cog_vec2 score_at;                // where the score's node is, in art pixels
extern const char goal_text[], controls_text[];
extern const cog_color goal_color, controls_color;
extern const cog_gfx_text_style help_style;   // each line's block hangs from its node at the middle of its top edge
extern const cog_vec2 goal_at, controls_at;   // where the lines' nodes are, in art pixels

// The levels, played in this order and round again, each an id that levels.c's loader makes from data.pack: a level
// file of settings, which names the level's map, read with cog_resource_read, and its stones' materials, which load
// with it as its dependencies. The level is CPU data holding a level, below.
enum { LEVEL_COUNT = 3 };
extern const char *const level_ids[LEVEL_COUNT];

// A map is MAP_ROWS lines of MAP_COLUMNS cells, each MAP_CELL art pixels square, laid over the yard's floor around its
// centre: '.' is floor, 'L' a lantern, 'C' a cube stone and 'O' a sphere stone.
enum { MAP_COLUMNS = 19, MAP_ROWS = 10, MAP_CELL = 16, MOST_STONES = 8 };

// The yard's standing stones: built-in meshes lit by the moon and the lamplighter's lantern, drawn by a perspective
// camera between the floor and the sprites. Each shape has its level's material, a cog:shaders/lit material by name.
typedef enum stone_shape { STONE_CUBE, STONE_SPHERE, STONE_SHAPES } stone_shape;
enum { STONE_SIZE = 12 };   // a cube's side and a sphere's diameter, in art pixels

typedef struct stone {
    stone_shape shape;
    cog_vec2 at;
} stone;

typedef struct level {
    char name[32];
    int wisps;                               // in its first round; each round after adds one
    float wisp_speed;                        // art pixels a second, in its first round; each round after adds 4
    cog_vec2 lanterns[LANTERNS];             // in the map's order, row by row
    stone stones[MOST_STONES];
    int stone_count;
    cog_material materials[STONE_SHAPES];    // its dependencies, by shape
} level;

// The camera layers: the floor, drawn first by an orthographic camera; the stones, by the perspective one; and the
// sprites and text over them, by the last, orthographic again.
enum { LAYER_SPRITES = 1, LAYER_FLOOR = 2, LAYER_STONES = 4 };

// The music: a streamed Ogg Vorbis loop from data.pack, on a bus of its own.
#define MUSIC "music/night-rounds.ogg"

// Something in the yard: its node, its place in art pixels and its velocity in art pixels a second.
typedef struct thing {
    cog_node node;
    cog_vec2 at, velocity;
} thing;

typedef struct game_state {
    cog_scene scene;
    cog_node camera, stage;   // the stage is scaled by the zoom; everything in the yard is under it
    cog_node floor_camera, stone_camera;
    int zoom;
    cog_size fitted_size;     // the window's size the cameras and the stage were last fitted to
    uint32_t yard;            // which yard, from 1: each cleared moves on to the next level

    // The level played, an index into level_ids, -1 before the first is ready, and its data.
    int level_index;
    level level;
    int loading_index;        // the level loading, -1 while none
    int failure_notice_left;  // updates left showing that a level failed, before the next one loads
    int failed_in_a_row;      // levels failed since one was ready
    bool resources_loading;   // as the last progress event gave it
    float resources_progress;

    cog_node stones[MOST_STONES];
    cog_node moon, lantern_light;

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

    cog_fs data_pack;         // mounted over the disk at the root
    cog_gfx_font hud_font;    // HUD_FONT
    uint32_t score;           // 10 a lantern lit
    bool walked;              // since the yard was laid out; until then the message prompts the keys that walk
    cog_node level_name, score_text, message;
    char score_line[32], message_line[96];   // what score_text and message show; message_line is empty while hidden

    cog_bus effects, music_bus;
    cog_sound music;
    cog_voice music_voice;    // 0 until the music is ready and plays
    struct {
        cog_sound hit, light, clear, crackle;
    } sounds;
} game_state;

extern game_state game;

// Sets everything up as main() does before cog_run: the window, the loaders, the effects, the music, the scene and the
// update, and starts loading the first level.
void game_start(void);

// Starts loading level_ids[index], under the loading screen; the update lays it out once it is ready, unloading the
// level before it, or shows that it failed and goes on to the next.
void level_load(int index);

// levels.c: registers the loaders of the levels and of their stones' materials.
void levels_register(void);

// art.c: registers the loaders that draw the game's sprites into the atlas.
void art_register(cog_gfx_atlas atlas);

// sounds.c: the effects, made in code and decoded up front.
cog_sound sound_hit(void);
cog_sound sound_light(void);
cog_sound sound_clear(void);
cog_sound sound_crackle(void);   // loops without a seam
cog_sound music_get(void);       // MUSIC, streamed by a loader of its own, which it registers

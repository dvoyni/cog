// Wickwalk, cog's release game: a lamplighter lights the lanterns of a walled yard at night while shadow wisps drift
// about it. What its files share, and what its tests read: the yard's measures, its levels, the game's state, and the
// calls that set it up. main.c runs it with cog_run; its tests, in cog's tests/wickwalk/, with cog_test_run instead.

#pragma once

#include <cog.h>

// The core, the platform, the files, the gfx, the audio, the ecs, the scene and the ui every file calls through: main.c
// gets them right after the composition; the tests' harness fills its own.
extern const cog_core_api *core_api;
extern const cog_platform_api *platform_api;
extern const cog_fs_api *fs_api;
extern const cog_gfx_api *gfx_api;
extern const cog_audio_api *audio_api;
extern const cog_ecs_api *ecs_api;
extern const cog_scene_api *scene_api;
extern const cog_ui_api *ui_api;
extern const cog_mcp_api *mcp_api;   // in a build with GAME_MCP alone, for mcp.c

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
// file of settings, which names the level's map, read with fs_api->resource_read, and its stones' materials,
// which load with it as its dependencies. The level is CPU data holding a level, below.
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

// The camera layers: the floor, drawn first by an orthographic camera; the stones, by the perspective one; the sprites
// and text over them, by a third, orthographic again; and the menus over everything, by the last, whose unit is an art
// pixel at the zoom.
enum { LAYER_SPRITES = 1, LAYER_FLOOR = 2, LAYER_STONES = 4, LAYER_MENUS = 8 };

// The music: a loop from data.pack, streamed, on a bus of its own. The web's pack holds night-rounds.@web.ogg under this
// name, Opus in the Vorbis's place, by the resource set "web".
#define MUSIC "music/night-rounds.ogg"

// Progress: saved to SAVE_PATH as the app suspends, when a quit is asked to save and on Quit to title, and read as the
// game starts.
// The folder it goes to, in the user's data folder, is named after APP_NAME, which must never change, or players lose
// their saves. It holds the level, the yard and the score as the yard began, so a new run lays that yard out again.
#define APP_NAME "wickwalk"
#define SAVE_PATH "saves/progress.txt"

// The game's own components, beside scene's on the entities. A thing is in the yard: its place in art pixels and its
// velocity in art pixels a second; the lamplighter, the lanterns, the wisps and the spark are each one. A hitbox is
// half a thing's size either side of its place, for what it touches, and the colour H draws it in. A lantern says
// whether it is lit; a wisp is a tag; and a stone carries its level's stone.
typedef struct thing {
    cog_vec2 at, velocity;
} thing;

typedef struct hitbox {
    cog_vec2 half;
    cog_color color;
} hitbox;

typedef struct lantern {
    bool lit;
} lantern;

// A chunk's entity ids, the column before its terms'.
static inline const cog_entity *chunk_entities(const cog_chunk *chunk) {
    return (const cog_entity *)((const char *)chunk->base + chunk->offsets[0]);
}

// A thing's component, for the game and its tests: NULL for an entity without one, a stale one among them. Valid
// until the world's next drain or scene update, as ecs_api->entity_write's.
thing *thing_of(cog_entity entity);

// controls.c: what the player asks of an update, from the keys and the mouse, any gamepad and the touch controls.
//
// - Keys and mouse: WASD or the arrows walk and a left click throws a spark at the cursor; Esc or P pause; at the close
//   prompt, Y or Enter saves and quits, N quits and Esc plays on.
// - A gamepad, of the standard layout: the left stick or the D-pad walks, south throws a spark the way the lamplighter
//   faces, and start pauses; at the close prompt, south saves and quits, west quits and east plays on.
// - Touch: a stick in the safe area's lower left corner walks while a finger drags it, and a button in its lower right
//   throws a spark the way the lamplighter faces, each read by its finger's id, so both work at once. At the close
//   prompt, a tap on the left half saves and quits, and one on the right half plays on.
// - F9, or three fingers down at once, loses the GPU device, as platform_api->test_lose_device does, to check the game survives.
//
// While a menu shows, ui reads the keys, the gamepads and the pointer (menus.c): an update in which ui read its
// bindings, or the pointer was on a menu, reads none of them, so a press answering a menu never also acts in the yard.
typedef enum input_method { INPUT_KEYS, INPUT_GAMEPAD, INPUT_TOUCH } input_method;

typedef struct controls {
    cog_vec2 way;          // the way to walk, a unit vector, or {0, 0} to stand
    bool act;              // throw a spark
    bool aimed;            // with act, from a click: at target, a window pixel; else the way the lamplighter faces
    cog_vec2 target;
    bool pause;            // pause, while playing
    bool save, quit, back; // at the close prompt: save and quit, quit without saving, or play on
    bool lose_device;
} controls;

// The touch controls, each a disc of CONTROL_PIXELS art pixels drawn at CONTROL_SCALE times the zoom, so they stay
// crisp, CONTROL_MARGIN of the same pixels inside the safe area. A finger going down within CONTROL_REACH times a
// control's radius of its middle takes it. button_color fills the button's middle.
enum { CONTROL_PIXELS = 16, CONTROL_SCALE = 2, CONTROL_MARGIN = 4, LOSS_FINGERS = 3 };
constexpr float CONTROL_REACH = 1.5f, STICK_DEAD_ZONE = 0.25f;
#define LOSS_KEY COG_KEY_F9
extern const cog_color button_color;

typedef struct touch_controls {
    bool shown;                 // since the first touch, and from the start on phones
    cog_rect fitted_area;       // the safe area they were last placed in
    cog_size fitted_size;
    int fitted_zoom;
    cog_vec2 stick_at, button_at;   // their middles, in window pixels
    float radius;               // in window pixels
    bool stick_held, button_held;
    uint64_t stick_finger, button_finger;   // the ids of the fingers holding them
    cog_entity stick, knob, button;
} touch_controls;

// Records the touch controls' entities into buffer, hidden until the first touch but on phones, where they show once
// it is drained.
void controls_create(cog_command_buffer buffer);
// Shows the touch controls, or hides them; their entities alive.
void controls_show_touch(bool shown);
// Reads what the player asks of this update, placing the touch controls in the window's safe area first.
controls controls_read(void);
// The line of help naming the controls of the input last used, the settings' list of them, and the close prompt's
// message.
const char *controls_help(void);
const char *controls_list(void);
const char *controls_close_message(void);
// A hit felt: the gamepads rumble and the phone vibrates.
void controls_feel_hit(void);

// menus.c: the title screen, the pause menu and the settings, each a panel of ui elements under a camera of their own,
// over a dimmed yard, and a focus keeper, so the keys and the gamepads move between its buttons and Esc, P, east or
// start dismiss it. They hold the yard still while one shows.
//
// - The title, as the game starts and after Quit to title: Play, Settings and Quit, Quit hidden on iOS and the web,
//   where a game never quits. The level goes on loading under it.
// - The pause menu, from Esc, P or start, losing focus, coming back from the background or a pad leaving: Resume,
//   Restart, which lays the yard out again with the score it began with, and Quit to title, which saves first.
// - The settings, from the title: the music's and the effects' volumes as sliders, each moved by a click on its track,
//   by dragging its thumb, or focused, by left and right, and the controls of the input last used.
//
// A touch drives the mouse while a menu shows, so a tap is a click, and only then.
typedef enum menu { MENU_NONE, MENU_TITLE, MENU_PAUSE, MENU_SETTINGS } menu;

// What a menu chose that the game does; the menus close themselves, open the settings and move their sliders.
typedef enum menu_choice { CHOICE_NONE, CHOICE_RESTART, CHOICE_QUIT_TO_TITLE, CHOICE_QUIT } menu_choice;

enum { VOLUME_STEPS = 10 };   // a volume's steps from silent to whole, one by each left or right

typedef struct slider {
    cog_entity row, track, thumb;   // row: focusable and adjustable; track: a target; thumb: draggable
    float value;                    // 0 to 1
    cog_bus bus;                    // whose volume it sets
} slider;

typedef struct menus {
    cog_entity camera;
    cog_entity title, pause, settings;   // their roots, each dimming the yard, its panel in its middle
    // The buttons, quit hidden where a game never quits.
    cog_entity play, open_settings, quit, resume, restart, quit_to_title, back;
    slider music, sound;
    cog_gfx_text controls;          // the settings' list of controls
    char controls_list[160];        // what it shows
} menus;

// Records the menus into buffer, the title showing; ui is made already.
void menus_create(cog_command_buffer buffer);
// Shows a menu, or none, holding the yard still while one shows, every menu hidden while the close prompt shows.
void menus_show(menu shown);
// Answers what ui told the menus this update, doing what is theirs: what is left for the game.
menu_choice menus_react(void);
// Fits the menus' camera to the window: an art pixel at the zoom.
void menus_fit(void);

typedef struct game_state {
    // The world holds everything the game shows and the things in its yard; the scene draws it.
    cog_world world;
    cog_scene scene;
    cog_ui ui;                // the menus'
    struct {
        cog_component thing, hitbox, lantern, wisp, stone;
    } components;
    // Its kept queries: every thing's transform, placed from it; the wisps, the lanterns and the stones; and every
    // hitbox.
    struct {
        cog_query placed, wisps, lanterns, stones, hitboxes;
    } queries;
    cog_entity camera, stage;   // the stage is scaled by the zoom; everything in the yard is a node under it
    cog_entity floor_camera, stone_camera;
    // Nodes under the stage, each the parent of what is spawned into it, in the order they draw: the lanterns, the
    // wisps and the spark, the lamplighter between the first two.
    cog_entity lanterns, wisps, sparks;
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

    cog_entity moon, lantern_light;

    cog_entity player;        // a thing, from the start
    bool walking, facing_left;
    int lives, hurt;          // hurt: the updates left during which a hit tints the player and wisps pass through
    cog_animation walk;

    int lit_count, cleared;   // cleared: the updates left before the next yard, once every lantern is lit

    cog_entity spark;         // thrown at the cursor, a thing while it flies, its crackle following it; {0} while none
    int spark_left;           // updates before it fizzles; 0 while none flies
    cog_voice crackle;

    cog_entity life_icons[LIVES];
    bool hitboxes;            // H draws every hitbox

    cog_gfx_font font;               // HELP_FONT
    cog_gfx_text controls;           // the help's line of controls, which names the input last used

    cog_gfx_font hud_font;    // HUD_FONT
    uint32_t score;           // 10 a lantern lit
    bool walked;              // since the yard was laid out; until then the message prompts the keys that walk
    cog_gfx_text level_name, score_text, message;
    char score_line[32], message_line[96];   // what score_text and message show; message_line is empty while hidden

    cog_bus effects, music_bus;
    cog_sound music;
    cog_voice music_voice;    // 0 until the music is ready and plays
    struct {
        cog_sound hit, light, clear, crackle;
    } sounds;

    // The level after the one played, loaded ahead while it is played, which a low memory warning unloads; -1 while
    // none is.
    int preloaded_index;
    cog_fs_rw saves;          // the user data folder's, mounted at "saves"
    cog_file save_read;       // the save's read as the game starts, 0 once it is done
    uint32_t yard_score;      // the score as the yard began, which a save keeps

    // What holds the yard still: the menu showing, the close prompt, and the reload after a device loss, which the
    // loading screen covers until the progress event says loading is done.
    menu menu;
    bool closing, recovering;
    struct menus menus;
    uint32_t reload_progress_events;   // the progress events heard during reloads after a device loss
    input_method input;       // the input last used, whose controls the help and the messages name
    int gamepad;              // the gamepad last used, whose name picks the prompts' button names
    cog_vec2 facing;          // the way the lamplighter last walked, a unit vector, which a spark not aimed flies
    touch_controls touch;
    char controls_line[96];   // what the controls' line of help shows
} game_state;

extern game_state game;

// Sets everything up as main() does before cog_run: mounts data, the file system holding the game's data, at the root
// over the disk, and sets up the window, the loaders, the effects, the music, the scene and the update, and starts
// loading the first level.
void game_start(cog_fs data);

// Starts loading level_ids[index], under the loading screen; the update lays it out once it is ready, unloading the
// level before it, or shows that it failed and goes on to the next.
void level_load(int index);

// mcp.c: registers the game's own tool for an agent, in a build with GAME_MCP alone, after MCP and before cog_run.
void yard_tool_register(void);

// levels.c: registers the loaders of the levels and of their stones' materials.
void levels_register(void);

// art.c: registers the loaders that draw the game's sprites into the atlas.
void art_register(cog_gfx_atlas atlas);

// sounds.c: the effects, made in code and decoded up front.
cog_sound sound_hit(void);
cog_sound sound_light(void);
cog_sound sound_clear(void);
cog_sound sound_crackle(void);   // loops without a seam

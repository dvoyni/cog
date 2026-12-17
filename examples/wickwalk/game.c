// Wickwalk's rules: the yard, the lamplighter, the lanterns, the wisps and the spark, moved by fixed steps of 1/RATE
// seconds by what the controls ask; its levels, each loaded ahead of its yard and shown under a loading screen while
// one still loads, as the music plays; the lifecycle, the pause menu, the close prompt, the save and the reload after a
// device loss; the help on its walls and the text over its floor; and the scene that shows them, its stones lit in 3D
// under its sprites, drawn by the default render.

#include "game.h"

#include <cog_test.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

game_state game;

const cog_color night_color = {8, 6, 16, 255};

// Where things may be inside the walls: half the yard's floor, either side of its centre.
static const cog_vec2 INSIDE = {YARD_WIDTH / 2 - WALL, YARD_HEIGHT / 2 - WALL};

// Half the size of each thing's sprite, which stays inside the walls, and of its hitbox.
static const cog_vec2 PLAYER_HALF = {6, 8}, WISP_HALF = {5, 5};
static const cog_vec2 PLAYER_BOX = {4, 6}, WISP_BOX = {4, 4}, LANTERN_BOX = {4, 7}, SPARK_BOX = {2, 2};

constexpr float SPARK_SPEED = 180;   // art pixels a second
enum {
    SPARK_LIFE = RATE * 3 / 2,   // updates before a spark fizzles
    HURT_TIME = RATE,            // updates a hit tints the player and lets wisps pass through
    CLEARED_TIME = RATE * 3 / 2, // updates from the last lantern lit to the next yard
    FAILED_TIME = RATE * 2,      // updates a level's failure shows before the next level loads
    LANTERN_SCORE = 10,
};

// The stones' light: the moon, from the upper left and in front, a cold white over the whole yard; the lamplighter's
// lantern, a warm point light LANTERN_HEIGHT art pixels above it reaching LANTERN_REACH, its intensity in art pixels
// squared, since a point light falls off with the distance squared; and a dim blue night as the ambient light. The
// perspective camera sees the yard from straight above through STONE_FOV.
static const cog_vec3 MOON_COLOR = {0.72f, 0.80f, 1.0f}, LANTERN_COLOR = {1.0f, 0.74f, 0.42f},
                      NIGHT_AMBIENT = {0.05f, 0.06f, 0.10f};
constexpr float MOON_INTENSITY = 1.8f, LANTERN_INTENSITY = 2400, LANTERN_HEIGHT = 18, LANTERN_REACH = 96;
constexpr float STONE_FOV = 1.0471976f;   // 60 degrees

static const cog_color WHITE = {255, 255, 255, 255}, HURT_TINT = {255, 90, 90, 255};

static cog_gfx_sprite lantern_dark, lantern_lit;

// A node under the stage drawing sprite at size: {0, 0} for its pixel size.
static cog_legacy_node sprite_node(cog_gfx_sprite sprite, cog_vec2 size) {
    cog_legacy_node node = cog_legacy_node_create(game.scene, game.stage);
    cog_legacy_node_set_sprite(node, sprite, size);
    return node;
}

// Places a thing's node on the whole art pixel nearest its place, so its pixels stay square.
static void place(const thing *t) {
    cog_legacy_node_set_position(t->node, (cog_vec3){roundf(t->at.x), roundf(t->at.y), 0});
}

static bool overlap(cog_vec2 a, cog_vec2 a_half, cog_vec2 b, cog_vec2 b_half) {
    return fabsf(a.x - b.x) < a_half.x + b_half.x && fabsf(a.y - b.y) < a_half.y + b_half.y;
}

// Pans an effect by where it happens across the yard.
static float pan_at(cog_vec2 at) {
    return cog_clamp(at.x / INSIDE.x, -1, 1) * 0.6f;
}

static void play(cog_sound sound, cog_vec2 at) {
    cog_sound_play(sound, &(cog_voice_desc){.bus = game.effects, .pan = pan_at(at)});
}

// Starts the music looping on its bus once it reads ready: a play before then is skipped, and tried again at the next
// update.
static void start_music(void) {
    if (game.music_voice.id || cog_sound_get_state(game.music) != COG_RESOURCE_READY) return;
    game.music_voice =
        cog_sound_play(game.music, &(cog_voice_desc){.bus = game.music_bus, .volume = 0.5f, .loop = true});
}

// ---- the help

const char goal_text[] = "Light all 5 lanterns with sparks. Wisps cost lives; each yard adds one.";
const char controls_text[] = "WASD/arrows: walk  Click: throw spark  H: hitboxes  F11/Alt+Enter: fullscreen";
const cog_color goal_color = {255, 222, 150, 255}, controls_color = {206, 198, 228, 255};
const cog_gfx_text_style help_style = {.size = FONT_PIXELS, .pivot = {0, 0.5f}};

// Micro 5's baseline is 8 pixels below its line's top, its ascent on whole pixels, and its glyphs reach 5 above it
// and 1 below. A baseline 2 above a wall's bottom edge puts them on the wall's 6 middle rows, between its outline and
// its inner edge: each line's top 10 above that edge. The goal's centre is midway between the lives' right end and the
// yard's right inner corner; the controls' is the yard's.
const cog_vec2 goal_at = {4 * LIVES, YARD_HEIGHT / 2 - WALL + 10}, controls_at = {0, -YARD_HEIGHT / 2 + 10};

// The help's font: its file, read from data.pack, made a pixel font, which the built-in loader of "*.ttf" would make
// a distance field. Its id is more literal than that pattern, so this loader takes it. The same file is also made a
// distance field, into HUD_FONT's sub-id, rasterized at 4 pixels a design pixel so its squares keep their corners, and
// with room for an outline of a design pixel.
static void load_font(void *, cog_resource res, const char *, cog_bytes file, bool) {
    cog_gfx_font_create(res, file, &(cog_gfx_font_desc){.rendering = COG_GFX_FONT_PIXEL, .raster_size = FONT_PIXELS});
    cog_gfx_font_create(cog_resource_id(HUD_FONT), file, &(cog_gfx_font_desc){.raster_size = 4 * FONT_PIXELS});
}

// Shows the controls of the input last used on the bottom wall.
static void show_controls_line(void) {
    const char *line = controls_help();
    if (!strcmp(line, game.controls_line)) return;
    snprintf(game.controls_line, sizeof game.controls_line, "%s", line);
    cog_legacy_node_set_text(game.controls, game.font, line, &help_style);
}

// A line of help under the stage at at, in color: laid out once the font has loaded.
static cog_legacy_node help_line(const char *text, cog_vec2 at, cog_color color) {
    cog_legacy_node node = cog_legacy_node_create(game.scene, game.stage);
    cog_legacy_node_set_text(node, game.font, text, &help_style);
    cog_legacy_node_set_text_color(node, color);
    cog_legacy_node_set_position(node, (cog_vec3){at.x, at.y, 0});
    return node;
}

// ---- the text over the floor

const cog_color hud_color = {255, 255, 255, 255}, hud_outline_color = {16, 12, 28, 255};

// The level's name hangs from the floor's top left, the score from its top right, and the message from the middle of
// its upper half.
static const cog_gfx_text_style level_name_style = {.size = HUD_SIZE, .pivot = {-0.5f, 0.5f}},
                                message_style = {.size = HUD_SIZE};
const cog_gfx_text_style score_style = {.size = HUD_SIZE, .pivot = {0.5f, 0.5f}};
static const cog_vec2 level_name_at = {-YARD_WIDTH / 2 + WALL + 4, YARD_HEIGHT / 2 - WALL - 2}, message_at = {0, 36};
const cog_vec2 score_at = {YARD_WIDTH / 2 - WALL - 4, YARD_HEIGHT / 2 - WALL - 2};

// A node of text in the HUD's font under the stage at at, outlined; the text is set later.
static cog_legacy_node hud_text(cog_vec2 at) {
    cog_legacy_node node = cog_legacy_node_create(game.scene, game.stage);
    cog_legacy_node_set_text(node, game.hud_font, "", &message_style);
    cog_legacy_node_set_text_color(node, hud_color);
    cog_legacy_node_set_text_outline(node, hud_outline_color, 1.0f / FONT_PIXELS);
    cog_legacy_node_set_position(node, (cog_vec3){at.x, at.y, 0});
    return node;
}

// Shows text in the message, or hides it for "".
static void show_message(const char *text) {
    if (!strcmp(text, game.message_line)) return;
    snprintf(game.message_line, sizeof game.message_line, "%s", text);
    cog_legacy_node_set_visible(game.message, text[0]);
    if (text[0]) cog_legacy_node_set_text(game.message, game.hud_font, text, &message_style);
}

static void show_score(void) {
    char line[sizeof game.score_line];
    snprintf(line, sizeof line, "Score %u", (unsigned)game.score);
    if (!strcmp(line, game.score_line)) return;
    memcpy(game.score_line, line, sizeof line);
    cog_legacy_node_set_text(game.score_text, game.hud_font, line, &score_style);
}

// Until the lamplighter first walks in a yard, the message says how, by the input last used: the keys that walk, by
// position, as the keyboard's layout labels them, W, A, S and D on QWERTY, Z, Q, S and D on AZERTY; the stick; or the
// touch controls' stick.
static void prompt_walk(void) {
    char prompt[sizeof game.message_line];
    if (game.input == INPUT_GAMEPAD) snprintf(prompt, sizeof prompt, "Tilt the stick to walk");
    else if (game.input == INPUT_TOUCH) snprintf(prompt, sizeof prompt, "Drag the stick to walk");
    else
        snprintf(prompt, sizeof prompt, "Press %s %s %s %s to walk", cog_key_get_label(COG_KEY_W),
                 cog_key_get_label(COG_KEY_A), cog_key_get_label(COG_KEY_S), cog_key_get_label(COG_KEY_D));
    show_message(prompt);
}

// ---- the spark

static void end_spark(void) {
    game.spark_left = 0;
    cog_legacy_node_set_visible(game.spark.node, false);
    cog_legacy_node_set_sound_emitter(game.spark.node, (cog_voice){});
    cog_voice_stop(game.crackle, 0.05f);
    game.crackle = (cog_voice){};
}

// Throws a spark from the lamplighter toward target, crackling as it flies: its voice follows its node.
static void throw_spark(cog_vec2 target) {
    cog_vec2 toward = cog_vec2_normalize(cog_vec2_sub(target, game.player.at));
    if (toward.x == 0 && toward.y == 0) return;
    game.spark.at = game.player.at;
    game.spark.velocity = cog_vec2_scale(toward, SPARK_SPEED);
    game.spark_left = SPARK_LIFE;
    place(&game.spark);
    cog_legacy_node_set_visible(game.spark.node, true);
    game.crackle = cog_sound_play(game.sounds.crackle, &(cog_voice_desc){
        .bus = game.effects, .volume = 0.7f, .loop = true, .spatial = true,
        .position = cog_mat4_transform_point(cog_legacy_node_get_world_transform(game.spark.node), (cog_vec3){}),
        .min_distance = 120, .max_distance = 2000});
    cog_legacy_node_set_sound_emitter(game.spark.node, game.crackle);
}

// Moves the spark on a step: it fizzles at the walls or when its time is up, and lights the first dark lantern it
// reaches, ending there.
static void fly_spark(void) {
    if (!game.spark_left) return;
    game.spark.at = cog_vec2_add(game.spark.at, cog_vec2_scale(game.spark.velocity, 1.0f / RATE));
    place(&game.spark);
    if (--game.spark_left == 0 || fabsf(game.spark.at.x) > INSIDE.x || fabsf(game.spark.at.y) > INSIDE.y) {
        end_spark();
        return;
    }
    for (int i = 0; i < LANTERNS; i++) {
        if (!overlap(game.spark.at, SPARK_BOX, game.lanterns[i].at, LANTERN_BOX)) continue;
        if (!game.lit[i]) {
            game.lit[i] = true;
            game.lit_count++;
            game.score += LANTERN_SCORE;
            cog_legacy_node_set_sprite(game.lanterns[i].node, lantern_lit, (cog_vec2){0, 0});
            play(game.sounds.light, game.lanterns[i].at);
            if (game.lit_count == LANTERNS) {
                game.cleared = CLEARED_TIME;
                play(game.sounds.clear, (cog_vec2){0, 0});
            }
        }
        end_spark();
        return;
    }
}

// ---- the yard

// A place inside the walls at least margin from them and at least apart from the centre, where the rng finds one; the
// last it tried otherwise.
static cog_vec2 free_place(cog_rng *rng, int margin, float apart) {
    cog_vec2 at = {};
    for (int tries = 0; tries < 100; tries++) {
        at = (cog_vec2){(float)cog_rng_range(rng, -(int)INSIDE.x + margin, (int)INSIDE.x - margin),
                        (float)cog_rng_range(rng, -(int)INSIDE.y + margin, (int)INSIDE.y - margin)};
        if (cog_vec2_length(at) >= apart) return at;
    }
    return at;
}

// A cube standing on a corner, turned toward the camera above it, then about the view, so that of the three faces in
// sight the moon lights the one toward the left most and the one toward the upper right less, and the third, toward
// the lower right, takes only the night's light and the lantern's.
static cog_quat cube_on_corner(void) {
    cog_quat tip = cog_quat_from_axis_angle((cog_vec3){1, -1, 0}, acosf(1 / sqrtf(3)));
    return cog_quat_mul(cog_quat_from_axis_angle((cog_vec3){0, 0, 1}, cog_deg_to_rad(-45)), tip);
}

// Sets the level's stones on their nodes, each of its shape's built-in mesh and its level's material, hiding the
// nodes it has no stone for.
static void set_stones(void) {
    static const char *const meshes[STONE_SHAPES] = {"cog:meshes/cube", "cog:meshes/sphere"};
    for (int i = 0; i < MOST_STONES; i++) {
        cog_legacy_node node = game.stones[i];
        cog_legacy_node_set_visible(node, i < game.level.stone_count);
        if (i >= game.level.stone_count) continue;
        const stone *s = &game.level.stones[i];
        cog_legacy_node_set_mesh(node, cog_mesh_get(meshes[s->shape]));
        cog_legacy_node_set_material(node, game.level.materials[s->shape]);
        cog_legacy_node_set_transform(node, (cog_vec3){s->at.x, s->at.y, 0},
                               s->shape == STONE_CUBE ? cube_on_corner() : cog_quat_identity(),
                               (cog_vec3){STONE_SIZE, STONE_SIZE, STONE_SIZE});
    }
}

// Lays yard n out from the level, the same on every run: the lanterns dark at its map's places, its wisps drifting
// from theirs, more and faster each round of the levels, and the lamplighter in the middle with every life, the
// message prompting it to walk.
static void lay_out_yard(uint32_t n) {
    cog_rng rng = cog_rng_seed(1605 + n);
    game.yard = n;
    game.lives = LIVES;
    game.hurt = 0;
    game.cleared = 0;
    game.lit_count = 0;
    game.walked = false;
    game.yard_score = game.score;
    game.player.at = (cog_vec2){0, 0};
    if (game.spark_left) end_spark();
    for (int i = 0; i < LANTERNS; i++) {
        game.lanterns[i].at = game.level.lanterns[i];
        game.lit[i] = false;
        cog_legacy_node_set_sprite(game.lanterns[i].node, lantern_dark, (cog_vec2){0, 0});
        cog_legacy_node_set_visible(game.lanterns[i].node, true);
        place(&game.lanterns[i]);
    }
    int round = (int)(n - 1) / LEVEL_COUNT;
    game.wisp_count = game.level.wisps + round < MOST_WISPS ? game.level.wisps + round : MOST_WISPS;
    for (int i = 0; i < MOST_WISPS; i++) {
        thing *w = &game.wisps[i];
        cog_legacy_node_set_visible(w->node, i < game.wisp_count);
        w->at = free_place(&rng, 8, 100);
        float angle = 6.2831853f * cog_rng_float(&rng), speed = game.level.wisp_speed + 4 * (float)round;
        w->velocity = (cog_vec2){speed * cosf(angle), speed * sinf(angle)};
        place(w);
    }
    set_stones();
}

// ---- the levels

// The progress event: everything loading, the level's map and materials with it.
static void hear_progress(void *, bool loading, float progress) {
    game.resources_loading = loading;
    game.resources_progress = progress;
    game.reload_progress_events += game.recovering;
}

// Unloads the level loaded ahead, if one is.
static void drop_preload(void) {
    if (game.preloaded_index < 0) return;
    cog_resources_unload(&level_ids[game.preloaded_index], 1);
    game.preloaded_index = -1;
}

// Loads the level after the one played ahead, so it is ready by the time the yard is cleared.
static void preload_next(void) {
    int next = (game.level_index + 1) % LEVEL_COUNT;
    if (next == game.level_index || next == game.preloaded_index) return;
    drop_preload();
    game.preloaded_index = next;
    cog_resources_load(&level_ids[next], 1);
}

void level_load(int index) {
    game.loading_index = index;
    // One loaded ahead is held already: its hold becomes the load's.
    if (index == game.preloaded_index) {
        game.preloaded_index = -1;
        return;
    }
    drop_preload();
    cog_resources_load(&level_ids[index], 1);
}

// The level loaded, ready: its data copied out, the level before it unloaded, its name shown and its first yard laid
// out. Unloading after loading keeps what both levels hold.
static void begin_level(void) {
    cog_bytes data = cog_data_get(level_ids[game.loading_index]);
    memcpy(&game.level, data.ptr, sizeof game.level);
    if (game.level_index >= 0) cog_resources_unload(&level_ids[game.level_index], 1);
    game.level_index = game.loading_index;
    game.loading_index = -1;
    game.failed_in_a_row = 0;
    cog_legacy_node_set_text(game.level_name, game.hud_font, game.level.name, &level_name_style);
    lay_out_yard(game.yard + 1);
    preload_next();
}

// The level loaded, failed: released, and shown for FAILED_TIME, before the next level loads, unless every level has
// failed since one was ready.
static void fail_level(void) {
    const char *id = level_ids[game.loading_index];
    cog_resources_unload(&id, 1);
    char failed[sizeof game.message_line];
    snprintf(failed, sizeof failed, "%s failed to load", id);
    show_message(failed);
    if (++game.failed_in_a_row < LEVEL_COUNT) game.failure_notice_left = FAILED_TIME;
    else game.loading_index = -1;
}

// The loading screen: how far everything loading has come, as the progress event last said.
static void show_loading(void) {
    char loading[sizeof game.message_line];
    snprintf(loading, sizeof loading, "Loading %d%%", (int)(100 * game.resources_progress));
    show_message(loading);
}

// Moves the level's loading on an update: whether a yard is played, false while a level loads or its failure shows.
static bool wait_for_level(void) {
    if (game.failure_notice_left) {
        if (--game.failure_notice_left == 0) level_load((game.loading_index + 1) % LEVEL_COUNT);
        return false;
    }
    if (game.loading_index < 0) return game.level_index >= 0;
    switch (cog_get_resource_state(level_ids[game.loading_index])) {
    case COG_RESOURCE_PENDING:
        show_loading();
        return false;
    case COG_RESOURCE_READY:
        begin_level();
        return true;
    case COG_RESOURCE_FAILED:
        fail_level();
        return false;
    }
    return false;
}

// Moves a wisp on a step, turning it back off the walls.
static void drift(thing *w) {
    w->at = cog_vec2_add(w->at, cog_vec2_scale(w->velocity, 1.0f / RATE));
    cog_vec2 most = cog_vec2_sub(INSIDE, WISP_HALF);
    if (fabsf(w->at.x) > most.x) {
        w->at.x = copysignf(most.x, w->at.x);
        w->velocity.x = -w->velocity.x;
    }
    if (fabsf(w->at.y) > most.y) {
        w->at.y = copysignf(most.y, w->at.y);
        w->velocity.y = -w->velocity.y;
    }
    place(w);
}

// ---- the lamplighter

// Walks the lamplighter a step the way the controls say, a unit vector. Its walk plays while it walks, it faces the
// way it last walked across, and a spark not aimed flies the way it last walked.
static void walk(cog_vec2 way) {
    bool walking = way.x != 0 || way.y != 0;
    game.walked |= walking;
    if (walking) {
        game.facing = way;
        game.player.at = cog_vec2_add(game.player.at, cog_vec2_scale(way, WALK_SPEED / RATE));
        cog_vec2 most = cog_vec2_sub(INSIDE, PLAYER_HALF);
        game.player.at.x = cog_clamp(game.player.at.x, -most.x, most.x);
        game.player.at.y = cog_clamp(game.player.at.y, -most.y, most.y);
    }
    if (walking != game.walking) {
        if (walking) cog_legacy_node_play_animation(game.player.node, game.walk, true, 0);
        else cog_legacy_node_stop_animation(game.player.node);
        game.walking = walking;
    }
    if (way.x != 0 && (way.x < 0) != game.facing_left) {
        game.facing_left = way.x < 0;
        cog_legacy_node_set_scale(game.player.node, (cog_vec3){game.facing_left ? -1 : 1, 1, 1});
    }
    place(&game.player);
}

// A wisp touching the lamplighter takes a life, tinting it red a while, during which wisps pass through it. The last
// life lost lays the yard out again.
static void touch_wisps(void) {
    if (game.hurt > 0 && --game.hurt == 0) cog_legacy_node_set_sprite_color(game.player.node, WHITE);
    if (game.hurt > 0 || game.cleared) return;
    for (int i = 0; i < game.wisp_count; i++) {
        if (!overlap(game.player.at, PLAYER_BOX, game.wisps[i].at, WISP_BOX)) continue;
        play(game.sounds.hit, game.player.at);
        controls_feel_hit();
        if (--game.lives == 0) {
            cog_legacy_node_set_sprite_color(game.player.node, WHITE);
            lay_out_yard(game.yard);
        } else {
            game.hurt = HURT_TIME;
            cog_legacy_node_set_sprite_color(game.player.node, HURT_TINT);
        }
        return;
    }
}

// ---- each update

// The window pixel under the cursor as a place in the yard, in art pixels.
static cog_vec2 to_yard(cog_vec2 pixel) {
    cog_size window = cog_get_window_size();
    return (cog_vec2){(pixel.x - (float)window.w / 2) / (float)game.zoom,
                      ((float)window.h / 2 - pixel.y) / (float)game.zoom};
}

// Fits the view to the window: the largest whole zoom at which the yard fits, so the cameras show all of it with
// square pixels; the perspective camera as far above the yard as makes one unit at its floor one pixel, as the
// orthographic cameras show it; and the lantern's light scaled with the stage.
static void fit_view(void) {
    cog_size window = cog_get_window_size();
    if (window.w == game.fitted_size.w && window.h == game.fitted_size.h) return;
    game.fitted_size = window;
    int fits = (int)fminf((float)window.w / YARD_WIDTH, (float)window.h / YARD_HEIGHT);
    if (fits < 1) fits = 1;
    game.zoom = fits;
    float zoom = (float)fits;
    cog_legacy_node_set_scale(game.stage, (cog_vec3){zoom, zoom, zoom});
    float distance = (float)window.h / 2 / tanf(STONE_FOV / 2);
    cog_legacy_node_set_position(game.stone_camera, (cog_vec3){0, 0, distance});
    cog_legacy_node_set_camera(game.stone_camera, &(cog_camera){
        .projection = COG_CAMERA_PERSPECTIVE, .fov_y = STONE_FOV, .near_plane = distance / 2, .far_plane = 2 * distance,
        .layers = LAYER_STONES, .order = 1, .keep_color = true});
    cog_legacy_node_set_light(game.lantern_light, &(cog_light){
        .type = COG_LIGHT_POINT, .color = LANTERN_COLOR, .intensity = LANTERN_INTENSITY * zoom * zoom,
        .range = LANTERN_REACH * zoom, .layers = LAYER_STONES});
}

// A hitbox in the yard, half its size either side of at, drawn through the stage's transform.
static void draw_hitbox(cog_mat4 stage, cog_vec2 at, cog_vec2 half, cog_color color) {
    cog_box box = {{at.x - half.x, at.y - half.y, 0}, {at.x + half.x, at.y + half.y, 0}};
    cog_scene_debug_box(game.scene, box, stage, color, 0);
}

static void draw_hitboxes(void) {
    cog_mat4 stage = cog_legacy_node_get_world_transform(game.stage);
    draw_hitbox(stage, game.player.at, PLAYER_BOX, (cog_color){80, 255, 120, 255});
    for (int i = 0; i < game.wisp_count; i++)
        draw_hitbox(stage, game.wisps[i].at, WISP_BOX, (cog_color){255, 80, 200, 255});
    for (int i = 0; i < LANTERNS; i++)
        draw_hitbox(stage, game.lanterns[i].at, LANTERN_BOX, (cog_color){255, 220, 80, 255});
    if (game.spark_left) draw_hitbox(stage, game.spark.at, SPARK_BOX, (cog_color){255, 255, 255, 255});
}

// ---- the lifecycle

// Saves the progress: the level, the yard and the score as the yard began. Nothing is saved before the first level,
// or where there is no user data folder.
static void save_progress(void) {
    if (game.level_index < 0 || !game.saves.id) return;
    char text[96];
    int length = snprintf(text, sizeof text, "wickwalk 1\nlevel %d\nyard %u\nscore %u\n", game.level_index,
                          (unsigned)game.yard, (unsigned)game.yard_score);
    // The data is copied at the call. Closed at once, the write still completes, and suspending and quitting wait for
    // it.
    cog_file_close(cog_file_write(SAVE_PATH, (cog_bytes){text, (size_t)length}));
}

// Starts the game from the save once its read is done, or from the first level where there is none: false until then.
static bool read_save(void) {
    if (!game.save_read.id) return true;
    cog_file_state state = cog_file_poll(game.save_read);
    if (state == COG_FILE_PENDING) return false;
    int level = 0;
    unsigned yard = 1, score = 0;
    if (state == COG_FILE_READY) {
        cog_bytes data = cog_file_get_data(game.save_read);
        char text[96] = "";
        memcpy(text, data.ptr, data.size < sizeof text - 1 ? data.size : sizeof text - 1);
        if (sscanf(text, "wickwalk 1 level %d yard %u score %u", &level, &yard, &score) != 3 || level < 0 ||
            level >= LEVEL_COUNT || yard < 1) {
            cog_log(COG_LOG_WARN, "%s is no save of Wickwalk's, so the game starts anew", SAVE_PATH);
            level = 0, yard = 1, score = 0;
        }
    }
    cog_file_close(game.save_read);
    game.save_read = (cog_file){};
    game.yard = yard - 1;   // the level laid out lays the next yard out
    game.score = score;
    level_load(level);
    return true;
}

// Pauses, or plays on. The effects pause while the yard holds still; the music plays on.
static void set_paused(bool paused) {
    game.paused = paused;
    cog_bus_set_paused(game.effects, game.paused || game.closing);
}

// Closing asks whether to save before quitting. A second close quits without saving, as Back pressed twice does on
// phones.
static void on_close(void *) {
    if (game.closing) {
        cog_quit();
        return;
    }
    game.closing = true;
    cog_bus_set_paused(game.effects, true);
}

static void answer_close(const controls *c) {
    if (c->save) save_progress();
    if (c->save || c->quit) {
        cog_quit();
    } else if (c->back) {
        game.closing = false;
        set_paused(game.paused);
    }
}

static void on_focus(void *, bool focused) {
    if (!focused) set_paused(true);
}

static void on_suspend(void *) {
    save_progress();
}

static void on_resume(void *) {
    set_paused(true);
}

// Memory is low: the level loaded ahead goes, with what only it holds; it loads again once its yard comes.
static void on_low_memory(void *) {
    drop_preload();
}

static void on_gamepad(void *, uint32_t, bool connected) {
    if (!connected) set_paused(true);
}

// The device was lost and made again: every id holding GPU objects is loading again, the atlas's sprites among them,
// and the loading screen covers it.
static void on_gfx_lost(void *) {
    game.recovering = true;
}

// ---- each update

static void update(void *) {
    fit_view();
    controls c = controls_read();
    if (cog_is_key_pressed(COG_KEY_H)) game.hitboxes = !game.hitboxes;
    bool alt = cog_is_key_down(COG_KEY_LEFT_ALT) || cog_is_key_down(COG_KEY_RIGHT_ALT);
    if (cog_is_key_pressed(COG_KEY_F11) || (alt && cog_is_key_pressed(COG_KEY_ENTER)))
        cog_set_window_fullscreen(!cog_is_window_fullscreen());
    if (c.lose_device) cog_test_lose_device();
    start_music();
    show_score();
    show_controls_line();
    if (!read_save()) return;
    // The close prompt, the pause menu and the loading screen of a reload hold the yard still, in that order.
    if (game.closing) {
        show_message(controls_close_message());
        answer_close(&c);
        return;
    }
    if (c.pause) set_paused(!game.paused);
    if (game.paused) {
        show_message(controls_pause_message());
        return;
    }
    // The reload's loading screen shows until the update whose progress event says it is done, that one included.
    if (game.recovering) {
        show_loading();
        game.recovering = game.resources_loading;
        return;
    }
    // While a level loads, or its failure shows, the yard holds still.
    if (!wait_for_level()) return;

    if (game.cleared && --game.cleared == 0) {
        level_load((game.level_index + 1) % LEVEL_COUNT);
        return;
    }
    walk(c.way);
    if (!game.walked) prompt_walk();
    else show_message("");
    cog_legacy_node_set_position(game.lantern_light, (cog_vec3){game.player.at.x, game.player.at.y, LANTERN_HEIGHT});
    if (c.act && !game.spark_left)
        throw_spark(c.aimed ? to_yard(c.target) : cog_vec2_add(game.player.at, game.facing));
    fly_spark();
    for (int i = 0; i < game.wisp_count; i++) drift(&game.wisps[i]);
    touch_wisps();
    for (int i = 0; i < LIVES; i++) cog_legacy_node_set_visible(game.life_icons[i], i < game.lives);
    if (game.hitboxes) draw_hitboxes();
}

void game_start(cog_fs data) {
    cog_set_window_title("Wickwalk");
    cog_set_window_size((cog_size){1280, 720});
    cog_set_window_min_size((cog_size){YARD_WIDTH, YARD_HEIGHT});
    cog_set_window_orientation(COG_ORIENTATION_LANDSCAPE);
    cog_set_update_rate(RATE, 0);

    // One atlas, sampled nearest for pixel art, which the game's loaders draw every sprite into by id.
    art_register(cog_gfx_atlas_create(cog_new_resource_id(), &(cog_gfx_atlas_desc){
        .format = COG_GFX_FORMAT_RGBA8_SRGB, .filter = COG_GFX_FILTER_NEAREST}));
    lantern_dark = cog_gfx_sprite_get("art/lantern");
    lantern_lit = cog_gfx_sprite_get("art/lantern-lit");
    game.walk = cog_animation_get(WALK_SHEET);

    // The game's data, mounted over the disk before anything reads it.
    cog_fs_mount_read_only(data, "", 10);
    cog_on_resource_request(HELP_FONT, true, load_font, nullptr);
    game.font = cog_gfx_font_get(HELP_FONT);
    game.hud_font = cog_gfx_font_get(HUD_FONT);
    levels_register();
    cog_on_resource_progress(hear_progress, nullptr);

    // Saves go to the game's own folder in the user's data folder, mounted at "saves" and asked before anything else.
    // Where there is none, the game plays without saves.
    game.saves = cog_fs_rw_create_disk(APP_NAME, "");
    if (game.saves.id) cog_fs_mount_read_write(game.saves, "saves", 100);

    game.effects = cog_bus_create((cog_bus){});
    game.sounds.hit = sound_hit();
    game.sounds.light = sound_light();
    game.sounds.clear = sound_clear();
    game.sounds.crackle = sound_crackle();
    game.music_bus = cog_bus_create((cog_bus){});
    game.music = music_get();

    // One unit is one screen pixel, the origin at the window's centre, +Y up; the stage scales art pixels by the zoom.
    // Three cameras draw in turn: the floor, the stones in perspective over it, and the sprites and text over both.
    // The last is the listener the spark's crackle is heard from, and the one the hitboxes are drawn by.
    game.scene = cog_scene_create(cog_world_create());
    cog_scene_set_ambient_light(game.scene, NIGHT_AMBIENT);
    cog_scene_set_debug_layers(game.scene, LAYER_SPRITES);
    game.floor_camera = cog_legacy_node_create(game.scene, (cog_legacy_node){});
    cog_legacy_node_set_camera(game.floor_camera, &(cog_camera){
        .projection = COG_CAMERA_ORTHOGRAPHIC, .layers = LAYER_FLOOR, .clear_color = night_color});
    game.stone_camera = cog_legacy_node_create(game.scene, (cog_legacy_node){});
    game.camera = cog_legacy_node_create(game.scene, (cog_legacy_node){});
    cog_legacy_node_set_camera(game.camera, &(cog_camera){
        .projection = COG_CAMERA_ORTHOGRAPHIC, .layers = LAYER_SPRITES, .order = 2, .keep_color = true});
    cog_legacy_node_set_sound_listener(game.camera, true);
    game.stage = cog_legacy_node_create(game.scene, (cog_legacy_node){});

    // The moon shines down its node's -Z axis, turned toward the lower right and away from the camera.
    game.moon = cog_legacy_node_create(game.scene, (cog_legacy_node){});
    cog_legacy_node_set_rotation(game.moon, cog_quat_from_axis_angle((cog_vec3){-1, -1, 0}, acosf(1 / sqrtf(3))));
    cog_legacy_node_set_light(game.moon, &(cog_light){
        .type = COG_LIGHT_DIRECTIONAL, .color = MOON_COLOR, .intensity = MOON_INTENSITY, .layers = LAYER_STONES});
    game.lantern_light = cog_legacy_node_create(game.scene, game.stage);
    for (int i = 0; i < MOST_STONES; i++) {
        game.stones[i] = cog_legacy_node_create(game.scene, game.stage);
        cog_legacy_node_set_layers(game.stones[i], LAYER_STONES);
        cog_legacy_node_set_visible(game.stones[i], false);
    }

    // Nodes at one depth draw in the order they were made: the yard and the help on its walls, then what is in
    // it, the spark, and the text over the floor last.
    cog_legacy_node floor = sprite_node(cog_gfx_sprite_get("art/floor"), (cog_vec2){2 * INSIDE.x, 2 * INSIDE.y});
    cog_legacy_node_set_layers(floor, LAYER_FLOOR);
    sprite_node(cog_gfx_sprite_get("art/wall"), (cog_vec2){YARD_WIDTH, YARD_HEIGHT});
    game.goal = help_line(goal_text, goal_at, goal_color);
    game.controls = help_line(controls_text, controls_at, controls_color);
    for (int i = 0; i < LIVES; i++) {
        game.life_icons[i] = sprite_node(cog_gfx_sprite_get("art/life"), (cog_vec2){0, 0});
        cog_legacy_node_set_position(game.life_icons[i], (cog_vec3){-INSIDE.x + 4 + 8 * (float)i, INSIDE.y + WALL / 2, 0});
    }
    // The lanterns and the wisps wait, hidden, for the first level.
    for (int i = 0; i < LANTERNS; i++) {
        game.lanterns[i].node = sprite_node(lantern_dark, (cog_vec2){0, 0});
        cog_legacy_node_set_visible(game.lanterns[i].node, false);
    }
    game.player.node = sprite_node(cog_gfx_sprite_get(WALK_SHEET "#walk/0"), (cog_vec2){0, 0});
    cog_gfx_sprite wisp = cog_gfx_sprite_get("art/wisp");
    for (int i = 0; i < MOST_WISPS; i++) {
        game.wisps[i].node = sprite_node(wisp, (cog_vec2){0, 0});
        cog_legacy_node_set_visible(game.wisps[i].node, false);
    }
    game.spark.node = sprite_node(cog_gfx_sprite_get("art/spark"), (cog_vec2){0, 0});
    cog_legacy_node_set_visible(game.spark.node, false);
    game.level_name = hud_text(level_name_at);
    game.score_text = hud_text(score_at);
    game.message = hud_text(message_at);
    controls_create();

    cog_on_window_close(on_close, nullptr);
    cog_on_window_focus(on_focus, nullptr);
    cog_on_app_suspend(on_suspend, nullptr);
    cog_on_app_resume(on_resume, nullptr);
    cog_on_app_low_memory(on_low_memory, nullptr);
    cog_on_gamepad_connect(on_gamepad, nullptr);
    cog_on_gfx_lost(on_gfx_lost, nullptr);

    // The first level loads once the save has been read: the saved one, or the first without a save.
    game.level_index = game.loading_index = game.preloaded_index = -1;
    game.facing = (cog_vec2){1, 0};
    game.save_read = cog_file_read(SAVE_PATH);
    cog_on_update(update, nullptr);
}

// Wickwalk's rules: the yard, the lamplighter, the lanterns, the wisps and the spark, moved by fixed steps of 1/RATE
// seconds, the help on its walls, and the scene that shows them, drawn by the default render.

#include "game.h"

#include <math.h>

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
};

static const cog_color WHITE = {255, 255, 255, 255}, HURT_TINT = {255, 90, 90, 255};

static cog_gfx_sprite lantern_dark, lantern_lit;

// A node under the stage drawing sprite at size: {0, 0} for its pixel size.
static cog_node sprite_node(cog_gfx_sprite sprite, cog_vec2 size) {
    cog_node node = cog_node_create(game.scene, game.stage);
    cog_node_set_sprite(node, sprite, size);
    return node;
}

// Places a thing's node on the whole art pixel nearest its place, so its pixels stay square.
static void place(const thing *t) {
    cog_node_set_position(t->node, (cog_vec3){roundf(t->at.x), roundf(t->at.y), 0});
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
// a distance field. Its id is more literal than that pattern, so this loader takes it.
static void load_font(void *, cog_resource res, const char *, cog_bytes file, bool) {
    cog_gfx_font_create(res, file, &(cog_gfx_font_desc){.rendering = COG_GFX_FONT_PIXEL, .raster_size = FONT_PIXELS});
}

// A line of help under the stage at at, in color: laid out once the font has loaded.
static cog_node help_line(const char *text, cog_vec2 at, cog_color color) {
    cog_node node = cog_node_create(game.scene, game.stage);
    cog_node_set_text(node, game.font, text, &help_style);
    cog_node_set_text_color(node, color);
    cog_node_set_position(node, (cog_vec3){at.x, at.y, 0});
    return node;
}

// ---- the spark

static void end_spark(void) {
    game.spark_left = 0;
    cog_node_set_visible(game.spark.node, false);
    cog_node_set_sound_emitter(game.spark.node, (cog_voice){});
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
    cog_node_set_visible(game.spark.node, true);
    game.crackle = cog_sound_play(game.sounds.crackle, &(cog_voice_desc){
        .bus = game.effects, .volume = 0.7f, .loop = true, .spatial = true,
        .position = cog_mat4_transform_point(cog_node_get_world_transform(game.spark.node), (cog_vec3){}),
        .min_distance = 120, .max_distance = 2000});
    cog_node_set_sound_emitter(game.spark.node, game.crackle);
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
            cog_node_set_sprite(game.lanterns[i].node, lantern_lit, (cog_vec2){0, 0});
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

// A place inside the walls at least margin from them, and at least apart from the centre and from each of the count
// places in others, where the rng finds one; the last it tried otherwise.
static cog_vec2 free_place(cog_rng *rng, int margin, float apart, const thing *others, int count) {
    cog_vec2 at = {};
    for (int tries = 0; tries < 100; tries++) {
        at = (cog_vec2){(float)cog_rng_range(rng, -(int)INSIDE.x + margin, (int)INSIDE.x - margin),
                        (float)cog_rng_range(rng, -(int)INSIDE.y + margin, (int)INSIDE.y - margin)};
        bool clear = cog_vec2_length(at) >= apart;
        for (int i = 0; clear && i < count; i++) clear = cog_vec2_length(cog_vec2_sub(at, others[i].at)) >= 32;
        if (clear) return at;
    }
    return at;
}

// Lays yard n out, the same on every run: the lanterns dark at their places, its wisps drifting from theirs, and the
// lamplighter in the middle with every life.
static void lay_out_yard(uint32_t n) {
    cog_rng rng = cog_rng_seed(1605 + n);
    game.yard = n;
    game.lives = LIVES;
    game.hurt = 0;
    game.cleared = 0;
    game.lit_count = 0;
    game.player.at = (cog_vec2){0, 0};
    if (game.spark_left) end_spark();
    for (int i = 0; i < LANTERNS; i++) {
        game.lanterns[i].at = free_place(&rng, 12, 48, game.lanterns, i);
        game.lit[i] = false;
        cog_node_set_sprite(game.lanterns[i].node, lantern_dark, (cog_vec2){0, 0});
        place(&game.lanterns[i]);
    }
    game.wisp_count = 2 + (int)n < MOST_WISPS ? 2 + (int)n : MOST_WISPS;
    for (int i = 0; i < MOST_WISPS; i++) {
        thing *w = &game.wisps[i];
        cog_node_set_visible(w->node, i < game.wisp_count);
        w->at = free_place(&rng, 8, 100, nullptr, 0);
        float angle = 6.2831853f * cog_rng_float(&rng), speed = 24 + 4 * (float)n;
        w->velocity = (cog_vec2){speed * cosf(angle), speed * sinf(angle)};
        place(w);
    }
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

// Walks the lamplighter a step the way the keys held say, by position: WASD or the arrows. Its walk plays while it
// walks, and it faces the way it last walked across.
static void walk(void) {
    cog_vec2 way = {
        (float)(cog_is_key_down(COG_KEY_D) || cog_is_key_down(COG_KEY_RIGHT)) -
            (float)(cog_is_key_down(COG_KEY_A) || cog_is_key_down(COG_KEY_LEFT)),
        (float)(cog_is_key_down(COG_KEY_W) || cog_is_key_down(COG_KEY_UP)) -
            (float)(cog_is_key_down(COG_KEY_S) || cog_is_key_down(COG_KEY_DOWN)),
    };
    bool walking = way.x != 0 || way.y != 0;
    if (walking) {
        game.player.at = cog_vec2_add(game.player.at, cog_vec2_scale(cog_vec2_normalize(way), WALK_SPEED / RATE));
        cog_vec2 most = cog_vec2_sub(INSIDE, PLAYER_HALF);
        game.player.at.x = cog_clamp(game.player.at.x, -most.x, most.x);
        game.player.at.y = cog_clamp(game.player.at.y, -most.y, most.y);
    }
    if (walking != game.walking) {
        if (walking) cog_node_play_animation(game.player.node, game.walk, true, 0);
        else cog_node_stop_animation(game.player.node);
        game.walking = walking;
    }
    if (way.x != 0 && (way.x < 0) != game.facing_left) {
        game.facing_left = way.x < 0;
        cog_node_set_scale(game.player.node, (cog_vec3){game.facing_left ? -1 : 1, 1, 1});
    }
    place(&game.player);
}

// A wisp touching the lamplighter takes a life, tinting it red a while, during which wisps pass through it. The last
// life lost lays the yard out again.
static void touch_wisps(void) {
    if (game.hurt > 0 && --game.hurt == 0) cog_node_set_sprite_color(game.player.node, WHITE);
    if (game.hurt > 0 || game.cleared) return;
    for (int i = 0; i < game.wisp_count; i++) {
        if (!overlap(game.player.at, PLAYER_BOX, game.wisps[i].at, WISP_BOX)) continue;
        play(game.sounds.hit, game.player.at);
        if (--game.lives == 0) {
            cog_node_set_sprite_color(game.player.node, WHITE);
            lay_out_yard(game.yard);
        } else {
            game.hurt = HURT_TIME;
            cog_node_set_sprite_color(game.player.node, HURT_TINT);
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

// The largest whole zoom at which the yard fits the window, so the camera shows all of it with square pixels.
static void fit_zoom(void) {
    cog_size window = cog_get_window_size();
    int fits = (int)fminf((float)window.w / YARD_WIDTH, (float)window.h / YARD_HEIGHT);
    if (fits < 1) fits = 1;
    if (fits == game.zoom) return;
    game.zoom = fits;
    cog_node_set_scale(game.stage, (cog_vec3){(float)fits, (float)fits, 1});
}

// A hitbox in the yard, half its size either side of at, drawn through the stage's transform.
static void draw_hitbox(cog_mat4 stage, cog_vec2 at, cog_vec2 half, cog_color color) {
    cog_box box = {{at.x - half.x, at.y - half.y, 0}, {at.x + half.x, at.y + half.y, 0}};
    cog_scene_debug_box(game.scene, box, stage, color, 0);
}

static void draw_hitboxes(void) {
    cog_mat4 stage = cog_node_get_world_transform(game.stage);
    draw_hitbox(stage, game.player.at, PLAYER_BOX, (cog_color){80, 255, 120, 255});
    for (int i = 0; i < game.wisp_count; i++)
        draw_hitbox(stage, game.wisps[i].at, WISP_BOX, (cog_color){255, 80, 200, 255});
    for (int i = 0; i < LANTERNS; i++)
        draw_hitbox(stage, game.lanterns[i].at, LANTERN_BOX, (cog_color){255, 220, 80, 255});
    if (game.spark_left) draw_hitbox(stage, game.spark.at, SPARK_BOX, (cog_color){255, 255, 255, 255});
}

static void update(void *) {
    fit_zoom();
    if (cog_is_key_pressed(COG_KEY_H)) game.hitboxes = !game.hitboxes;
    bool alt = cog_is_key_down(COG_KEY_LEFT_ALT) || cog_is_key_down(COG_KEY_RIGHT_ALT);
    if (cog_is_key_pressed(COG_KEY_F11) || (alt && cog_is_key_pressed(COG_KEY_ENTER)))
        cog_set_window_fullscreen(!cog_is_window_fullscreen());

    if (game.cleared && --game.cleared == 0) lay_out_yard(game.yard + 1);
    walk();
    if (cog_is_mouse_button_pressed(COG_MOUSE_LEFT) && !game.spark_left)
        throw_spark(to_yard(cog_get_mouse_position()));
    fly_spark();
    for (int i = 0; i < game.wisp_count; i++) drift(&game.wisps[i]);
    touch_wisps();
    for (int i = 0; i < LIVES; i++) cog_node_set_visible(game.life_icons[i], i < game.lives);
    if (game.hitboxes) draw_hitboxes();
}

void game_start(void) {
    cog_set_window_title("Wickwalk");
    cog_set_window_size((cog_size){1280, 720});
    cog_set_window_min_size((cog_size){YARD_WIDTH, YARD_HEIGHT});
    cog_set_update_rate(RATE, 0);

    // One atlas, sampled nearest for pixel art, which the game's loaders draw every sprite into by id.
    art_register(cog_gfx_atlas_create(cog_new_resource_id(), &(cog_gfx_atlas_desc){
        .format = COG_GFX_FORMAT_RGBA8_SRGB, .filter = COG_GFX_FILTER_NEAREST}));
    lantern_dark = cog_gfx_sprite_get("art/lantern");
    lantern_lit = cog_gfx_sprite_get("art/lantern-lit");
    game.walk = cog_animation_get(WALK_SHEET);

    // The game's data, its font, packed at build time into data.pack, which ships beside it; mounted over the disk,
    // it loads on its first read, from the disk beneath it.
    cog_fs_mount_read_only(cog_fs_create_pack("data.pack"), "", 10);
    cog_on_resource_request(HELP_FONT, true, load_font, nullptr);
    game.font = cog_gfx_font_get(HELP_FONT);

    game.effects = cog_bus_create((cog_bus){});
    game.sounds.hit = sound_hit();
    game.sounds.light = sound_light();
    game.sounds.clear = sound_clear();
    game.sounds.crackle = sound_crackle();

    // One unit is one screen pixel, the origin at the window's centre, +Y up; the stage scales art pixels by the zoom.
    // The camera is the listener the spark's crackle is heard from.
    game.scene = cog_scene_create();
    game.camera = cog_node_create(game.scene, (cog_node){});
    cog_node_set_camera(game.camera, &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = night_color});
    cog_node_set_sound_listener(game.camera, true);
    game.stage = cog_node_create(game.scene, (cog_node){});

    // Nodes at one depth draw in the order they were made: the yard and the help on its walls, then what is in
    // it, the spark last.
    sprite_node(cog_gfx_sprite_get("art/wall"), (cog_vec2){YARD_WIDTH, YARD_HEIGHT});
    sprite_node(cog_gfx_sprite_get("art/floor"), (cog_vec2){2 * INSIDE.x, 2 * INSIDE.y});
    game.goal = help_line(goal_text, goal_at, goal_color);
    game.controls = help_line(controls_text, controls_at, controls_color);
    for (int i = 0; i < LIVES; i++) {
        game.life_icons[i] = sprite_node(cog_gfx_sprite_get("art/life"), (cog_vec2){0, 0});
        cog_node_set_position(game.life_icons[i], (cog_vec3){-INSIDE.x + 4 + 8 * (float)i, INSIDE.y + WALL / 2, 0});
    }
    for (int i = 0; i < LANTERNS; i++) game.lanterns[i].node = sprite_node(lantern_dark, (cog_vec2){0, 0});
    game.player.node = sprite_node(cog_gfx_sprite_get(WALK_SHEET "#walk/0"), (cog_vec2){0, 0});
    cog_gfx_sprite wisp = cog_gfx_sprite_get("art/wisp");
    for (int i = 0; i < MOST_WISPS; i++) game.wisps[i].node = sprite_node(wisp, (cog_vec2){0, 0});
    game.spark.node = sprite_node(cog_gfx_sprite_get("art/spark"), (cog_vec2){0, 0});
    cog_node_set_visible(game.spark.node, false);

    lay_out_yard(1);
    cog_on_update(update, nullptr);
}

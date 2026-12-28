// Wickwalk's rules: the yard, the lamplighter, the lanterns, the wisps and the spark, moved by fixed steps of 1/RATE
// seconds by what the controls ask; its levels, each loaded ahead of its yard and shown under a loading screen while
// one still loads, as the music plays; the lifecycle, what the menus choose, the close prompt, the save and the reload
// after a device loss; the help on its walls and the text over its floor; and the world that holds them, its things
// walked by the game's own queries and spawned through command buffers, which its scene draws, its stones lit in 3D
// under its sprites, by the default render.

#include "game.h"

#include <cog.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

game_state game;

const cog_color night_color = {8, 6, 16, 255};

static const cog_color WHITE = {255, 255, 255, 255}, HURT_TINT = {255, 90, 90, 255};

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

static const hitbox PLAYER_HITBOX = {PLAYER_BOX, {80, 255, 120, 255}}, WISP_HITBOX = {WISP_BOX, {255, 80, 200, 255}},
                    LANTERN_HITBOX = {LANTERN_BOX, {255, 220, 80, 255}}, SPARK_HITBOX = {SPARK_BOX, WHITE};

static cog_gfx_sprite lantern_dark, lantern_lit;

thing *thing_of(cog_entity entity) {
    return ecs_api->entity_write(game.world, entity, game.components.thing);
}

// ---- the world

// A local transform at a place on the whole art pixel nearest it, so its pixels stay square.
static cog_transform placed_at(cog_vec2 at) {
    return (cog_transform){{roundf(at.x), roundf(at.y), 0}, cog_quat_identity(), {1, 1, 1}};
}

// The most entities spawned in one call: a yard's lanterns, or its wisps.
enum { MOST_SPAWNED = MOST_WISPS > LANTERNS ? MOST_WISPS : LANTERNS };

// Records into buffer count entities, each carrying the components given with their values, and, where parent is
// given, a node under it: their ids into entities, which may be NULL.
static void spawn(cog_command_buffer buffer, uint32_t count, cog_entity parent, const cog_component *components,
                  const void *const *values, uint32_t component_count, cog_entity *entities) {
    enum { MOST_COMPONENTS = 8 };
    cog_component all[MOST_COMPONENTS + 1];
    const void *all_values[MOST_COMPONENTS + 1];
    cog_node nodes[MOST_SPAWNED];
    memcpy(all, components, component_count * sizeof *components);
    memcpy(all_values, values, component_count * sizeof *values);
    if (parent.index) {
        for (uint32_t i = 0; i < count; i++) nodes[i] = (cog_node){.parent = parent};
        all[component_count] = scene_api->node_component();
        all_values[component_count++] = nodes;
    }
    ecs_api->command_buffer_create_entities(buffer, count, all, all_values, component_count, entities);
}

// Records into buffer a node under parent drawing sprite at size, {0, 0} for its pixel size, at a place.
static cog_entity sprite_at(cog_command_buffer buffer, cog_entity parent, cog_gfx_sprite sprite, cog_vec2 size,
                            cog_vec2 at) {
    cog_transform transform = placed_at(at);
    cog_sprite shown = {sprite, size, WHITE};
    cog_entity entity;
    spawn(buffer, 1, parent, (const cog_component[]){scene_api->transform_component(), scene_api->sprite_component()},
          (const void *const[]){&transform, &shown}, 2, &entity);
    return entity;
}

// Records into buffer a bare node under the stage, the parent of what is spawned into it.
static cog_entity node_under_stage(cog_command_buffer buffer) {
    cog_entity node;
    ecs_api->command_buffer_create_entities(buffer, 1, &(cog_component){scene_api->node_component()},
                                            (const void *const[]){&(cog_node){.parent = game.stage}}, 1, &node);
    return node;
}

// Records into buffer the destruction of every entity query matches.
static void destroy_matches(cog_command_buffer buffer, cog_query query) {
    uint32_t count;
    cog_chunk *chunks = ecs_api->query_chunks(query, &count);
    for (uint32_t i = 0; i < count; i++)
        ecs_api->command_buffer_destroy_entities(buffer, chunk_entities(&chunks[i]), chunks[i].count);
}

// Applies what buffer recorded at once: no walk may hold a chunk across it.
static void apply(cog_command_buffer buffer) {
    ecs_api->world_submit(game.world, buffer);
    ecs_api->world_drain_buffers(game.world);
}

// Sets an entity's cog_visibility, its layers kept.
static void set_visible(cog_entity entity, bool visible) {
    cog_visibility *visibility = ecs_api->entity_write(game.world, entity, scene_api->visibility_component());
    if (visibility) visibility->visible = visible;
}

static bool overlap(const thing *a, const hitbox *a_box, const thing *b, const hitbox *b_box) {
    return fabsf(a->at.x - b->at.x) < a_box->half.x + b_box->half.x &&
           fabsf(a->at.y - b->at.y) < a_box->half.y + b_box->half.y;
}

// Pans an effect by where it happens across the yard.
static float pan_at(cog_vec2 at) {
    return cog_clamp(at.x / INSIDE.x, -1, 1) * 0.6f;
}

static void play(cog_sound sound, cog_vec2 at) {
    audio_api->sound_play(sound, &(cog_voice_desc){.bus = game.effects, .pan = pan_at(at)});
}

// Starts the music looping on its bus once it reads ready: a play before then is skipped, and tried again at the next
// update.
static void start_music(void) {
    if (game.music_voice.id || audio_api->sound_get_state(game.music) != COG_RESOURCE_READY) return;
    game.music_voice =
        audio_api->sound_play(game.music, &(cog_voice_desc){.bus = game.music_bus, .volume = 0.5f, .loop = true});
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
static void load_font(void *, cog_resource res, const char *, cog_bytes file, cog_bytes, bool) {
    gfx_api->font_create(res, file, &(cog_gfx_font_desc){.rendering = COG_GFX_FONT_PIXEL, .raster_size = FONT_PIXELS});
    gfx_api->font_create(core_api->resource_id(HUD_FONT), file, &(cog_gfx_font_desc){.raster_size = 4 * FONT_PIXELS});
}

// Shows the controls of the input last used on the bottom wall.
static void show_controls_line(void) {
    const char *line = controls_help();
    if (!strcmp(line, game.controls_line)) return;
    snprintf(game.controls_line, sizeof game.controls_line, "%s", line);
    gfx_api->text_update(game.controls, line, &help_style);
}

// Records into buffer a node under the stage at at showing shown: a text, laid out once its font has loaded.
static void text_at(cog_command_buffer buffer, cog_vec2 at, cog_text shown) {
    cog_transform transform = placed_at(at);
    spawn(buffer, 1, game.stage, (const cog_component[]){scene_api->transform_component(), scene_api->text_component()},
          (const void *const[]){&transform, &shown}, 2, nullptr);
}

// Records into buffer a line of help at at, in color: its text.
static cog_gfx_text help_line(cog_command_buffer buffer, const char *string, cog_vec2 at, cog_color color) {
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), game.font, string, &help_style);
    text_at(buffer, at, (cog_text){.text = text, .color = color});
    return text;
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

// Records into buffer a text in the HUD's font at at, outlined, empty until it is set: its text.
static cog_gfx_text hud_text(cog_command_buffer buffer, cog_vec2 at, const cog_gfx_text_style *style) {
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), game.hud_font, "", style);
    text_at(buffer, at, (cog_text){text, hud_color, hud_outline_color, 1.0f / FONT_PIXELS});
    return text;
}

// Shows text in the message, or nothing for "".
static void show_message(const char *text) {
    if (!strcmp(text, game.message_line)) return;
    snprintf(game.message_line, sizeof game.message_line, "%s", text);
    gfx_api->text_update(game.message, text, &message_style);
}

static void show_score(void) {
    char line[sizeof game.score_line];
    snprintf(line, sizeof line, "Score %u", (unsigned)game.score);
    if (!strcmp(line, game.score_line)) return;
    memcpy(game.score_line, line, sizeof line);
    gfx_api->text_update(game.score_text, line, &score_style);
}

// Until the lamplighter first walks in a yard, the message says how, by the input last used: the keys that walk, by
// position, as the keyboard's layout labels them, W, A, S and D on QWERTY, Z, Q, S and D on AZERTY; the stick; or the
// touch controls' stick.
static void prompt_walk(void) {
    char prompt[sizeof game.message_line];
    if (game.input == INPUT_GAMEPAD) snprintf(prompt, sizeof prompt, "Tilt the stick to walk");
    else if (game.input == INPUT_TOUCH) snprintf(prompt, sizeof prompt, "Drag the stick to walk");
    else
        snprintf(prompt, sizeof prompt, "Press %s %s %s %s to walk", platform_api->key_get_label(COG_KEY_W),
                 platform_api->key_get_label(COG_KEY_A), platform_api->key_get_label(COG_KEY_S), platform_api->key_get_label(COG_KEY_D));
    show_message(prompt);
}

// ---- the spark

static void end_spark(void) {
    game.spark_left = 0;
    audio_api->voice_stop(game.crackle, 0.05f);
    game.crackle = (cog_voice){};
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(game.world);
    ecs_api->command_buffer_destroy_entities(buffer, &game.spark, 1);
    apply(buffer);
    game.spark = (cog_entity){};
}

// Throws a spark from the lamplighter toward target, a thing spawned under the stage, crackling as it flies: its voice
// is its sound emitter, which follows it.
static void throw_spark(cog_vec2 target) {
    cog_vec2 from = thing_of(game.player)->at, toward = cog_vec2_normalize(cog_vec2_sub(target, from));
    if (toward.x == 0 && toward.y == 0) return;
    thing spark = {from, cog_vec2_scale(toward, SPARK_SPEED)};
    cog_transform transform = placed_at(from);
    game.crackle = audio_api->sound_play(game.sounds.crackle, &(cog_voice_desc){
        .bus = game.effects, .volume = 0.7f, .loop = true, .spatial = true,
        .position = cog_mat4_transform_point(scene_api->entity_world_transform(game.world, game.stage), transform.position),
        .min_distance = 120, .max_distance = 2000});
    cog_sprite shown = {gfx_api->sprite_get("art/spark"), {0, 0}, WHITE};
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(game.world);
    spawn(buffer, 1, game.sparks,
          (const cog_component[]){scene_api->transform_component(), scene_api->sprite_component(), scene_api->sound_emitter_component(),
                                  game.components.thing, game.components.hitbox},
          (const void *const[]){&transform, &shown, &(cog_sound_emitter){game.crackle}, &spark, &SPARK_HITBOX}, 5,
          &game.spark);
    apply(buffer);
    game.spark_left = SPARK_LIFE;
}

// Moves the spark on a step: it fizzles at the walls or when its time is up, and lights the first dark lantern it
// reaches, ending there.
static void fly_spark(void) {
    if (!game.spark_left) return;
    thing *spark = thing_of(game.spark);
    spark->at = cog_vec2_add(spark->at, cog_vec2_scale(spark->velocity, 1.0f / RATE));
    if (--game.spark_left == 0 || fabsf(spark->at.x) > INSIDE.x || fabsf(spark->at.y) > INSIDE.y) {
        end_spark();
        return;
    }
    // The lanterns, walked for the first the spark reaches.
    bool reached = false;
    uint32_t count;
    cog_chunk *chunks = ecs_api->query_chunks(game.queries.lanterns, &count);
    for (uint32_t i = 0; i < count && !reached; i++) {
        const thing *places = cog_chunk_column(&chunks[i], 0);
        const hitbox *boxes = cog_chunk_column(&chunks[i], 1);
        lantern *lanterns = cog_chunk_column(&chunks[i], 2);
        cog_sprite *sprites = cog_chunk_column(&chunks[i], 3);
        for (uint32_t row = 0; row < chunks[i].count && !reached; row++) {
            if (!overlap(spark, &SPARK_HITBOX, &places[row], &boxes[row])) continue;
            reached = true;
            if (lanterns[row].lit) continue;
            lanterns[row].lit = true;
            sprites[row].sprite = lantern_lit;
            game.lit_count++;
            game.score += LANTERN_SCORE;
            play(game.sounds.light, places[row].at);
            if (game.lit_count == LANTERNS) {
                game.cleared = CLEARED_TIME;
                play(game.sounds.clear, (cog_vec2){0, 0});
            }
        }
    }
    if (reached) end_spark();
}

// ---- the yard

// A place inside the walls at least margin from them and at least apart from the centre, where the rng finds one; the
// last it tried otherwise.
static cog_vec2 free_place(cog_rng *rng, int margin, float apart) {
    cog_vec2 at = {};
    for (int tries = 0; tries < 100; tries++) {
        at = (cog_vec2){(float)core_api->rng_range(rng, -(int)INSIDE.x + margin, (int)INSIDE.x - margin),
                        (float)core_api->rng_range(rng, -(int)INSIDE.y + margin, (int)INSIDE.y - margin)};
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

// Records into buffer the level's stones, under the stage, each of its shape's built-in mesh and its level's material.
static void spawn_stones(cog_command_buffer buffer) {
    static const char *const meshes[STONE_SHAPES] = {"cog:meshes/cube", "cog:meshes/sphere"};
    for (int i = 0; i < game.level.stone_count; i++) {
        const stone *s = &game.level.stones[i];
        cog_transform transform = {{s->at.x, s->at.y, 0}, s->shape == STONE_CUBE ? cube_on_corner() : cog_quat_identity(),
                                   {STONE_SIZE, STONE_SIZE, STONE_SIZE}};
        cog_visibility on_layer = {true, LAYER_STONES};
        cog_mesh mesh = scene_api->mesh_get(meshes[s->shape]);
        spawn(buffer, 1, game.stage,
              (const cog_component[]){scene_api->transform_component(), scene_api->visibility_component(), scene_api->mesh_component(),
                                      scene_api->material_component(), game.components.stone},
              (const void *const[]){&transform, &on_layer, &mesh, &game.level.materials[s->shape], s}, 5, nullptr);
    }
}

// Lays yard n out from the level, the same on every run: the lanterns dark at its map's places, its wisps drifting
// from theirs, more and faster each round of the levels, and the lamplighter in the middle with every life, the
// message prompting it to walk. The yard before goes, its things and stones destroyed and the level's spawned in their
// place, at once.
static void lay_out_yard(uint32_t n) {
    cog_rng rng = core_api->rng_seed(1605 + n);
    game.yard = n;
    game.lives = LIVES;
    game.hurt = 0;
    game.cleared = 0;
    game.lit_count = 0;
    game.walked = false;
    game.yard_score = game.score;
    if (game.spark_left) end_spark();
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(game.world);
    destroy_matches(buffer, game.queries.lanterns);
    destroy_matches(buffer, game.queries.wisps);
    destroy_matches(buffer, game.queries.stones);

    cog_transform transforms[MOST_SPAWNED];
    thing things[MOST_SPAWNED];
    cog_sprite sprites[MOST_SPAWNED];
    hitbox boxes[MOST_SPAWNED];
    for (int i = 0; i < LANTERNS; i++) {
        things[i] = (thing){game.level.lanterns[i], {0, 0}};
        transforms[i] = placed_at(things[i].at);
        sprites[i] = (cog_sprite){lantern_dark, {0, 0}, WHITE};
        boxes[i] = LANTERN_HITBOX;
    }
    spawn(buffer, LANTERNS, game.lanterns,
          (const cog_component[]){scene_api->transform_component(), game.components.thing, game.components.hitbox,
                                  game.components.lantern, scene_api->sprite_component()},
          (const void *const[]){transforms, things, boxes, nullptr, sprites}, 5, nullptr);

    int round = (int)(n - 1) / LEVEL_COUNT;
    int wisps = game.level.wisps + round < MOST_WISPS ? game.level.wisps + round : MOST_WISPS;
    for (int i = 0; i < wisps; i++) {
        cog_vec2 at = free_place(&rng, 8, 100);
        float angle = 6.2831853f * core_api->rng_float(&rng), speed = game.level.wisp_speed + 4 * (float)round;
        things[i] = (thing){at, {speed * cosf(angle), speed * sinf(angle)}};
        transforms[i] = placed_at(at);
        sprites[i] = (cog_sprite){gfx_api->sprite_get("art/wisp"), {0, 0}, WHITE};
        boxes[i] = WISP_HITBOX;
    }
    spawn(buffer, (uint32_t)wisps, game.wisps,
          (const cog_component[]){scene_api->transform_component(), game.components.thing, game.components.wisp,
                                  game.components.hitbox, scene_api->sprite_component()},
          (const void *const[]){transforms, things, nullptr, boxes, sprites}, 5, nullptr);
    spawn_stones(buffer);
    apply(buffer);
    thing_of(game.player)->at = (cog_vec2){0, 0};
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
    core_api->resources_unload(&level_ids[game.preloaded_index], 1);
    game.preloaded_index = -1;
}

// Loads the level after the one played ahead, so it is ready by the time the yard is cleared.
static void preload_next(void) {
    int next = (game.level_index + 1) % LEVEL_COUNT;
    if (next == game.level_index || next == game.preloaded_index) return;
    drop_preload();
    game.preloaded_index = next;
    core_api->resources_load(&level_ids[next], 1);
}

void level_load(int index) {
    game.loading_index = index;
    // One loaded ahead is held already: its hold becomes the load's.
    if (index == game.preloaded_index) {
        game.preloaded_index = -1;
        return;
    }
    drop_preload();
    core_api->resources_load(&level_ids[index], 1);
}

// The level loaded, ready: its data copied out, the level before it unloaded, its name shown and its first yard laid
// out. Unloading after loading keeps what both levels hold.
static void begin_level(void) {
    cog_bytes data = core_api->data_get(level_ids[game.loading_index]);
    memcpy(&game.level, data.ptr, sizeof game.level);
    if (game.level_index >= 0) core_api->resources_unload(&level_ids[game.level_index], 1);
    game.level_index = game.loading_index;
    game.loading_index = -1;
    game.failed_in_a_row = 0;
    gfx_api->text_update(game.level_name, game.level.name, &level_name_style);
    lay_out_yard(game.yard + 1);
    preload_next();
}

// The level loaded, failed: released, and shown for FAILED_TIME, before the next level loads, unless every level has
// failed since one was ready.
static void fail_level(void) {
    const char *id = level_ids[game.loading_index];
    core_api->resources_unload(&id, 1);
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
    switch (core_api->get_resource_state(level_ids[game.loading_index])) {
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

// Moves the wisps on a step, turning them back off the walls.
static void drift(void) {
    uint32_t count;
    cog_chunk *chunks = ecs_api->query_chunks(game.queries.wisps, &count);
    for (uint32_t i = 0; i < count; i++) {
        thing *wisps = cog_chunk_column(&chunks[i], 0);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            thing *w = &wisps[row];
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
        }
    }
}

// Places every thing's transform on the whole art pixel nearest its place.
static void place_things(void) {
    uint32_t count;
    cog_chunk *chunks = ecs_api->query_chunks(game.queries.placed, &count);
    for (uint32_t i = 0; i < count; i++) {
        cog_transform *transforms = cog_chunk_column(&chunks[i], 0);
        const thing *things = cog_chunk_column(&chunks[i], 1);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            transforms[row].position.x = roundf(things[row].at.x);
            transforms[row].position.y = roundf(things[row].at.y);
        }
    }
}

// ---- the lamplighter

// Walks the lamplighter a step the way the controls say, a unit vector. Its walk plays while it walks, it faces the
// way it last walked across, mirrored by its scale, and a spark not aimed flies the way it last walked.
static void walk(cog_vec2 way) {
    bool walking = way.x != 0 || way.y != 0;
    game.walked |= walking;
    if (walking) {
        game.facing = way;
        thing *player = thing_of(game.player);
        player->at = cog_vec2_add(player->at, cog_vec2_scale(way, WALK_SPEED / RATE));
        cog_vec2 most = cog_vec2_sub(INSIDE, PLAYER_HALF);
        player->at.x = cog_clamp(player->at.x, -most.x, most.x);
        player->at.y = cog_clamp(player->at.y, -most.y, most.y);
    }
    if (walking != game.walking) {
        if (walking) scene_api->animation_play(game.scene, game.player, game.walk, true, 0);
        else scene_api->animation_stop(game.scene, game.player);
        game.walking = walking;
    }
    if (way.x != 0 && (way.x < 0) != game.facing_left) {
        game.facing_left = way.x < 0;
        cog_transform *transform = ecs_api->entity_write(game.world, game.player, scene_api->transform_component());
        transform->scale.x = game.facing_left ? -1 : 1;
    }
}

static void tint_player(cog_color color) {
    cog_sprite *sprite = ecs_api->entity_write(game.world, game.player, scene_api->sprite_component());
    sprite->color = color;
}

// A wisp touching the lamplighter takes a life, tinting it red a while, during which wisps pass through it. The last
// life lost lays the yard out again.
static void touch_wisps(void) {
    if (game.hurt > 0 && --game.hurt == 0) tint_player(WHITE);
    if (game.hurt > 0 || game.cleared) return;
    const thing *player = thing_of(game.player);
    bool touched = false;
    uint32_t count;
    cog_chunk *chunks = ecs_api->query_chunks(game.queries.wisps, &count);
    for (uint32_t i = 0; i < count && !touched; i++) {
        const thing *wisps = cog_chunk_column(&chunks[i], 0);
        const hitbox *boxes = cog_chunk_column(&chunks[i], 2);
        for (uint32_t row = 0; row < chunks[i].count && !touched; row++)
            touched = overlap(player, &PLAYER_HITBOX, &wisps[row], &boxes[row]);
    }
    if (!touched) return;
    play(game.sounds.hit, player->at);
    controls_feel_hit();
    if (--game.lives == 0) {
        tint_player(WHITE);
        lay_out_yard(game.yard);
    } else {
        game.hurt = HURT_TIME;
        tint_player(HURT_TINT);
    }
}

// ---- each update

// The window pixel under the cursor as a place in the yard, in art pixels.
static cog_vec2 to_yard(cog_vec2 pixel) {
    cog_size window = platform_api->get_window_size();
    return (cog_vec2){(pixel.x - (float)window.w / 2) / (float)game.zoom,
                      ((float)window.h / 2 - pixel.y) / (float)game.zoom};
}

// Fits the view to the window: the largest whole zoom at which the yard fits, so the cameras show all of it with
// square pixels; the perspective camera as far above the yard as makes one unit at its floor one pixel, as the
// orthographic cameras show it; and the lantern's light scaled with the stage.
static void fit_view(void) {
    cog_size window = platform_api->get_window_size();
    if (window.w == game.fitted_size.w && window.h == game.fitted_size.h) return;
    game.fitted_size = window;
    int fits = (int)fminf((float)window.w / YARD_WIDTH, (float)window.h / YARD_HEIGHT);
    if (fits < 1) fits = 1;
    game.zoom = fits;
    menus_fit();
    float zoom = (float)fits;
    cog_transform *stage = ecs_api->entity_write(game.world, game.stage, scene_api->transform_component());
    stage->scale = (cog_vec3){zoom, zoom, zoom};
    float distance = (float)window.h / 2 / tanf(STONE_FOV / 2);
    cog_transform *stone_camera = ecs_api->entity_write(game.world, game.stone_camera, scene_api->transform_component());
    stone_camera->position = (cog_vec3){0, 0, distance};
    *(cog_camera *)ecs_api->entity_write(game.world, game.stone_camera, scene_api->camera_component()) = (cog_camera){
        .projection = COG_CAMERA_PERSPECTIVE, .fov_y = STONE_FOV, .near_plane = distance / 2, .far_plane = 2 * distance,
        .layers = LAYER_STONES, .order = 1, .keep_color = true};
    *(cog_light *)ecs_api->entity_write(game.world, game.lantern_light, scene_api->light_component()) = (cog_light){
        .type = COG_LIGHT_POINT, .color = LANTERN_COLOR, .intensity = LANTERN_INTENSITY * zoom * zoom,
        .range = LANTERN_REACH * zoom, .layers = LAYER_STONES};
}

// Draws every thing's hitbox in the yard, half its size either side of its place, through the stage's transform.
static void draw_hitboxes(void) {
    cog_mat4 stage = scene_api->entity_world_transform(game.world, game.stage);
    uint32_t count;
    cog_chunk *chunks = ecs_api->query_chunks(game.queries.hitboxes, &count);
    for (uint32_t i = 0; i < count; i++) {
        const thing *things = cog_chunk_column(&chunks[i], 0);
        const hitbox *boxes = cog_chunk_column(&chunks[i], 1);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            cog_vec2 at = things[row].at, half = boxes[row].half;
            cog_box box = {{at.x - half.x, at.y - half.y, 0}, {at.x + half.x, at.y + half.y, 0}};
            scene_api->debug_box(game.scene, box, stage, boxes[row].color, 0);
        }
    }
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
    fs_api->close(fs_api->write(SAVE_PATH, (cog_bytes){text, (size_t)length}));
}

// Starts the game from the save once its read is done, or from the first level where there is none: false until then.
static bool read_save(void) {
    if (!game.save_read.id) return true;
    cog_file_state state = fs_api->poll(game.save_read);
    if (state == COG_FILE_PENDING) return false;
    int level = 0;
    unsigned yard = 1, score = 0;
    if (state == COG_FILE_READY) {
        cog_bytes data = fs_api->get_data(game.save_read);
        char text[96] = "";
        memcpy(text, data.ptr, data.size < sizeof text - 1 ? data.size : sizeof text - 1);
        if (sscanf(text, "wickwalk 1 level %d yard %u score %u", &level, &yard, &score) != 3 || level < 0 ||
            level >= LEVEL_COUNT || yard < 1) {
            core_api->log(COG_LOG_WARN, "%s is no save of Wickwalk's, so the game starts anew", SAVE_PATH);
            level = 0, yard = 1, score = 0;
        }
    }
    fs_api->close(game.save_read);
    game.save_read = (cog_file){};
    game.yard = yard - 1;   // the level laid out lays the next yard out
    game.score = score;
    level_load(level);
    return true;
}

// Pauses while a yard is played: the pause menu shows, and the yard holds still. Over another menu, nothing changes.
static void pause_play(void) {
    if (game.menu == MENU_NONE) menus_show(MENU_PAUSE);
}

// Lays the yard out again as it began, its score with it.
static void restart_yard(void) {
    if (game.level_index < 0) return;
    game.score = game.yard_score;
    tint_player(WHITE);
    lay_out_yard(game.yard);
}

// Does what a menu chose: false once the game quits.
static bool choose(menu_choice choice) {
    switch (choice) {
    case CHOICE_NONE:
        break;
    case CHOICE_RESTART:
        restart_yard();
        menus_show(MENU_NONE);
        break;
    case CHOICE_QUIT_TO_TITLE:
        save_progress();
        restart_yard();
        menus_show(MENU_TITLE);
        break;
    case CHOICE_QUIT:
        platform_api->quit();
        return false;
    }
    return true;
}

// Closing asks whether to save before quitting, every menu hidden. A second close quits without saving, as Back
// pressed twice does on phones.
static void on_close(void *) {
    if (game.closing) {
        platform_api->quit();
        return;
    }
    game.closing = true;
    menus_show(game.menu);
}

static void answer_close(const controls *c) {
    if (c->save) save_progress();
    if (c->save || c->quit) {
        platform_api->quit();
    } else if (c->back) {
        game.closing = false;
        menus_show(game.menu);
    }
}

static void on_focus(void *, bool focused) {
    if (!focused) pause_play();
}

static void on_suspend(void *) {
    save_progress();
}

static void on_resume(void *) {
    pause_play();
}

// Memory is low: the level loaded ahead goes, with what only it holds; it loads again once its yard comes.
static void on_low_memory(void *) {
    drop_preload();
}

static void on_gamepad(void *, uint32_t, bool connected) {
    if (!connected) pause_play();
}

// The device was lost and made again: every id holding GPU objects is loading again, the atlas's sprites among them,
// and the loading screen covers it.
static void on_gfx_lost(void *) {
    game.recovering = true;
}

// ---- each update

// Moves the game on a step, but where something holds the yard still.
static void step(void) {
    fit_view();
    // The menus first: what they took this update, the controls leave.
    menu_choice choice = menus_react();
    controls c = controls_read();
    if (platform_api->is_key_pressed(COG_KEY_H)) game.hitboxes = !game.hitboxes;
    bool alt = platform_api->is_key_down(COG_KEY_LEFT_ALT) || platform_api->is_key_down(COG_KEY_RIGHT_ALT);
    if (platform_api->is_key_pressed(COG_KEY_F11) || (alt && platform_api->is_key_pressed(COG_KEY_ENTER)))
        platform_api->set_window_fullscreen(!platform_api->is_window_fullscreen());
    if (c.lose_device) platform_api->test_lose_device();
    start_music();
    show_score();
    show_controls_line();
    if (!read_save()) return;
    // The close prompt, the menus and the loading screen of a reload hold the yard still, in that order; the level goes
    // on loading under a menu, but for a reload's.
    if (game.closing) {
        show_message(controls_close_message());
        answer_close(&c);
        return;
    }
    if (!choose(choice)) return;
    if (c.pause) pause_play();
    if (game.menu != MENU_NONE) {
        if (!game.recovering) wait_for_level();
        show_message("");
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
    cog_vec2 at = thing_of(game.player)->at;
    cog_transform *light = ecs_api->entity_write(game.world, game.lantern_light, scene_api->transform_component());
    light->position = (cog_vec3){at.x, at.y, LANTERN_HEIGHT};
    if (c.act && !game.spark_left) throw_spark(c.aimed ? to_yard(c.target) : cog_vec2_add(at, game.facing));
    fly_spark();
    drift();
    touch_wisps();
    for (int i = 0; i < LIVES; i++) set_visible(game.life_icons[i], i < game.lives);
    if (game.hitboxes) draw_hitboxes();
}

// Each update: the update's input taken by the menus, the step, then every thing placed where it now is, the menus
// laid out, and the scene updated to show it all.
static void update(void *) {
    ui_api->input(game.ui);
    step();
    place_things();
    ui_api->update(game.ui);
    scene_api->update(game.scene);
}

// What the game's components hold, by which cog's tools show them to an agent and change them, and a prefab's file could
// give them.
static const cog_field thing_fields[] = {COG_FIELD_VEC2(thing, at), COG_FIELD_VEC2(thing, velocity)};
static const cog_field hitbox_fields[] = {COG_FIELD_VEC2(hitbox, half), COG_FIELD_COLOR(hitbox, color)};
static const cog_field lantern_fields[] = {COG_FIELD_BOOL(lantern, lit)};
static const cog_field stone_fields[] = {COG_FIELD_ENUM(stone, shape, "cube", "sphere"), COG_FIELD_VEC2(stone, at)};
#define ROWS(fields) fields, sizeof fields / sizeof *fields

static cog_component register_component(const char *name, uint32_t size, const cog_field *fields,
                                        uint32_t field_count) {
    cog_component component = ecs_api->component_register(name, size);
    ecs_api->component_describe(component, &(cog_component_desc){.fields = fields, .field_count = field_count});
    return component;
}

void game_start(cog_fs data) {
    platform_api->set_window_title("Wickwalk");
    platform_api->set_window_size((cog_size){1280, 720});
    platform_api->set_window_min_size((cog_size){YARD_WIDTH, YARD_HEIGHT});
    platform_api->set_window_orientation(COG_ORIENTATION_LANDSCAPE);
    platform_api->set_update_rate(RATE, 0);

    // One atlas, sampled nearest for pixel art, which the game's loaders draw every sprite into by id.
    art_register(gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){
        .format = COG_GFX_FORMAT_RGBA8_SRGB, .filter = COG_GFX_FILTER_NEAREST}));
    lantern_dark = gfx_api->sprite_get("art/lantern");
    lantern_lit = gfx_api->sprite_get("art/lantern-lit");
    game.walk = scene_api->animation_get(WALK_SHEET);

    // The game's data, mounted over the disk before anything reads it.
    fs_api->mount_read_only(data, "", 10);
    core_api->loader_register(HELP_FONT, COG_LOADER_READ_FILE, load_font, nullptr);
    game.font = gfx_api->font_get(HELP_FONT);
    game.hud_font = gfx_api->font_get(HUD_FONT);
    levels_register();
    core_api->on_resource_progress(hear_progress, nullptr);

    // Saves go to the game's own folder in the user's data folder, mounted at "saves" and asked before anything else.
    // Where there is none, the game plays without saves.
    game.saves = fs_api->rw_create_disk(APP_NAME, "");
    if (game.saves.id) fs_api->mount_read_write(game.saves, "saves", 100);

    game.effects = audio_api->bus_create((cog_bus){});
    game.sounds.hit = sound_hit();
    game.sounds.light = sound_light();
    game.sounds.clear = sound_clear();
    game.sounds.crackle = sound_crackle();
    game.music_bus = audio_api->bus_create((cog_bus){});
    game.music = audio_api->sound_get(MUSIC);   // over 10 seconds long, so cog streams it

    // The game's components and the queries it walks them by.
    game.components.thing = register_component("wickwalk.thing", sizeof(thing), ROWS(thing_fields));
    game.components.hitbox = register_component("wickwalk.hitbox", sizeof(hitbox), ROWS(hitbox_fields));
    game.components.lantern = register_component("wickwalk.lantern", sizeof(lantern), ROWS(lantern_fields));
    game.components.wisp = register_component("wickwalk.wisp", 0, nullptr, 0);
    game.components.stone = register_component("wickwalk.stone", sizeof(stone), ROWS(stone_fields));
    game.world = ecs_api->world_create();
    game.scene = scene_api->create(game.world);
    game.ui = ui_api->create(game.scene);
    const cog_term thing_read = {game.components.thing, COG_TERM_READONLY},
                   hitbox_read = {game.components.hitbox, COG_TERM_READONLY};
    game.queries.placed =
        ecs_api->query_create(game.world, (const cog_term[]){{scene_api->transform_component(), 0}, thing_read}, 2);
    game.queries.wisps = ecs_api->query_create(
        game.world, (const cog_term[]){{game.components.thing, 0}, {game.components.wisp, 0}, hitbox_read}, 3);
    game.queries.lanterns = ecs_api->query_create(
        game.world,
        (const cog_term[]){thing_read, hitbox_read, {game.components.lantern, 0}, {scene_api->sprite_component(), 0}}, 4);
    game.queries.stones =
        ecs_api->query_create(game.world, (const cog_term[]){{game.components.stone, COG_TERM_READONLY}}, 1);
    game.queries.hitboxes = ecs_api->query_create(game.world, (const cog_term[]){thing_read, hitbox_read}, 2);

    // One unit is one screen pixel, the origin at the window's centre, +Y up; the stage scales art pixels by the zoom.
    // Three cameras draw in turn: the floor, the stones in perspective over it, and the sprites and text over both.
    // The last is the listener the spark's crackle is heard from, and the one the hitboxes are drawn by. Every entity
    // is recorded into one buffer, alive once it is drained.
    scene_api->set_ambient_light(game.scene, NIGHT_AMBIENT);
    scene_api->set_debug_layers(game.scene, LAYER_SPRITES);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(game.world);
    cog_transform origin = placed_at((cog_vec2){0, 0});
    const cog_component camera_components[] = {scene_api->transform_component(), scene_api->camera_component()};
    cog_camera floor_camera = {.projection = COG_CAMERA_ORTHOGRAPHIC,
                               .layers = LAYER_FLOOR,
                               .clear_color = night_color},
               camera = {
                   .projection = COG_CAMERA_ORTHOGRAPHIC, .layers = LAYER_SPRITES, .order = 2, .keep_color = true};
    spawn(buffer, 1, (cog_entity){}, camera_components, (const void *const[]){&origin, &floor_camera}, 2,
          &game.floor_camera);
    spawn(buffer, 1, (cog_entity){}, camera_components, (const void *const[]){&origin, &(cog_camera){}}, 2,
          &game.stone_camera);
    spawn(buffer, 1, (cog_entity){}, camera_components, (const void *const[]){&origin, &camera}, 2, &game.camera);
    spawn(buffer, 1, (cog_entity){}, (const cog_component[]){scene_api->transform_component(), scene_api->node_component()},
          (const void *const[]){&origin, &(cog_node){}}, 2, &game.stage);

    // The moon shines down its entity's -Z axis, turned toward the lower right and away from the camera.
    cog_transform moon = origin;
    moon.rotation = cog_quat_from_axis_angle((cog_vec3){-1, -1, 0}, acosf(1 / sqrtf(3)));
    cog_light moonlight = {.type = COG_LIGHT_DIRECTIONAL, .color = MOON_COLOR, .intensity = MOON_INTENSITY,
                           .layers = LAYER_STONES};
    spawn(buffer, 1, (cog_entity){}, (const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
          (const void *const[]){&moon, &moonlight}, 2, &game.moon);
    spawn(buffer, 1, game.stage, (const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
          (const void *const[]){&origin, &(cog_light){}}, 2, &game.lantern_light);

    // Nodes at one depth draw in the order they were made: the yard and the help on its walls, then what is in it,
    // the lanterns, the lamplighter, the wisps and the spark, each spawned under its own node, and the text over the
    // floor last.
    cog_entity floor = sprite_at(buffer, game.stage, gfx_api->sprite_get("art/floor"),
                                 (cog_vec2){2 * INSIDE.x, 2 * INSIDE.y}, (cog_vec2){0, 0});
    ecs_api->command_buffer_add(buffer, &floor, 1, scene_api->visibility_component(), &(cog_visibility){true, LAYER_FLOOR});
    sprite_at(buffer, game.stage, gfx_api->sprite_get("art/wall"), (cog_vec2){YARD_WIDTH, YARD_HEIGHT},
              (cog_vec2){0, 0});
    help_line(buffer, goal_text, goal_at, goal_color);
    game.controls = help_line(buffer, controls_text, controls_at, controls_color);
    for (int i = 0; i < LIVES; i++) {
        game.life_icons[i] = sprite_at(buffer, game.stage, gfx_api->sprite_get("art/life"), (cog_vec2){0, 0},
                                       (cog_vec2){-INSIDE.x + 4 + 8 * (float)i, INSIDE.y + WALL / 2});
        ecs_api->command_buffer_add(buffer, &game.life_icons[i], 1, scene_api->visibility_component(),
                                    &(cog_visibility){true, LAYER_SPRITES});
    }
    game.lanterns = node_under_stage(buffer);
    game.player = sprite_at(buffer, game.stage, gfx_api->sprite_get(WALK_SHEET "#walk/0"), (cog_vec2){0, 0},
                            (cog_vec2){0, 0});
    ecs_api->command_buffer_add(buffer, &game.player, 1, game.components.thing, nullptr);
    ecs_api->command_buffer_add(buffer, &game.player, 1, game.components.hitbox, &PLAYER_HITBOX);
    game.wisps = node_under_stage(buffer);
    game.sparks = node_under_stage(buffer);
    game.level_name = hud_text(buffer, level_name_at, &level_name_style);
    game.score_text = hud_text(buffer, score_at, &score_style);
    game.message = hud_text(buffer, message_at, &message_style);
    controls_create(buffer);
    menus_create(buffer);
    apply(buffer);
    scene_api->set_listener(game.scene, game.camera);
    menus_show(MENU_TITLE);

    platform_api->on_window_close(on_close, nullptr);
    platform_api->on_window_focus(on_focus, nullptr);
    platform_api->on_app_suspend(on_suspend, nullptr);
    platform_api->on_app_resume(on_resume, nullptr);
    platform_api->on_app_low_memory(on_low_memory, nullptr);
    platform_api->on_gamepad_connect(on_gamepad, nullptr);
    gfx_api->on_lost(on_gfx_lost, nullptr);

    // The first level loads once the save has been read: the saved one, or the first without a save.
    game.level_index = game.loading_index = game.preloaded_index = -1;
    game.facing = (cog_vec2){1, 0};
    game.save_read = fs_api->read(SAVE_PATH);
    platform_api->on_update(update, nullptr);
}

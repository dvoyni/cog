// The prefabs example: turrets, bullets and a tower, each a prefab, a set of entities kept as one value outside the
// world and copied into it. Three come from files, files/*.prefab.json, and one is made in code. Every shape is scene's
// own white sprite in a colour. What to look for:
//
// - At the start a tower, a turret and a target. The tower holds two turrets, the right one's barrel red, which only the
//   tower's file says.
// - Every barrel points at the mouse, and fires a bullet at it every 0.8 seconds, which is gone 1.2 seconds later.
// - A click, or a tap, puts a turret there, labelled "Turret".
// - M puts in 1000 small turrets at once, over the whole window, which aim and fire as the others do.
// - W writes the target's prefab as a file, saves/target.prefab.json in the game's own save folder, and logs it.
// - S saves the game: the shots fired, counted at the top, and the world beside them, in saves/quick.json. L loads it
//   into a new world, which takes the old one's place: every turret, barrel and bullet is where it was, the bullets as
//   old as they were, and the count is what it was. It is there after a restart too. The words at the top and the
//   camera are in no save, by a tag.
// - C saves the same with the file cut off half way, as a full disk may leave one. L then logs that it is refused, and
//   why, and the game goes on as it was. S makes it whole again.
// - No error in the log but that one.
//
// Closing the window, or Cmd-Q, ends it.

#include <cog.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

static const cog_core_api *core_api;           // got right after the composition
static const cog_platform_api *platform_api;   // got right after the composition
static const cog_fs_api *fs_api;               // got right after the composition
static const cog_gfx_api *gfx_api;             // got right after the composition
static const cog_ecs_api *ecs_api;             // got right after the composition
static const cog_scene_api *scene_api;         // got right after the composition

// Updates per second; each moves the game on by one step of 1/RATE seconds.
enum { RATE = 60 };

// The units the camera shows down the window, the origin at its centre, +Y up.
enum { VIEW_HEIGHT = 600 };

static constexpr cog_color WHITE = {255, 255, 255, 255}, RED = {224, 72, 72, 255}, BACKGROUND = {24, 26, 40, 255};

// The world being played, with what is made anew for each. A load puts another in its place.
typedef struct level {
    cog_world world;
    cog_scene scene;
    cog_entity camera;
    cog_query turrets, bullets;
} level;

static level current;
static uint32_t shot_count;   // the game's own, saved beside the world

// ---- the game's components, described so that the prefabs' files can hold them

typedef struct turret {
    cog_entity barrel;   // of the same prefab: in each copy, the copy's own
    cog_prefab bullet;   // copied as it fires
    float reach;         // from its middle to the barrel's end
    float period;        // seconds from one bullet to the next
    float wait;          // seconds until the next: a prefab's file gives none, so it starts at 0, and a save keeps it
} turret;

typedef struct bullet {
    float speed;      // units a second
    float lifetime;   // seconds
    float spawned;    // the world's time when it appeared, which ecs fills
} bullet;

static const cog_field turret_fields[] = {
    COG_FIELD_ENTITY(turret, barrel),
    COG_FIELD_PREFAB(turret, bullet),
    COG_FIELD_FLOAT(turret, reach),
    COG_FIELD_FLOAT(turret, period),
    COG_FIELD_FLOAT(turret, wait),
};
static const cog_field bullet_fields[] = {
    COG_FIELD_FLOAT(bullet, speed),
    COG_FIELD_FLOAT(bullet, lifetime),
    COG_FIELD_SPAWN_TIME(bullet, spawned),
};

static cog_component turret_component, bullet_component;
static cog_component unsaved_tag;   // on what no save has, with all below it

// Before any prefab's file is loaded: a component it does not know, a file's reader skips.
static void register_components(void) {
    turret_component = ecs_api->component_register("game.turret", sizeof(turret));
    ecs_api->component_describe(turret_component, &(cog_component_desc){
        .fields = turret_fields, .field_count = sizeof turret_fields / sizeof *turret_fields});
    bullet_component = ecs_api->component_register("game.bullet", sizeof(bullet));
    ecs_api->component_describe(bullet_component, &(cog_component_desc){
        .fields = bullet_fields, .field_count = sizeof bullet_fields / sizeof *bullet_fields});
    unsaved_tag = ecs_api->component_register("game.unsaved", 0);
}

// ---- the prefabs

static cog_prefab turret_prefab, tower_prefab, target_prefab;

// The turret's file names its bullet's, and the tower's file the turret's, so loading these two loads all three.
static void load_prefabs(void) {
    turret_prefab = ecs_api->prefab_get("turret.prefab.json");
    tower_prefab = ecs_api->prefab_get("tower.prefab.json");
    ecs_api->prefabs_load((const cog_prefab[]){turret_prefab, tower_prefab}, 2, true);
}

static bool has_loaded(void) {
    return ecs_api->prefab_get_state(turret_prefab, true) == COG_RESOURCE_READY &&
           ecs_api->prefab_get_state(tower_prefab, true) == COG_RESOURCE_READY;
}

// Records a square of the target, under parent.
static cog_entity record_square(cog_command_buffer buffer, cog_entity parent, float size, cog_color color) {
    cog_entity square;
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->node_component(), scene_api->transform_component(),
                                scene_api->sprite_component()},
        (const void *const[]){&(cog_node){.parent = parent},
                              &(cog_transform){{0, 0, 0}, cog_quat_identity(), {1, 1, 1}},
                              &(cog_sprite){gfx_api->sprite_get("cog:sprites/white"), {size, size}, color}},
        3, &square);
    return square;
}

// The prefab made in code: recorded by the commands that would put it into a world, then closed.
static void make_target(void) {
    cog_command_buffer buffer = ecs_api->prefab_get_command_buffer();
    cog_entity board = record_square(buffer, (cog_entity){}, 60, WHITE);
    cog_entity ring = record_square(buffer, board, 40, RED);
    cog_entity middle = record_square(buffer, ring, 20, WHITE);
    ecs_api->command_buffer_set_entity_name(buffer, board, "target");
    ecs_api->command_buffer_set_entity_name(buffer, middle, "middle");
    target_prefab = ecs_api->prefab_create(core_api->new_resource_id(), buffer, board);
}

// Writes the target as the file it could have come from.
static void write_target(void) {
    char *text = cog_prefab_serialize(target_prefab);
    if (!text) return;
    fs_api->close(fs_api->write("saves/target.prefab.json", (cog_bytes){text, strlen(text)}));   // the data is copied
    core_api->log(COG_LOG_INFO, "wrote saves/target.prefab.json:\n%s", text);
    core_api->free(text);
}

// ---- copies of them

// Records count copies of a prefab, each at a transform of its own.
static void place(cog_command_buffer buffer, cog_prefab prefab, const cog_transform *transforms, uint32_t count) {
    ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = prefab, .count = count,
        .components = (const cog_component[]){scene_api->transform_component()},
        .values = (const void *const[]){transforms}, .component_count = 1});
}

static void place_one(cog_command_buffer buffer, cog_prefab prefab, cog_vec2 at) {
    place(buffer, prefab, &(cog_transform){{at.x, at.y, 0}, cog_quat_identity(), {1, 1, 1}}, 1);
}

static void place_crowd(cog_command_buffer buffer) {
    enum { COLUMNS = 40, ROWS = 25, STEP_X = 20, STEP_Y = 22 };
    static cog_transform transforms[COLUMNS * ROWS];
    for (int i = 0; i < COLUMNS * ROWS; i++)
        transforms[i] = (cog_transform){{(float)(i % COLUMNS - COLUMNS / 2) * STEP_X + STEP_X / 2,
                                         (float)(i / COLUMNS - ROWS / 2) * STEP_Y, 0},
                                        cog_quat_identity(), {0.35f, 0.35f, 1}};
    place(buffer, turret_prefab, transforms, COLUMNS * ROWS);
}

// ---- the turrets and their bullets

// Turns every barrel to the pointer, and fires where the wait is over.
static void aim_turrets(cog_command_buffer buffer, cog_vec2 pointer) {
    uint32_t count;
    cog_chunk *chunks = ecs_api->query_chunks(current.turrets, &count);
    for (uint32_t i = 0; i < count; i++) {
        turret *rows = cog_chunk_column(&chunks[i], 0);
        const cog_world_transform *places = cog_chunk_column(&chunks[i], 1);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            turret *each = &rows[row];
            cog_mat4 matrix = places[row].matrix;
            cog_vec3 middle = cog_mat4_transform_point(matrix, (cog_vec3){0, 0, 0});
            float angle = atan2f(pointer.y - middle.y, pointer.x - middle.x);
            cog_quat aim = cog_quat_from_axis_angle((cog_vec3){0, 0, 1}, angle);
            cog_vec3 end = cog_quat_rotate(aim, (cog_vec3){each->reach, 0, 0});
            cog_transform *barrel = ecs_api->entity_write(current.world, each->barrel, scene_api->transform_component());
            if (barrel) {
                barrel->position = (cog_vec3){end.x / 2, end.y / 2, 0};
                barrel->rotation = aim;
            }
            each->wait -= 1.0f / RATE;
            if (each->wait > 0) continue;
            each->wait += each->period;
            float scale = matrix.m[0];   // a turret itself never turns
            place(buffer, each->bullet,
                  &(cog_transform){cog_mat4_transform_point(matrix, end), aim, {scale, scale, 1}}, 1);
            shot_count++;
        }
    }
}

static void fly_bullets(cog_command_buffer buffer) {
    double time = ecs_api->world_get_time(current.world);
    uint32_t count;
    cog_chunk *chunks = ecs_api->query_chunks(current.bullets, &count);
    for (uint32_t i = 0; i < count; i++) {
        const cog_entity *entities = cog_chunk_ids(&chunks[i]);
        const bullet *rows = cog_chunk_column(&chunks[i], 0);
        cog_transform *transforms = cog_chunk_column(&chunks[i], 1);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            cog_vec3 step = cog_quat_rotate(transforms[row].rotation, (cog_vec3){rows[row].speed / RATE, 0, 0});
            transforms[row].position.x += step.x;
            transforms[row].position.y += step.y;
            if (time - rows[row].spawned > rows[row].lifetime)
                ecs_api->command_buffer_destroy_entities(buffer, &entities[row], 1);
        }
    }
}

// ---- a world to play in

static cog_gfx_text help_text, count_text;   // shown in every level, one after another

static void make_texts(void) {
    cog_gfx_font font = gfx_api->font_get("cog:fonts/default");
    const cog_gfx_text_style style = {.size = 16, .align = COG_GFX_TEXT_ALIGN_CENTER};
    help_text = gfx_api->text_create(core_api->new_resource_id(), font,
                                     "Click: a turret    M: 1000 more    W: write the target's file\n"
                                     "S: save    L: load    C: save, cut off half way", &style);
    count_text = gfx_api->text_create(core_api->new_resource_id(), font, "", &style);
}

static void show_shot_count(void) {
    static uint32_t shown = UINT32_MAX;
    if (shown == shot_count) return;
    shown = shot_count;
    char text[32];
    snprintf(text, sizeof text, "Shots: %u", shot_count);
    gfx_api->text_update(count_text, text, nullptr);
}

// Records what every level has and no save: the camera, the help, and the count below it, which needs no tag of its own.
static cog_entity record_camera_and_texts(cog_command_buffer buffer) {
    cog_entity camera, help;
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->transform_component(), scene_api->camera_component(), unsaved_tag},
        (const void *const[]){&(cog_transform){{0, 0, 0}, cog_quat_identity(), {1, 1, 1}},
                              &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .height = VIEW_HEIGHT,
                                            .clear_color = BACKGROUND},
                              nullptr},
        3, &camera);
    const cog_component components[] = {scene_api->node_component(), scene_api->transform_component(),
                                        scene_api->text_component(), scene_api->draw_order_component(), unsaved_tag};
    ecs_api->command_buffer_create_entities(
        buffer, 1, components,
        (const void *const[]){&(cog_node){}, &(cog_transform){{0, 262, 0}, cog_quat_identity(), {1, 1, 1}},
                              &(cog_text){.text = help_text, .color = WHITE}, &(cog_draw_order){1}, nullptr},
        5, &help);
    ecs_api->command_buffer_create_entities(
        buffer, 1, components,
        (const void *const[]){&(cog_node){.parent = help}, &(cog_transform){{0, -34, 0}, cog_quat_identity(), {1, 1, 1}},
                              &(cog_text){.text = count_text, .color = WHITE}, &(cog_draw_order){1}},
        4, nullptr);
    return camera;
}

static level make_level(void) {
    level made = {.world = ecs_api->world_create()};
    made.scene = scene_api->create(made.world);
    made.turrets = ecs_api->query_create(
        made.world,
        (const cog_term[]){{turret_component, 0}, {scene_api->world_transform_component(), COG_TERM_READONLY}}, 2);
    made.bullets = ecs_api->query_create(
        made.world, (const cog_term[]){{bullet_component, COG_TERM_READONLY}, {scene_api->transform_component(), 0}}, 2);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(made.world);
    made.camera = record_camera_and_texts(buffer);
    ecs_api->world_submit(made.world, buffer);
    ecs_api->world_drain_buffers(made.world);   // so that the first update has a camera
    return made;
}

static void destroy_level(level *old) {
    scene_api->destroy(old->scene);
    ecs_api->world_destroy(old->world);
}

// ---- the save

static const char save_path[] = "saves/quick.json";
static cog_file save_file;   // being read, 0 while none is

// Writes {"shots": 120, "world": [...]}, or its first half alone.
static void write_save(bool is_cut_off) {
    cog_json_writer out = {};
    cog_json_writer_begin_object(&out, nullptr);
    cog_json_write_uint64(&out, "shots", shot_count);
    cog_world_write_json(&out, "world", current.world, &(cog_world_writing){.unsaved = unsaved_tag});
    cog_json_writer_end_object(&out);
    size_t size = is_cut_off ? out.size / 2 : out.size;
    fs_api->close(fs_api->write(save_path, (cog_bytes){out.ptr, size}));   // the data is copied
    core_api->free(out.ptr);
    core_api->log(COG_LOG_INFO, "saved %s, %u shots, %zu bytes%s", save_path, shot_count, size,
                  is_cut_off ? ", cut off half way" : "");
}

// Reads a save into a new level, which takes the current one's place. One that is refused leaves that as it is.
static void load_save(cog_bytes text) {
    level loading = make_level();
    cog_world_recording recording = {};
    uint64_t saved_shot_count = 0;
    cog_json_string name;
    cog_json in = cog_json_open(text);
    cog_json_begin_object(&in);
    while (cog_json_take_field(&in, &name)) {
        if (cog_json_is_equal(name, "shots")) saved_shot_count = cog_json_read_uint64(&in);
        else if (cog_json_is_equal(name, "world")) recording = cog_world_read_json(loading.world, &in);
        else cog_json_skip(&in);
    }
    if (!cog_json_close(&in) || recording.state != COG_RESOURCE_READY) {
        core_api->log(COG_LOG_INFO, "%s is refused, and the game goes on as it was", save_path);
        ecs_api->command_buffer_discard(recording.buffer);   // nothing where the world itself was refused
        destroy_level(&loading);
        return;
    }
    ecs_api->world_submit(loading.world, recording.buffer);
    ecs_api->world_drain_buffers(loading.world);
    scene_api->update(loading.scene);   // so that this frame shows it
    destroy_level(&current);
    current = loading;
    shot_count = (uint32_t)saved_shot_count;
    core_api->log(COG_LOG_INFO, "loaded %s, %u shots", save_path, shot_count);
}

// Goes on with the save's reading, begun some updates ago.
static void finish_reading_save(void) {
    cog_file_state state = fs_api->poll(save_file);
    if (state == COG_FILE_PENDING) return;
    if (state == COG_FILE_READY) load_save(fs_api->get_data(save_file));
    else core_api->log(COG_LOG_INFO, "there is no save yet: S makes one");
    fs_api->close(save_file);
    save_file = (cog_file){};
}

// ---- the game

// The mouse, or the last finger, in the world's units.
static cog_vec2 find_pointer(void) {
    cog_ray ray;
    scene_api->camera_get_ray(current.scene, current.camera, platform_api->get_mouse_position(), &ray);
    return (cog_vec2){ray.origin.x, ray.origin.y};
}

static bool has_started;

static void update(void *) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(current.world);
    cog_vec2 pointer = find_pointer();
    if (!has_started && has_loaded()) {
        place_one(buffer, tower_prefab, (cog_vec2){-180, 0});
        place_one(buffer, turret_prefab, (cog_vec2){0, 0});
        place_one(buffer, target_prefab, (cog_vec2){180, 0});
        core_api->log(COG_LOG_INFO, "the prefabs are loaded");
        has_started = true;
    }
    // Before the turret has loaded these do nothing.
    if (platform_api->is_mouse_button_pressed(COG_MOUSE_LEFT)) place_one(buffer, turret_prefab, pointer);
    if (platform_api->is_key_pressed(COG_KEY_M)) place_crowd(buffer);
    if (platform_api->is_key_pressed(COG_KEY_W)) write_target();
    aim_turrets(buffer, pointer);
    fly_bullets(buffer);
    ecs_api->world_submit(current.world, buffer);
    ecs_api->world_drain_buffers(current.world);
    scene_api->update(current.scene);

    // The world is saved, and left, only once all it had to do in this update is done.
    if (platform_api->is_key_pressed(COG_KEY_S)) write_save(false);
    if (platform_api->is_key_pressed(COG_KEY_C)) write_save(true);
    if (platform_api->is_key_pressed(COG_KEY_L) && !save_file.id) save_file = fs_api->read(save_path);
    if (save_file.id) finish_reading_save();
    show_shot_count();
}

int main(void) {
    cog_plugin_register_builtins();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    fs_api = cog_fs_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();

    platform_api->set_window_title("cog: prefabs");
    platform_api->set_window_size((cog_size){800, 600});
    platform_api->set_update_rate(RATE, 0);

    // The game's own folder in the user's data folder.
    fs_api->mount_read_write(fs_api->rw_create_disk("cog-example-prefabs", ""), "saves", 100);

    register_components();
    load_prefabs();
    make_target();
    make_texts();
    current = make_level();

    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}

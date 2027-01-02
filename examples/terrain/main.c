// The terrain example: an island of 512 by 512 metres to fly over, walk, dig and paint, in four terrains which the
// build cuts from one land by cogtool cut-landscape. All its files are cog's own, and art.py beside this file writes
// them. What to look for:
//
// - The island lies in the sea, seen from the air: a beach, grass with pines, a mountain with a cliff, and an earthen
//   path. Nothing shows where its four terrains meet, in the middle.
// - A drag looks around, W, A, S and D or the arrows fly, and so does the pad at the left, up and down, which turns to
//   the sides: all that a finger needs.
// - Walk: down on the ground under the camera, and on from there on foot, over hills and into craters.
// - A click, or a tap, digs a crater with burnt ground in it, across the terrains' edges too. Trees and stones go down
//   with the ground.
// - The right button, held and moved, paints a path. With Paint on the left button and a finger do.
// - The hole by the path's south-east end: stairs go down into a cave with a lamp, a mesh, which is walked too.
// - Winter: the same land under snow, by another material, and the pines white. Again, and it is summer.
// - Triplanar: the cliff's rock is mixed from three sides, with no line where it turns and a softer pattern. Hide
//   repeats: off, the grounds' patterns are seen to repeat from the air. The first time a choice of the two is shown,
//   the land is gone for a moment, while its shader compiles.
// - Detail: drawn to the left the far land grows simple, and its peaks blunt, with no gap.
// - Picture: drawn to the left, one picture of the whole land takes the grounds' place, from the far end nearer and
//   nearer. Their patterns are gone there, and with them what was dug or painted, which the picture has not.
// - Fog, or the key F: from haze, which hides where the sea ends, to mist, which lies on the sea and the beach with the
//   mountain standing out of it, to none, and to haze again. No choice stops a frame, nor does the land blink.
// - Fly down into the sea by the beach: all is the water's green at once, and as it was as the camera comes up.
// - No error in the log.
//
// Closing the window, or Cmd-Q, ends it.

#include <cog.h>

#include <math.h>

static const cog_core_api *core_api;           // got right after the composition
static const cog_platform_api *platform_api;   // got right after the composition
static const cog_fs_api *fs_api;               // got right after the composition
static const cog_gfx_api *gfx_api;             // got right after the composition
static const cog_ecs_api *ecs_api;             // got right after the composition
static const cog_scene_api *scene_api;         // got right after the composition
static const cog_terrain_api *terrain_api;     // got right after the composition
static const cog_ui_api *ui_api;               // got right after the composition

static constexpr cog_color WHITE = {255, 255, 255, 255}, YELLOW = {255, 214, 90, 255}, PANEL = {24, 30, 44, 200},
                           TRACK = {70, 82, 108, 255}, BUTTON = {60, 104, 168, 255}, BUTTON_ON = {196, 120, 40, 255},
                           SKY = {150, 186, 222, 255};

// The sun lights the first two, and the cave's lamp the third alone, as art.py says: no light casts a shadow yet. The
// cave's stairs and floor have the last beside theirs, for the ray that finds what is walked on.
enum { LAND_LAYER = 1, SEA_LAYER = 2, CAVE_LAYER = 4, CONTROLS_LAYER = 8, FLOOR_LAYER = 16 };

// Updates per second; each moves the game on by one step of 1/RATE seconds.
enum { RATE = 60 };

static cog_world world;
static cog_scene scene;
static cog_ui ui;
static cog_entity camera;
static bool is_shown;   // the island, once its files are there

static cog_transform make_transform(cog_vec3 position, cog_quat rotation) {
    return (cog_transform){position, rotation, {1, 1, 1}};
}

// ---- the land: its size, its hole and its grounds, as art.py has them

static constexpr float LAND_SIDE = 512, GRID_STEP = 2;
static constexpr cog_vec3 HOLE = {56, 11, 40};   // its corner of least x and z, where the cave's mesh goes
static constexpr cog_vec2 CAVE_MIDDLE = {60, 58};
static constexpr float CAVE_RADIUS = 21;

// Their numbers in the materials' sets.
enum { GRASS, ROCK, SAND, GRAVEL, PATH, BURNT };

// ---- how the land looks: a material for each season and each choice of features

enum { SUMMER, WINTER, SEASON_COUNT };
enum { HIDE_REPEATS = 1, TRIPLANAR = 2, FEATURE_CHOICES = 4 };

static cog_material looks[SEASON_COUNT][FEATURE_CHOICES];

// The seasons' own files have HIDE_REPEATS, as a game's would have what it wants. Once a terrain has loaded, which
// brings the shader they name.
static void load_looks(void) {
    looks[SUMMER][HIDE_REPEATS] = scene_api->material_get("looks/summer.material.json");   // loaded: the terrains' own
    looks[WINTER][HIDE_REPEATS] = scene_api->material_get("looks/winter.material.json");
}

// Features are fixed once a material is made, so another choice is another material, here over the file's textures. Its
// shader compiles as it is first drawn, and until then, a few frames, the land is not there.
static cog_material make_look(uint32_t season, uint32_t features) {
    const char *names[2];
    uint32_t count = 0;
    if (features & HIDE_REPEATS) names[count++] = "HIDE_REPEATS";
    if (features & TRIPLANAR) names[count++] = "TRIPLANAR";
#define LOOK_TEXTURE(name) \
    {name, gfx_api->texture_get(season == WINTER ? "looks/winter.material.json#" name \
                                                 : "looks/summer.material.json#" name)}
    const cog_material_texture textures[] = {LOOK_TEXTURE("base_color_texture"), LOOK_TEXTURE("normal_texture"),
                                             LOOK_TEXTURE("height_texture")};
#undef LOOK_TEXTURE
    const float repeat_every[] = {5, 11, 4, 4, 5, 4};   // metres, a number for each ground, as in the files
    return scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){
        .shader = gfx_api->shader_get("cog:shaders/terrain"), .features = names, .feature_count = count,
        .vars = &(cog_material_var){"repeat_every", repeat_every, sizeof repeat_every / sizeof *repeat_every},
        .var_count = 1, .textures = textures, .texture_count = sizeof textures / sizeof *textures});
}

// Gives every terrain in the world the material of a season and of a choice of features.
static void show_look(uint32_t season, uint32_t features) {
    cog_material *look = &looks[season][features];
    if (!look->id) *look = make_look(season, features);
    cog_query query = ecs_api->query_create(
        world, (const cog_term[]){{terrain_api->component(), COG_TERM_READONLY}, {scene_api->material_component(), 0}},
        2);
    uint32_t chunk_count;
    const cog_chunk *chunks = ecs_api->query_chunks(query, &chunk_count);
    for (uint32_t i = 0; i < chunk_count; i++) {
        cog_material *materials = cog_chunk_column(&chunks[i], 1);
        for (uint32_t row = 0; row < chunks[i].count; row++) materials[row] = *look;
    }
    ecs_api->query_destroy(query);
}

// ---- the fog: three looks for the air, and the water's

enum { HAZE, MIST, CLEAR, FOG_LOOK_COUNT };

static const char *const FOG_WORDS[FOG_LOOK_COUNT] = {"Fog: haze", "Fog: mist", "Fog: none"};

static uint32_t fog_look = HAZE;

// The fog of the air in a look. Each thins with height, CLEAR's too, as the water's does: fog by height is another
// shader than fog that does not thin, so from one look to another only numbers change, and nothing compiles.
static cog_fog make_air_fog(uint32_t look) {
    cog_fog fog = scene_api->get_default_fog();   // what is not set here is as cog has it
    fog.color = SKY;   // so the sea's far end, the haze and the sky behind it are one
    fog.half_distance = 900;
    fog.thinning = 1000;
    if (look == MIST) {
        fog.form = COG_FOG_EXPONENTIAL;   // squared, so thin a layer would hardly show from above
        fog.color = (cog_color){200, 212, 224, 255};
        fog.half_distance = 40;
        fog.level = 2;
        fog.thinning = 4;
    }
    // It hides nothing, and the GPU works it out all the same. A game that never has fog gives its camera none.
    if (look == CLEAR) fog.most_cover = 0;
    return fog;
}

// The fog in the sea, which ends within a hand above it, so that from below the sky shows overhead.
static cog_fog make_water_fog(void) {
    cog_fog fog = scene_api->get_default_fog();
    fog.form = COG_FOG_EXPONENTIAL;
    fog.half_distance = 9;
    fog.color = (cog_color){24, 78, 92, 255};
    fog.thinning = 0.1f;
    return fog;
}

// ---- what stands on the land: pines and stones, put on the ground by get_points

enum { TREE_COUNT = 300, STONE_COUNT = 60, THING_COUNT = TREE_COUNT + STONE_COUNT, TRIED_COUNT = 2000 };

static cog_prefab island_prefab, pine_prefab, stone_prefab, cave_prefab;
static cog_entity things[THING_COUNT], crowns[TREE_COUNT];   // the trees first
static cog_transform thing_transforms[THING_COUNT];
static uint32_t tree_count, stone_count;

// Where a thing stands on the ground at point: a tree upright, a stone as the ground lies, and both sunk a little.
static void place_on_ground(cog_transform *transform, cog_terrain_point point, bool is_tree) {
    transform->position = point.position;
    transform->position.y -= is_tree ? 0.3f : 0.1f;
    if (is_tree) return;
    const cog_vec3 up = {0, 1, 0};
    transform->rotation = cog_quat_from_axis_angle(cog_vec3_normalize(cog_vec3_cross(up, point.normal)),
                                                   acosf(cog_clamp(point.normal.y, -1, 1)));
}

// Looks at many places spread over the land, and takes those whose ground suits a tree or a stone.
static void choose_places(void) {
    static cog_vec3 places[TRIED_COUNT];
    static cog_terrain_point points[TRIED_COUNT];
    for (uint32_t i = 0; i < TRIED_COUNT; i++)
        places[i] = (cog_vec3){(fmodf(0.7548777f * (float)i, 1) - 0.5f) * LAND_SIDE, 0,
                               (fmodf(0.5698403f * (float)i, 1) - 0.5f) * LAND_SIDE};
    terrain_api->get_points(world, places, points, TRIED_COUNT);
    for (uint32_t i = 0; i < TRIED_COUNT; i++) {
        const cog_terrain_point *point = &points[i];
        if (!point->terrain.generation || point->position.y < 1) continue;   // in the hole, or in the sea
        const float size = 0.8f + 0.6f * fmodf(0.618034f * (float)i, 1);
        cog_transform transform = {.rotation = cog_quat_from_euler(0, (float)i, 0)};
        const bool is_wood = sinf(places[i].x * 0.05f) * cosf(places[i].z * 0.04f) > -0.1f;
        if (point->ground == GRASS && point->normal.y > 0.9f && is_wood && tree_count < TREE_COUNT) {
            transform.scale = (cog_vec3){size, size, size};
            place_on_ground(&transform, *point, true);
            thing_transforms[tree_count++] = transform;
        } else if (point->ground != GRASS && point->ground != PATH && i % 3 == 0 && stone_count < STONE_COUNT) {
            transform.scale = (cog_vec3){2 * size, 2 * size, 2 * size};
            place_on_ground(&transform, *point, false);
            thing_transforms[TREE_COUNT + stone_count++] = transform;
        }
    }
}

// Once the ground has changed: all of them again on what there is now.
static void settle_things(void) {
    cog_vec3 places[THING_COUNT];
    cog_terrain_point points[THING_COUNT];
    for (uint32_t i = 0; i < THING_COUNT; i++) places[i] = thing_transforms[i].position;
    terrain_api->get_points(world, places, points, THING_COUNT);
    for (uint32_t i = 0; i < THING_COUNT; i++) {
        if (!things[i].generation) continue;   // fewer were placed
        place_on_ground(&thing_transforms[i], points[i], i < TREE_COUNT);
        cog_transform *transform = ecs_api->entity_write(world, things[i], scene_api->transform_component());
        *transform = thing_transforms[i];
    }
}

static void color_crowns(uint32_t season) {
    cog_tint tints[TREE_COUNT];
    for (uint32_t i = 0; i < tree_count; i++) {
        const uint8_t light = (uint8_t)(i % 5 * 8);
        tints[i].color = season == WINTER ? (cog_color){215, 225, 235, 255}
                                          : (cog_color){(uint8_t)(58 + light), (uint8_t)(92 + light), 52, 255};
    }
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_set_or_add(buffer, crowns, tree_count, scene_api->tint_component(), tints);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
}

// ---- digging and painting: an area of the world, read, changed and written, whichever terrains it lies in

static cog_terrain_area make_area(cog_vec3 middle, int32_t reach) {
    return (cog_terrain_area){(int32_t)lroundf(middle.x / GRID_STEP) - reach,
                              (int32_t)lroundf(middle.z / GRID_STEP) - reach, 2 * (uint32_t)reach + 1,
                              2 * (uint32_t)reach + 1};
}

// How near point i of area is to middle: 1 there, and 0 from radius metres on.
static float get_nearness(cog_terrain_area area, uint32_t i, cog_vec3 middle, float radius) {
    const float x = (float)(area.x + (int32_t)(i % area.width)) * GRID_STEP - middle.x;
    const float z = (float)(area.z + (int32_t)(i / area.width)) * GRID_STEP - middle.z;
    return fmaxf(0, 1 - hypotf(x, z) / radius);
}

// 255 would wipe the grounds below for good: with 240 a little of each stays, to be painted back.
static constexpr float MOST_PAINT = 240;

static void dig(cog_vec3 middle) {
    enum { REACH = 6, SIDE = 2 * REACH + 1 };
    static constexpr float RADIUS = 11, DEPTH = 5;
    // Above the cave the ground stays, or its walls would stand out of it.
    if (hypotf(middle.x - CAVE_MIDDLE.x, middle.z - CAVE_MIDDLE.y) < CAVE_RADIUS + RADIUS) return;
    const cog_terrain_area area = make_area(middle, REACH);
    float heights[SIDE * SIDE];
    uint8_t burnt[SIDE * SIDE];
    terrain_api->read_heights(world, area, heights);
    terrain_api->read_ground(world, area, BURNT, burnt);
    for (uint32_t i = 0; i < SIDE * SIDE; i++) {
        const float share = cog_clamp(get_nearness(area, i, middle, RADIUS) * 1.5f, 0, 1);
        heights[i] -= DEPTH * share * share * (3 - 2 * share);   // past the land's edge COG_TERRAIN_HOLE, and stays it
        burnt[i] = (uint8_t)fmaxf(burnt[i], MOST_PAINT * share);
    }
    terrain_api->write_heights(world, area, heights);
    terrain_api->write_ground(world, area, BURNT, burnt);
    settle_things();
}

static void paint_spot(cog_vec3 middle) {
    enum { REACH = 2, SIDE = 2 * REACH + 1 };
    static constexpr float RADIUS = 4;   // twice the metres between two points, so that it always finds some
    const cog_terrain_area area = make_area(middle, REACH);
    uint8_t path[SIDE * SIDE];
    terrain_api->read_ground(world, area, PATH, path);
    for (uint32_t i = 0; i < SIDE * SIDE; i++)
        path[i] = (uint8_t)fmaxf(path[i], MOST_PAINT * fminf(1, 2 * get_nearness(area, i, middle, RADIUS)));
    terrain_api->write_ground(world, area, PATH, path);
}

// A path from where the pointer was to where it is, in spots a grid step apart.
static void paint(cog_vec3 from, cog_vec3 to) {
    const float length = cog_vec3_length(cog_vec3_sub(to, from));
    const uint32_t spot_count = 1 + (uint32_t)(length / GRID_STEP);
    for (uint32_t i = 1; i <= spot_count; i++)
        paint_spot(cog_vec3_lerp(from, to, (float)i / (float)spot_count));
}

// ---- the controls: buttons, two sliders and a pad, in units of which the window is 600 high

enum { WALK_BUTTON, PAINT_BUTTON, WINTER_BUTTON, TRIPLANAR_BUTTON, REPEATS_BUTTON, FOG_BUTTON, BUTTON_COUNT };
enum { SLIDER_WIDTH = 120, THUMB_WIDTH = 16, PAD_SIDE = 130 };

static const char *const BUTTON_WORDS[BUTTON_COUNT] = {"Walk", "Paint", "Winter", "Triplanar", "Hide repeats",
                                                       FOG_WORDS[HAZE]};

enum { DETAIL_SLIDER, PICTURE_SLIDER, SLIDER_COUNT };

static const char *const SLIDER_WORDS[SLIDER_COUNT] = {"Detail", "Picture"};

static cog_entity buttons[BUTTON_COUNT], sliders[SLIDER_COUNT], thumbs[SLIDER_COUNT], pad;
static cog_gfx_text button_texts[BUTTON_COUNT];
static float slid[SLIDER_COUNT] = {0.5f, 1};   // where each thumb is, 0 to 1
static bool is_on[BUTTON_COUNT] = {[REPEATS_BUTTON] = true};
static cog_vec2 pad_push;   // -1 to 1, to the right and forward; 0 while it is not held

static cog_ui_element make_button(uint32_t which) {
    return (cog_ui_element){.color = is_on[which] ? BUTTON_ON : BUTTON, .flags = COG_UI_AUTO_SIZE | COG_UI_TARGET,
                            .align_x = COG_UI_CENTER, .align_y = COG_UI_CENTER, .padding = {10, 12, 10, 12}};
}

static cog_ui_element make_thumb(float at) {
    return (cog_ui_element){.color = YELLOW, .flags = COG_UI_LEFT | COG_UI_FILL_Y, .width = THUMB_WIDTH,
                            .edges = {-THUMB_WIDTH * at, 0, 0, 0}, .edges_share = {at, 0, 0, 0}};
}

static cog_entity record_element(cog_command_buffer buffer, cog_entity parent, cog_ui_element element) {
    cog_entity entity;
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->node_component(), ui_api->element_component(),
                                scene_api->visibility_component()},
        (const void *const[]){&(cog_node){.parent = parent}, &element,
                              &(cog_visibility){.visible = true, .layers = CONTROLS_LAYER}},
        3, &entity);
    return entity;
}

static cog_gfx_text record_label(cog_command_buffer buffer, cog_entity parent, const char *string) {
    cog_gfx_text text = gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"),
                                             string, &(cog_gfx_text_style){.size = 16});
    record_element(buffer, parent, (cog_ui_element){.text = text, .color = WHITE, .flags = COG_UI_AUTO_SIZE});
    return text;
}

static void add_controls(cog_command_buffer buffer) {
    cog_entity controls_camera;
    const cog_transform transform = make_transform((cog_vec3){0}, cog_quat_identity());
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->node_component(), scene_api->transform_component(),
                                scene_api->camera_component()},
        (const void *const[]){&(cog_node){}, &transform,
                              &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .height = 600,
                                            .layers = CONTROLS_LAYER, .order = 1, .keep_color = true}},
        3, &controls_camera);
    cog_entity root = record_element(buffer, controls_camera, (cog_ui_element){
        .flags = COG_UI_FILL, .layout = COG_UI_VERTICAL, .align_y = COG_UI_END, .gap_y = 12,
        .padding = {12, 12, 12, 12}});
    pad = record_element(buffer, root, (cog_ui_element){
        .color = PANEL, .flags = COG_UI_TARGET | COG_UI_DRAGGABLE, .align_x = COG_UI_CENTER,
        .align_y = COG_UI_CENTER, .width = PAD_SIDE, .height = PAD_SIDE});
    record_label(buffer, pad, "Go");
    cog_entity panel = record_element(buffer, root, (cog_ui_element){
        .color = PANEL, .flags = COG_UI_AUTO_SIZE | COG_UI_TARGET, .layout = COG_UI_HORIZONTAL,
        .align_y = COG_UI_CENTER, .align_self_x = COG_UI_CENTER, .padding = {12, 8, 12, 8}, .gap_x = 10});
    for (uint32_t i = 0; i < BUTTON_COUNT; i++) {
        buttons[i] = record_element(buffer, panel, make_button(i));
        button_texts[i] = record_label(buffer, buttons[i], BUTTON_WORDS[i]);
    }
    for (uint32_t i = 0; i < SLIDER_COUNT; i++) {
        cog_entity column = record_element(buffer, panel, (cog_ui_element){
            .flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_VERTICAL, .width = SLIDER_WIDTH, .gap_y = 4});
        record_label(buffer, column, SLIDER_WORDS[i]);
        sliders[i] = record_element(buffer, column, (cog_ui_element){
            .color = TRACK, .flags = COG_UI_TARGET | COG_UI_DRAGGABLE, .width_share = 1, .height = 24});
        thumbs[i] = record_element(buffer, sliders[i], make_thumb(slid[i]));
    }
}

static void write_element(cog_entity entity, cog_ui_element element) {
    *(cog_ui_element *)ecs_api->entity_write(world, entity, ui_api->element_component()) = element;
}

// The slider's middle is a detail of 1, as the author made the land, and its ends a twentieth of it and twice as much.
static void set_detail(float at) {
    cog_detail_settings settings = scene_api->get_detail_settings();
    settings.detail = fmaxf(0.05f, 2 * at);
    scene_api->set_detail_settings(&settings);
}

// Has the land's picture begin at up to a kilometre and take all over within 100 metres more, or, at the slider's right
// end, further than anything is seen. In cog they are 200 and 300 until a game sets them: this one's land is changed,
// and the picture is not, so it begins out of sight. It is of the summer, and so stays there in winter.
static void set_picture(float at) {
    cog_terrain_settings settings = terrain_api->get_settings();   // what is not set here stays as it is
    settings.picture_start = is_on[WINTER_BUTTON] || at == 1 ? 1e6f : 1000 * at;
    settings.picture_end = settings.picture_start + 100;
    terrain_api->set_settings(&settings);
}

static void move_slider(uint32_t which, float at) {
    slid[which] = at;
    write_element(thumbs[which], make_thumb(at));
    if (which == DETAIL_SLIDER) set_detail(at);
    else set_picture(at);
}

static void press_button(uint32_t which);

static void answer_controls(void) {
    uint32_t count;
    const cog_ui_interaction *interactions = ui_api->get_interactions(ui, &count);
    for (uint32_t i = 0; i < count; i++) {
        const cog_ui_interaction *told = &interactions[i];
        for (uint32_t which = 0; told->kind == COG_UI_CLICK && which < BUTTON_COUNT; which++)
            if (cog_entity_equal(told->entity, buttons[which])) press_button(which);
        const bool is_held = told->kind == COG_UI_DOWN || told->kind == COG_UI_DRAG;
        for (uint32_t which = 0; is_held && which < SLIDER_COUNT; which++) {
            if (!cog_entity_equal(told->entity, sliders[which])) continue;
            const cog_ui_box *box = ecs_api->entity_read(world, sliders[which], ui_api->box_component());
            const float along = told->position.x - box->rect.x - THUMB_WIDTH / 2.0f;
            move_slider(which, cog_clamp(along / (box->rect.w - THUMB_WIDTH), 0, 1));
        }
        if (is_held && cog_entity_equal(told->entity, pad)) {
            const cog_ui_box *box = ecs_api->entity_read(world, pad, ui_api->box_component());
            pad_push = (cog_vec2){cog_clamp((told->position.x - box->rect.x) / PAD_SIDE * 2 - 1, -1, 1),
                                  cog_clamp(1 - (told->position.y - box->rect.y) / PAD_SIDE * 2, -1, 1)};
        } else if ((told->kind == COG_UI_UP || told->kind == COG_UI_CANCEL) && cog_entity_equal(told->entity, pad)) {
            pad_push = (cog_vec2){0};
        }
    }
}

// ---- the player: a camera that flies over the land, or walks on it

static constexpr float EYE_HEIGHT = 1.7f, TALLEST_STEP = 0.9f, DEEPEST_WATER = 1;

static cog_vec3 eye = {40, 85, 285}, feet;   // feet count while Walk is on
static float yaw = 0.12f, pitch = -0.33f;    // radians

// The height of what is below from, the ground or the cave's floor, whichever is nearer; -INFINITY for nothing.
// scene_api->raycast leaves terrains out, so a game casts both, and it meets a mesh's box, so each stair is a mesh of
// its own. A hole lets the ray through, to the stairs, and under a hill the ground, which is hit from above alone, is
// no roof.
static float find_floor(cog_vec3 from) {
    const cog_ray ray = {from, {0, -1, 0}};
    cog_terrain_hit ground;
    cog_scene_hit floor_hit;
    float distance = INFINITY;
    if (terrain_api->raycast(world, ray, &ground)) distance = ground.distance;
    if (scene_api->raycast(scene, ray, FLOOR_LAYER, &floor_hit)) distance = fminf(distance, floor_hit.distance);
    return from.y - distance;
}

// Takes a step where there is a floor that is not too high, nor in deep water unless that is the way out.
static void walk(cog_vec3 step) {
    const cog_vec3 next = cog_vec3_add(feet, step);
    const float floor = find_floor((cog_vec3){next.x, next.y + EYE_HEIGHT, next.z});
    if (floor < feet.y + TALLEST_STEP && (floor > -DEEPEST_WATER || floor >= feet.y))
        feet = (cog_vec3){next.x, floor, next.z};
    // The eye follows a little behind, so that stairs do not shake it.
    eye = (cog_vec3){feet.x, cog_lerp(eye.y, feet.y + EYE_HEIGHT, 0.2f), feet.z};
}

static void fly(cog_vec3 step) {
    static constexpr float LEAST_HEIGHT = 2, SURFACE_GAP = 0.35f;
    static constexpr float SEABED = -14;   // at the land's edge, as art.py has it
    eye = cog_vec3_add(eye, step);
    cog_terrain_point below;
    terrain_api->get_points(world, &eye, &below, 1);   // all zero over the sea past the land, and over the hole
    const bool is_past_land = fmaxf(fabsf(eye.x), fabsf(eye.z)) >= LAND_SIDE / 2;
    const float lowest = (is_past_land ? SEABED : below.position.y) + LEAST_HEIGHT;
    eye.y = fmaxf(eye.y, lowest);
    // Never right at the sea's surface, where the near plane would cut it and show air and water at once, and a camera
    // has one fog: on down where it is going there and the water is deep enough, and up else.
    if (fabsf(eye.y) < SURFACE_GAP)
        eye.y = step.y < 0 && lowest <= -SURFACE_GAP ? -SURFACE_GAP : SURFACE_GAP;
}

static void move_player(void) {
    static constexpr float WALK_SPEED = 6, FLY_SPEED = 32, TURN_SPEED = 1.5f;   // a second
    const auto is_down = platform_api->is_key_down;
    const float ahead = pad_push.y + (float)(is_down(COG_KEY_W) || is_down(COG_KEY_UP)) -
                        (float)(is_down(COG_KEY_S) || is_down(COG_KEY_DOWN));
    const float right = (float)(is_down(COG_KEY_D) || is_down(COG_KEY_RIGHT)) -
                        (float)(is_down(COG_KEY_A) || is_down(COG_KEY_LEFT));
    yaw -= pad_push.x * TURN_SPEED / RATE;
    const bool is_walking = is_on[WALK_BUTTON];
    const cog_quat heading = cog_quat_from_euler(is_walking ? 0 : pitch, yaw, 0);
    const cog_vec3 way = cog_quat_rotate(heading, (cog_vec3){right, 0, -ahead});
    const cog_vec3 step = cog_vec3_scale(way, (is_walking ? WALK_SPEED : FLY_SPEED) / RATE);
    if (is_walking) walk(step);
    else fly(step);
    *(cog_transform *)ecs_api->entity_write(world, camera, scene_api->transform_component()) =
        make_transform(eye, cog_quat_from_euler(pitch, yaw, 0));
    const cog_fog air = make_air_fog(fog_look);
    *(cog_fog *)ecs_api->entity_write(world, camera, scene_api->fog_component()) =
        eye.y < 0 ? make_water_fog() : air;   // the cave's floor lies above the sea
    // The sky has the air's colour, or the mist would end in a line against it, since far away it is no pixel high.
    ((cog_camera *)ecs_api->entity_write(world, camera, scene_api->camera_component()))->clear_color = air.color;
}

// ---- the pointer: a click digs, a drag looks around, and the right button, or any with Paint on, paints

static bool pick_ground(cog_vec2 pixel, cog_vec3 *place) {
    cog_ray ray;
    cog_terrain_hit hit;
    if (!scene_api->camera_get_ray(scene, camera, pixel, &ray) || !terrain_api->raycast(world, ray, &hit)) return false;
    *place = hit.point.position;
    return true;
}

static void follow_pointer(void) {
    static bool is_held, is_dragged, is_painting, was_on_ground;
    static cog_vec2 pressed, before;
    static cog_vec3 painted;   // where the last spot is, if was_on_ground
    const cog_vec2 pointer = platform_api->get_mouse_position();
    const bool is_left = platform_api->is_mouse_button_down(COG_MOUSE_LEFT);
    const bool is_right = platform_api->is_mouse_button_down(COG_MOUSE_RIGHT);
    const bool is_free = !ui_api->is_pointer_taken(ui);
    if (!is_held && (is_left || is_right) && is_free) {
        is_held = true;
        is_painting = is_right || is_on[PAINT_BUTTON];
        is_dragged = was_on_ground = false;
        pressed = before = pointer;
    }
    if (!is_held) return;
    const cog_size window = platform_api->get_window_size();
    cog_vec3 place;
    if (is_painting) {
        const bool is_on_ground = pick_ground(pointer, &place);
        if (is_on_ground) {
            paint(was_on_ground ? painted : place, place);
            painted = place;
        }
        was_on_ground = is_on_ground;
    } else {
        // Moved further than a finger shakes, 9 pixels of 600, it is a drag, and no click.
        is_dragged |= cog_vec2_length(cog_vec2_sub(pointer, pressed)) > 0.015f * (float)window.h;
        if (is_dragged) {
            const cog_vec2 moved = cog_vec2_scale(cog_vec2_sub(pointer, before), 2.0f / (float)window.h);
            yaw -= moved.x;
            pitch = cog_clamp(pitch - moved.y, -1.5f, 1.5f);
        }
        if (!is_left && !is_dragged && pick_ground(pointer, &place)) dig(place);
    }
    before = pointer;
    is_held = is_left || is_right;
}

static void press_button(uint32_t which) {
    if (which == FOG_BUTTON) {   // no switch: the next look, which its word tells
        fog_look = (fog_look + 1) % FOG_LOOK_COUNT;
        gfx_api->text_update(button_texts[which], FOG_WORDS[fog_look], nullptr);
        return;
    }
    // Down on what is below, but into no deep water.
    if (which == WALK_BUTTON && !is_on[which]) {
        const float floor = find_floor(eye);
        if (floor < -DEEPEST_WATER) return;
        feet = (cog_vec3){eye.x, floor, eye.z};
    }
    is_on[which] = !is_on[which];
    write_element(buttons[which], make_button(which));
    if (which < WINTER_BUTTON) return;
    const uint32_t season = is_on[WINTER_BUTTON] ? WINTER : SUMMER;
    show_look(season, (is_on[REPEATS_BUTTON] ? HIDE_REPEATS : 0) | (is_on[TRIPLANAR_BUTTON] ? TRIPLANAR : 0));
    if (which != WINTER_BUTTON) return;
    color_crowns(season);
    set_picture(slid[PICTURE_SLIDER]);
}

// ---- the game

static bool is_loading = true;

static void follow_loading(void *, bool loading, float) {
    is_loading = loading;
}

static void load_files(void) {
    core_api->on_resource_progress(follow_loading, nullptr);
    // What cogtool cut the landscape into: a prefab of four terrains, which their files name the summer's material for.
    island_prefab = ecs_api->prefab_get("island/island.prefab.json");
    pine_prefab = ecs_api->prefab_get("pine.glb");
    stone_prefab = ecs_api->prefab_get("stone.glb");
    cave_prefab = ecs_api->prefab_get("cave.glb");
    ecs_api->prefabs_load((const cog_prefab[]){island_prefab, pine_prefab, stone_prefab, cave_prefab}, 4, true);
}

// A copy of the prefab at each of transforms, count of them, and their entities in roots, which may be NULL.
static void put_into_world(cog_prefab prefab, const cog_transform *transforms, uint32_t count, cog_entity *roots) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = prefab, .count = count, .components = (const cog_component[]){scene_api->transform_component()},
        .values = (const void *const[]){transforms}, .component_count = 1, .roots = roots});
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
}

static void show_island(void) {
    // The land's corner on a whole grid step, its middle at the world's.
    const cog_transform corner = make_transform((cog_vec3){-LAND_SIDE / 2, 0, -LAND_SIDE / 2}, cog_quat_identity());
    const cog_transform hole = make_transform(HOLE, cog_quat_identity());
    put_into_world(island_prefab, &corner, 1, nullptr);
    put_into_world(cave_prefab, &hole, 1, nullptr);
    choose_places();   // the terrains have loaded, so they answer as soon as they are in the world

    put_into_world(stone_prefab, thing_transforms + TREE_COUNT, stone_count, things + TREE_COUNT);
    // The pines' crowns are asked for too, to be coloured.
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    const cog_entity crown = ecs_api->prefab_find(pine_prefab, (cog_entity){0}, "Crown");
    ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = pine_prefab, .count = tree_count,
        .components = (const cog_component[]){scene_api->transform_component()},
        .values = (const void *const[]){thing_transforms}, .component_count = 1, .roots = things,
        .parts = &crown, .part_count = 1, .part_ids = crowns});
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    color_crowns(SUMMER);
    set_picture(slid[PICTURE_SLIDER]);
    load_looks();
    is_shown = true;
    core_api->log(COG_LOG_INFO, "the island is shown");
}

// The sun, and the sea, a wide plane that hides where the land ends.
static void add_sea(cog_command_buffer buffer) {
    cog_material material = scene_api->material_create(
        core_api->new_resource_id(), &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/lit"),
                                                           .cull = COG_GFX_CULL_BACK});   // from below it is clear
    scene_api->material_set_var(material, "base_color", (const float[]){0.03f, 0.13f, 0.20f, 1}, 4);
    scene_api->material_set_var(material, "roughness", (const float[]){0.35f}, 1);
    const cog_mesh plane = scene_api->mesh_get("cog:meshes/plane");
    cog_transform transform = {{0}, cog_quat_identity(), {6000, 1, 6000}};
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(),
                                scene_api->material_component(), scene_api->visibility_component()},
        (const void *const[]){&transform, &plane, &material, &(cog_visibility){.visible = true, .layers = SEA_LAYER}},
        4, nullptr);
    transform = make_transform((cog_vec3){0}, cog_quat_from_euler(-0.75f, 0.9f, 0));
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
        (const void *const[]){&transform, &(cog_light){.type = COG_LIGHT_DIRECTIONAL, .color = {1, 0.95f, 0.86f},
                                                       .intensity = 3.6f, .layers = LAND_LAYER | SEA_LAYER}},
        2, nullptr);
    scene_api->set_ambient_light(scene, (cog_vec3){0.26f, 0.31f, 0.38f});
}

static void update(void *) {
    ui_api->input(ui);
    if (!is_shown && !is_loading && ecs_api->prefab_get_state(island_prefab, true) == COG_RESOURCE_READY) show_island();
    if (is_shown) {
        answer_controls();
        if (platform_api->is_key_pressed(COG_KEY_F)) press_button(FOG_BUTTON);
        follow_pointer();
        move_player();
    }
    ui_api->update(ui);
    scene_api->update(scene);
}

int main(void) {
    cog_plugin_register_builtins();
    cog_plugin_register_builtins_3d();   // the loaders of materials' files and of glTF models
    cog_terrain_builtin_register();      // neither of the two does
    cog_decoder_register_png();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    fs_api = cog_fs_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    terrain_api = cog_terrain_api_get();
    ui_api = cog_ui_api_get();

    platform_api->set_window_title("cog: terrain");
    platform_api->set_window_size((cog_size){1000, 600});
    platform_api->set_update_rate(RATE, 0);

    fs_api->mount_read_only(fs_api->create_pack("data.pack"), "", 10);   // the example's data/, and the cut landscape

    world = ecs_api->world_create();
    scene = scene_api->create(world);
    ui = ui_api->create(scene);

    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_transform transform = make_transform(eye, cog_quat_from_euler(pitch, yaw, 0));
    const cog_fog fog = make_air_fog(HAZE);   // from the start, so that all is compiled for it as it is first drawn
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->transform_component(), scene_api->camera_component(),
                                scene_api->fog_component()},
        (const void *const[]){&transform, &(cog_camera){.fov_y = 0.95f, .near_plane = 0.2f, .far_plane = 3000,
                                                        .layers = LAND_LAYER | SEA_LAYER | CAVE_LAYER,
                                                        .clear_color = SKY},
                              &fog},
        3, &camera);
    add_sea(buffer);
    add_controls(buffer);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);

    load_files();
    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}

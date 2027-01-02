// The shadows example: a yard under the sun, a street by night and a room with walls of one side, to fly through, with
// the main settings of cog's shadows to try. All its models are cog's own, and art.py beside this file writes them.
// What to look for:
//
// - Yard: the shadows of a statue, a fence, a wire net, poles, trees and figures that walk, near by and far down the
//   way. Draw the sun low, and they grow long. Each foot meets its shadow, and nothing in the sun has stripes.
// - A plate on the ground there glows where a shadow falls on it, by a shader of the example's own, glow.wgsl.
// - Street: 16 lamps ask for shadows, and the 8 largest on the screen have them. Fly down the street: the shadows of
//   those ahead fade in as those behind are let go.
// - Room: its walls are seen from inside alone, and keep the sun out all the same. It comes by the windows alone.
// - At the top, how many shadow maps a frame draws in the mean, and how many it keeps, since nothing in
//   them has moved.
// - L switches the sun in the yard, the first lamp in the street and the lamp in the room.
// - Phone sets what suits a phone, at one press, and cog's own values again at the next.
// - The pad at the left, W, A, S and D or the arrows go, and a drag looks around.
// - No error in the log.
//
// A button has its key beside its word: Q and E turn the sun, and 1 to 9 take a setting's next value. Tab takes the
// next place. A setting that is not cog's own is orange. Closing the window, or Cmd-Q, ends it.

#include <cog.h>

#include <math.h>
#include <stdatomic.h>
#include <stdio.h>

static const cog_core_api *core_api;             // got right after the composition
static const cog_platform_api *platform_api;     // got right after the composition
static const cog_fs_api *fs_api;                 // got right after the composition
static const cog_gfx_api *gfx_api;               // got right after the composition
static const cog_ecs_api *ecs_api;               // got right after the composition
static const cog_scene_api *scene_api;           // got right after the composition
static const cog_ui_api *ui_api;                 // got right after the composition
static const cog_mesh_anim_api *mesh_anim_api;   // got right after the composition

static constexpr cog_color WHITE = {255, 255, 255, 255}, YELLOW = {255, 214, 90, 255}, PANEL = {24, 30, 44, 200},
                           TRACK = {70, 82, 108, 255}, BUTTON = {60, 104, 168, 255}, BUTTON_ON = {196, 120, 40, 255};
static constexpr float PI = 3.14159265f;

// The layer the camera of the places draws, and that of the controls'.
enum { WORLD_LAYER = 1, CONTROLS_LAYER = 2 };

// Updates per second; each moves the camera and the figures on by one step of 1/RATE seconds.
enum { RATE = 60 };

static cog_world world;
static cog_scene scene;
static cog_ui ui;
static cog_entity camera;
static bool is_shown;   // the places, once their files are there

static cog_transform make_transform(cog_vec3 position, float yaw, float size) {
    return (cog_transform){position, cog_quat_from_euler(0, yaw, 0), {size, size, size}};
}

static void show_entity(cog_entity entity, bool is_visible) {
    ((cog_visibility *)ecs_api->entity_write(world, entity, scene_api->visibility_component()))->visible = is_visible;
}

// ---- the shadows' settings: for each the values to try, cog's own first

enum { SAMPLES, SPACING, DISTANCE, CASCADES, SUN_SIZE, LAMP_SIZE, LEVEL, SMALLEST, LAMPS, SETTING_COUNT };

typedef struct setting {
    const char *name, *unit;
    uint32_t count;
    float values[5];
    uint32_t phone;   // which of them suits a phone
} setting;

static const setting SETTINGS[SETTING_COUNT] = {
    [SAMPLES] = {"Edge samples", "", 4, {3, 1, 5, 7}, 1},
    [SPACING] = {"Spacing", "", 4, {1, 2, 4, 0.5f}, 0},
    [DISTANCE] = {"Distance", " m", 4, {500, 150, 50, 20}, 2},
    [CASCADES] = {"Cascades", "", 5, {4, 3, 2, 1, 0}, 3},
    [SUN_SIZE] = {"Sun's map", "", 4, {2048, 1024, 512, 4096}, 1},
    [LAMP_SIZE] = {"Lamp's map", "", 4, {1024, 512, 256, 2048}, 0},
    [LEVEL] = {"Level", "", 3, {COG_SCENE_LEVEL_FADING, COG_SCENE_LEVEL_SWITCHING, COG_SCENE_LEVEL_SIMPLEST}, 2},
    [SMALLEST] = {"Smallest", " px", 4, {0, 20, 60, 150}, 0},
    [LAMPS] = {"Lamps", "", 5, {8, 4, 1, 0, 16}, 2}};
static uint32_t choices[SETTING_COUNT];   // which of its values each has

static float get_value(uint32_t which) {
    return SETTINGS[which].values[choices[which]];
}

static bool is_set_for_phone(void) {
    for (uint32_t i = 0; i < SETTING_COUNT; i++)
        if (choices[i] != SETTINGS[i].phone) return false;
    return true;
}

static void apply_settings(void) {
    cog_shadow_settings shadows = scene_api->get_shadow_settings();   // what is not set here stays as it is
    shadows.sun_edge.samples = shadows.spot_edge.samples = (uint32_t)get_value(SAMPLES);
    shadows.sun_edge.spacing = shadows.spot_edge.spacing = get_value(SPACING);
    shadows.camera.distance = get_value(DISTANCE);
    shadows.camera.cascades = (uint32_t)get_value(CASCADES);
    shadows.sun_size = (uint32_t)get_value(SUN_SIZE);
    shadows.spot_size = (uint32_t)get_value(LAMP_SIZE);
    shadows.level_choice = (cog_scene_level_choice)get_value(LEVEL);
    shadows.smallest_size = get_value(SMALLEST);
    shadows.most_spots = (uint32_t)get_value(LAMPS);
    scene_api->set_shadow_settings(&shadows);
}

// ---- the models: the three places and a street lamp in one file, and what stands in them

enum { YARD, STREET, ROOM, PLACE_COUNT };
enum { PLACES, STATUE, TREE, WALKER, MODEL_COUNT };

static const char *const PLACE_NAMES[PLACE_COUNT] = {"Yard", "Street", "Room"};   // the objects' in the file too
static const char *const MODEL_FILES[MODEL_COUNT] = {"places.glb", "statue.glb", "tree.glb", "walker.glb"};
static cog_prefab models[MODEL_COUNT];

static cog_entity places[PLACE_COUNT];   // the root of each, one of them visible
static uint32_t place;                   // which
static cog_entity sun;
static cog_entity heads[PLACE_COUNT];    // of the lamp that can be switched, in the street and in the room
static bool is_lit[PLACE_COUNT] = {true, true, true};

static void load_models(void) {
    for (uint32_t i = 0; i < MODEL_COUNT; i++) models[i] = ecs_api->prefab_get(MODEL_FILES[i]);
    ecs_api->prefabs_load(models, MODEL_COUNT, true);
}

static bool has_loaded(void) {
    for (uint32_t i = 0; i < MODEL_COUNT; i++)
        if (ecs_api->prefab_get_state(models[i], true) != COG_RESOURCE_READY) return false;
    return true;
}

// Records copies of a model in a place, one at each of transforms, count of them, and their entities in roots, which
// may be NULL.
static void record_copies(cog_command_buffer buffer, uint32_t model, uint32_t in, const cog_transform *transforms,
                          uint32_t count, cog_entity *roots) {
    enum { MOST = 32 };
    cog_node nodes[MOST];
    for (uint32_t i = 0; i < count; i++) nodes[i] = (cog_node){.parent = places[in]};
    ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = models[model], .count = count,
        .components = (const cog_component[]){scene_api->node_component(), scene_api->transform_component()},
        .values = (const void *const[]){nodes, transforms}, .component_count = 2, .roots = roots});
}

// A light that casts a shadow: cast_shadows is all it takes. A spot light shines down the -Z of its entity, here the
// head of a lamp, which the file has turned down.
static cog_light make_lamp_light(float intensity, float range) {
    return (cog_light){.type = COG_LIGHT_SPOT, .color = {1, 0.84f, 0.6f}, .intensity = intensity, .range = range,
                       .inner_angle = 0.6f, .outer_angle = 1.08f, .cast_shadows = true};
}

static void record_places(cog_command_buffer buffer) {
    const cog_entity head = ecs_api->prefab_find(
        models[PLACES], ecs_api->prefab_find(models[PLACES], (cog_entity){0}, "Room"), "Head");
    for (uint32_t i = 0; i < PLACE_COUNT; i++)
        ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
            .prefab = models[PLACES], .count = 1,
            .from = ecs_api->prefab_find(models[PLACES], (cog_entity){0}, PLACE_NAMES[i]),
            .components = (const cog_component[]){scene_api->visibility_component()},
            .values = (const void *const[]){&(cog_visibility){.visible = i == place, .layers = WORLD_LAYER}},
            .component_count = 1, .roots = &places[i],
            .parts = &head, .part_count = i == ROOM, .part_ids = &heads[ROOM]});
    const cog_light light = make_lamp_light(22, 9);
    ecs_api->command_buffer_set_or_add(buffer, &heads[ROOM], 1, scene_api->light_component(), &light);

    const cog_transform statues[] = {make_transform((cog_vec3){-2.6f, 0, -5.5f}, 0.5f, 1),
                                     make_transform((cog_vec3){-1.2f, 0, -6.2f}, 0.2f, 0.9f),
                                     make_transform((cog_vec3){-0.9f, 0, -2.1f}, 0.5f, 0.75f)};
    for (uint32_t i = 0; i < PLACE_COUNT; i++) record_copies(buffer, STATUE, i, &statues[i], 1, nullptr);

    enum { TREE_COUNT = 30 };   // two rows along the yard's way, and one before the room's windows
    cog_transform trees[TREE_COUNT] = {make_transform((cog_vec3){4.6f, 0, -9.5f}, 0, 1),
                                       make_transform((cog_vec3){-9, 0, -14}, 2, 1.2f)};
    for (uint32_t i = 2; i < TREE_COUNT; i++)
        trees[i] = make_transform((cog_vec3){(i & 1 ? 1 : -1) * (9 + (float)(i * 7 % 12)), 0, -8 - 13.0f * (float)i},
                                  (float)i, 0.9f + 0.05f * (float)(i % 9));
    record_copies(buffer, TREE, YARD, trees, TREE_COUNT, nullptr);
    const cog_transform tree = make_transform((cog_vec3){-9, 0, 1.5f}, 0, 1);
    record_copies(buffer, TREE, ROOM, &tree, 1, nullptr);
}

// The lamps of the street, each a post with its light, to one side and the other in turn.
static void record_lamps(cog_command_buffer buffer) {
    enum { LAMP_COUNT = 16 };
    const cog_entity lamp = ecs_api->prefab_find(models[PLACES], (cog_entity){0}, "Lamp"),
                     head = ecs_api->prefab_find(models[PLACES], lamp, "Head");
    cog_transform transforms[LAMP_COUNT];
    cog_node nodes[LAMP_COUNT];
    cog_entity lamp_heads[LAMP_COUNT];
    cog_light lights[LAMP_COUNT];
    for (uint32_t i = 0; i < LAMP_COUNT; i++) {
        const bool is_right = i & 1;
        transforms[i] = make_transform((cog_vec3){is_right ? 5.8f : -5.8f, 0, -4 - 11.0f * (float)i},
                                       is_right ? PI : 0, 1);
        nodes[i] = (cog_node){.parent = places[STREET]};
        lights[i] = make_lamp_light(80, 14);
    }
    ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){
        .prefab = models[PLACES], .count = LAMP_COUNT, .from = lamp,
        .components = (const cog_component[]){scene_api->node_component(), scene_api->transform_component()},
        .values = (const void *const[]){nodes, transforms}, .component_count = 2,
        .parts = &head, .part_count = 1, .part_ids = lamp_heads});
    ecs_api->command_buffer_set_or_add(buffer, lamp_heads, LAMP_COUNT, scene_api->light_component(), lights);
    heads[STREET] = lamp_heads[0];
}

// ---- the figures, each of which walks round a ring, drawn out along Z where it has a length

typedef struct way { uint32_t in; cog_vec3 middle; float radius, length, start; } way;

static const way WAYS[] = {{YARD, {0.6f, 0, -5}, 1.9f, 0, 0},         {YARD, {-4.4f, 0, -2.6f}, 0.9f, 0, 2},
                           {YARD, {3, 0, -20}, 1.5f, 60, 0},          {STREET, {-3.2f, 0, -3}, 0.7f, 40, 1},
                           {STREET, {0.8f, 0, 1}, 0.9f, 60, 75},      {STREET, {3, 0, -6}, 0.8f, 50, 8},
                           {STREET, {-0.4f, 0, -40}, 1.4f, 90, 30},   {STREET, {2.8f, 0, -70}, 0.8f, 60, 90},
                           {ROOM, {-1.6f, 0, 0.8f}, 0.8f, 0, 0}};
enum { WALKER_COUNT = sizeof WAYS / sizeof *WAYS };

static cog_entity walkers[WALKER_COUNT];
static float walked;   // metres, by each

static cog_transform get_walker_transform(uint32_t which) {
    const way *along = &WAYS[which];
    const float half = along->length + PI * along->radius;   // one side and one turn
    float distance = fmodf(along->start + walked, 2 * half);
    const bool is_back = distance > half;
    if (is_back) distance -= half;
    const float angle = fmaxf(0, distance - along->length) / along->radius;
    const float side = is_back ? -1 : 1, across = along->radius * cosf(angle),
                ahead = fminf(distance, along->length) + along->radius * sinf(angle);
    const cog_vec3 from = {side * across, 0, (is_back ? -along->length : 0) - side * ahead};
    return make_transform(cog_vec3_add(along->middle, from), (is_back ? 0 : PI) + angle, 1);
}

static void record_walkers(cog_command_buffer buffer) {
    for (uint32_t i = 0; i < WALKER_COUNT; i++) {
        const cog_transform transform = get_walker_transform(i);
        record_copies(buffer, WALKER, WAYS[i].in, &transform, 1, &walkers[i]);
    }
}

static void start_walkers(void) {
    const cog_motion walk = mesh_anim_api->motion_get("walker.glb#motion/Walk");
    for (uint32_t i = 0; i < WALKER_COUNT; i++)
        mesh_anim_api->motion_play(scene, walkers[i], nullptr, walk, COG_MOTION_LOOP, 0);
}

static void move_walkers(void) {
    walked += 1.1f / RATE;   // the speed at which their feet stand still, as art.py prints it
    for (uint32_t i = 0; i < WALKER_COUNT; i++)
        *(cog_transform *)ecs_api->entity_write(world, walkers[i], scene_api->transform_component()) =
            get_walker_transform(i);
}

// ---- the sun, and the place that is shown

static constexpr float LOWEST_SUN = 4, HIGHEST_SUN = 80;   // degrees over the horizon
static float sun_height = 35;

// Where the camera begins in each place, the way the sun comes from, and the light of the sky.
static const struct { cog_vec3 eye; float yaw, pitch, sun_yaw; cog_vec3 ambient; cog_color sky; } VIEWS[PLACE_COUNT] = {
    [YARD] = {{0.4f, 1.9f, 3.4f}, 0, -0.17f, -0.95f, {0.30f, 0.35f, 0.44f}, {142, 180, 220, 255}},
    [STREET] = {{0, 1.9f, 4}, 0, -0.06f, 0, {0.035f, 0.045f, 0.08f}, {8, 10, 20, 255}},
    [ROOM] = {{2.6f, 1.7f, 2.6f}, 0.55f, -0.16f, -PI / 2 - 0.25f, {0.18f, 0.20f, 0.23f}, {142, 180, 220, 255}}};

static cog_light make_sun_light(void) {
    return (cog_light){.type = COG_LIGHT_DIRECTIONAL, .color = {1, 0.94f, 0.84f}, .intensity = 3.6f,
                       .cast_shadows = true};
}

// A directional light shines down its -Z, so from where its +Z points.
static void turn_sun(void) {
    ((cog_transform *)ecs_api->entity_write(world, sun, scene_api->transform_component()))->rotation =
        cog_quat_from_euler(-sun_height * PI / 180, VIEWS[place].sun_yaw, 0);
}

// Shows the sun and the lamps that are on, each by its entity: what is hidden gives no light.
static void show_lights(void) {
    show_entity(sun, place == ROOM || (place == YARD && is_lit[YARD]));
    show_entity(heads[STREET], is_lit[STREET]);   // with its bulb, which is below it
    show_entity(heads[ROOM], is_lit[ROOM]);
}

static cog_vec3 eye;
static float yaw, pitch;   // radians

static void show_place(uint32_t which) {
    place = which;
    eye = VIEWS[place].eye, yaw = VIEWS[place].yaw, pitch = VIEWS[place].pitch;
    for (uint32_t i = 0; i < PLACE_COUNT; i++) show_entity(places[i], i == place);
    ((cog_camera *)ecs_api->entity_write(world, camera, scene_api->camera_component()))->clear_color = VIEWS[place].sky;
    scene_api->set_ambient_light(scene, VIEWS[place].ambient);
    turn_sun();
    show_lights();
}

// ---- the controls: buttons, a slider and a pad, in units of which the window is 600 high

enum { PLACE_BUTTON, LIGHT_BUTTON = PLACE_BUTTON + PLACE_COUNT, PHONE_BUTTON, HIDE_BUTTON, SETTING_BUTTON,
       BUTTON_COUNT = SETTING_BUTTON + SETTING_COUNT };
enum { SLIDER_WIDTH = 150, THUMB_WIDTH = 16, PAD_SIDE = 130 };

static cog_entity buttons[BUTTON_COUNT], slider, slider_column, thumb, pad, settings_panel;
static cog_gfx_text button_words[BUTTON_COUNT], slider_words, counts;
static cog_metric maps_drawn, maps_kept;       // the shadow maps of a frame
static _Atomic uint32_t drawn_sum, kept_sum;   // theirs, over the frames since they were last shown
static bool is_hidden;             // the settings, out of sight
static cog_vec2 pad_push;          // -1 to 1, to the right and forward; 0 while it is not held

static cog_ui_element make_button(bool is_on) {
    return (cog_ui_element){.color = is_on ? BUTTON_ON : BUTTON, .flags = COG_UI_AUTO_SIZE | COG_UI_TARGET,
                            .align_x = COG_UI_CENTER, .align_y = COG_UI_CENTER, .padding = {10, 11, 10, 11}};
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

static void write_element(cog_entity entity, cog_ui_element element) {
    *(cog_ui_element *)ecs_api->entity_write(world, entity, ui_api->element_component()) = element;
}

static void record_controls(cog_command_buffer buffer) {
    cog_entity controls_camera;
    const cog_transform transform = make_transform((cog_vec3){0}, 0, 1);
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->node_component(), scene_api->transform_component(),
                                scene_api->camera_component()},
        (const void *const[]){&(cog_node){}, &transform,
                              &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .height = 600,
                                            .layers = CONTROLS_LAYER, .order = 1, .keep_color = true}},
        3, &controls_camera);
    const cog_ui_element row = {.color = PANEL, .flags = COG_UI_AUTO_HEIGHT | COG_UI_WRAP | COG_UI_TARGET,
                                .layout = COG_UI_HORIZONTAL, .width_share = 1, .align_y = COG_UI_CENTER,
                                .padding = {8, 8, 8, 8}, .gap_x = 8, .gap_y = 8};
    cog_entity root = record_element(buffer, controls_camera, (cog_ui_element){
        .flags = COG_UI_FILL, .layout = COG_UI_VERTICAL, .align_y = COG_UI_SPACE_BETWEEN, .padding = {8, 8, 8, 8}});
    cog_entity top = record_element(buffer, root, row);
    cog_entity low = record_element(buffer, root, (cog_ui_element){
        .flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_VERTICAL, .width_share = 1, .gap_y = 8});
    pad = record_element(buffer, low, (cog_ui_element){
        .color = PANEL, .flags = COG_UI_TARGET | COG_UI_DRAGGABLE, .align_x = COG_UI_CENTER,
        .align_y = COG_UI_CENTER, .width = PAD_SIDE, .height = PAD_SIDE});
    record_label(buffer, pad, "Go");
    settings_panel = record_element(buffer, low, row);
    for (uint32_t i = 0; i < BUTTON_COUNT; i++) {
        buttons[i] = record_element(buffer, i < SETTING_BUTTON ? top : settings_panel, make_button(false));
        button_words[i] = record_label(buffer, buttons[i], "");
    }
    slider_column = record_element(buffer, top, (cog_ui_element){
        .flags = COG_UI_AUTO_HEIGHT, .layout = COG_UI_VERTICAL, .width = SLIDER_WIDTH, .gap_y = 2});
    slider_words = record_label(buffer, slider_column, "");
    slider = record_element(buffer, slider_column, (cog_ui_element){
        .color = TRACK, .flags = COG_UI_TARGET | COG_UI_DRAGGABLE, .width_share = 1, .height = 24});
    thumb = record_element(buffer, slider, make_thumb(0));
    counts = record_label(buffer, top, "Loading");
}

// Writes on every button what it stands at now, and has it orange where it is on, or a setting's value is not cog's.
static void show_controls(void) {
    static const char *const LIGHT_NAMES[PLACE_COUNT] = {"Sun", "First lamp", "Lamp"};
    static const char *const LEVEL_NAMES[] = {"as seen", "as seen, no fade", "simplest"};
    char words[64];
    for (uint32_t i = 0; i < BUTTON_COUNT; i++) {
        bool is_on = false;
        if (i < LIGHT_BUTTON) {
            is_on = i - PLACE_BUTTON == place;
            snprintf(words, sizeof words, "%s", PLACE_NAMES[i - PLACE_BUTTON]);
        } else if (i == LIGHT_BUTTON) {
            snprintf(words, sizeof words, "L  %s %s", LIGHT_NAMES[place], is_lit[place] ? "on" : "off");
        } else if (i == PHONE_BUTTON) {
            is_on = is_set_for_phone();
            snprintf(words, sizeof words, "P  Phone");
        } else if (i == HIDE_BUTTON) {
            snprintf(words, sizeof words, is_hidden ? "H  Show" : "H  Hide");
        } else {
            const uint32_t which = i - SETTING_BUTTON;
            const setting *of = &SETTINGS[which];
            is_on = choices[which] != 0;
            if (which == LEVEL)
                snprintf(words, sizeof words, "%u  %s: %s", which + 1, of->name, LEVEL_NAMES[choices[which]]);
            else
                snprintf(words, sizeof words, "%u  %s: %g%s", which + 1, of->name, (double)get_value(which), of->unit);
        }
        gfx_api->text_update(button_words[i], words, nullptr);
        write_element(buttons[i], make_button(is_on));
    }
    snprintf(words, sizeof words, "Q, E  Sun at %.0f", (double)sun_height);
    gfx_api->text_update(slider_words, words, nullptr);
    write_element(thumb, make_thumb((sun_height - LOWEST_SUN) / (HIGHEST_SUN - LOWEST_SUN)));
    show_entity(slider_column, place != STREET);   // where it is night
    show_entity(settings_panel, !is_hidden);
}

static void press_button(uint32_t which) {
    if (which < LIGHT_BUTTON) {
        show_place(which - PLACE_BUTTON);
    } else if (which == LIGHT_BUTTON) {
        is_lit[place] = !is_lit[place];
        show_lights();
    } else if (which == PHONE_BUTTON) {
        const bool is_phone = !is_set_for_phone();
        for (uint32_t i = 0; i < SETTING_COUNT; i++) choices[i] = is_phone ? SETTINGS[i].phone : 0;
        apply_settings();
    } else if (which == HIDE_BUTTON) {
        is_hidden = !is_hidden;
    } else {
        const uint32_t changed = which - SETTING_BUTTON;
        choices[changed] = (choices[changed] + 1) % SETTINGS[changed].count;
        apply_settings();
    }
    show_controls();
}

static void set_sun_height(float height) {
    sun_height = cog_clamp(height, LOWEST_SUN, HIGHEST_SUN);
    turn_sun();
    show_controls();
}

static void draw_slider(cog_vec2 position) {
    const cog_ui_box *box = ecs_api->entity_read(world, slider, ui_api->box_component());
    const float along = (position.x - box->rect.x - THUMB_WIDTH / 2.0f) / (box->rect.w - THUMB_WIDTH);
    set_sun_height(LOWEST_SUN + along * (HIGHEST_SUN - LOWEST_SUN));
}

static void push_pad(cog_vec2 position) {
    const cog_ui_box *box = ecs_api->entity_read(world, pad, ui_api->box_component());
    pad_push = (cog_vec2){cog_clamp((position.x - box->rect.x) / PAD_SIDE * 2 - 1, -1, 1),
                          cog_clamp(1 - (position.y - box->rect.y) / PAD_SIDE * 2, -1, 1)};
}

static void answer_pointer(void) {
    uint32_t count;
    const cog_ui_interaction *interactions = ui_api->get_interactions(ui, &count);
    for (uint32_t i = 0; i < count; i++) {
        const cog_ui_interaction *told = &interactions[i];
        const bool is_on_pad = cog_entity_equal(told->entity, pad);
        switch (told->kind) {
            case COG_UI_CLICK:
                for (uint32_t which = 0; which < BUTTON_COUNT; which++)
                    if (cog_entity_equal(told->entity, buttons[which])) press_button(which);
                break;
            case COG_UI_DOWN:
            case COG_UI_DRAG:
                if (cog_entity_equal(told->entity, slider)) draw_slider(told->position);
                if (is_on_pad) push_pad(told->position);
                break;
            case COG_UI_UP:
            case COG_UI_CANCEL:
                if (is_on_pad) pad_push = (cog_vec2){0};
                break;
            default: break;
        }
    }
}

static void answer_keys(void) {
    const auto is_pressed = platform_api->is_key_pressed;
    if (is_pressed(COG_KEY_TAB)) press_button(PLACE_BUTTON + (place + 1) % PLACE_COUNT);
    if (is_pressed(COG_KEY_L)) press_button(LIGHT_BUTTON);
    if (is_pressed(COG_KEY_P)) press_button(PHONE_BUTTON);
    if (is_pressed(COG_KEY_H)) press_button(HIDE_BUTTON);
    for (uint32_t i = 0; i < SETTING_COUNT; i++)
        if (is_pressed((cog_key)(COG_KEY_1 + i))) press_button(SETTING_BUTTON + i);
    const float turn = (float)platform_api->is_key_down(COG_KEY_E) - (float)platform_api->is_key_down(COG_KEY_Q);
    if (turn != 0) set_sun_height(sun_height + turn * 15 / RATE);
}

// Draws the scene, as cog does by itself, and adds up the shadow maps of the frame before. An update cannot: it does
// not come before every frame. On the main thread, where updates are not, so the sums are atomic.
static void render(void *, cog_gfx_texture target) {
    drawn_sum += (uint32_t)core_api->metric_read(maps_drawn);
    kept_sum += (uint32_t)core_api->metric_read(maps_kept);
    scene_api->render_forward(scene, target);
}

// Twice a second: the frames since the last time, and the shadow maps in the mean one. A map that shows nothing that
// moved is kept from the frame before, as all are in a frame that no update came before.
static void show_counts(void) {
    static uint64_t frame_before;
    static double time_before;
    const double time = core_api->get_time();
    if (time - time_before < 0.5) return;
    uint64_t frame;
    core_api->metrics_read(nullptr, 0, &frame);
    const double frames = fmax(1, (double)(frame - frame_before));
    char words[80];
    snprintf(words, sizeof words, "%.0f frames a second\nmaps: %.1f drawn, %.1f kept", frames / (time - time_before),
             atomic_exchange(&drawn_sum, 0) / frames, atomic_exchange(&kept_sum, 0) / frames);
    gfx_api->text_update(counts, words, nullptr);
    frame_before = frame;
    time_before = time;
}

// ---- the camera, which flies

// A drag that begins beside the controls looks around, to where it goes.
static void look_around(void) {
    static bool is_held;
    if (!platform_api->is_mouse_button_down(COG_MOUSE_LEFT)) is_held = false;
    else if (!is_held) is_held = platform_api->is_mouse_button_pressed(COG_MOUSE_LEFT) && !ui_api->is_pointer_taken(ui);
    else {
        const float turn = 2.0f / (float)platform_api->get_window_size().h;
        const cog_vec2 moved = platform_api->get_mouse_delta();
        yaw -= moved.x * turn;
        pitch = cog_clamp(pitch - moved.y * turn, -1.5f, 1.5f);
    }
}

static void move_camera(void) {
    static constexpr float SPEED = 4, TURN_SPEED = 1.2f;   // a second
    const auto is_down = platform_api->is_key_down;
    const float ahead = pad_push.y + (float)(is_down(COG_KEY_W) || is_down(COG_KEY_UP)) -
                        (float)(is_down(COG_KEY_S) || is_down(COG_KEY_DOWN));
    const float right = (float)(is_down(COG_KEY_D) || is_down(COG_KEY_RIGHT)) -
                        (float)(is_down(COG_KEY_A) || is_down(COG_KEY_LEFT));
    yaw -= pad_push.x * TURN_SPEED / RATE;
    const cog_vec3 way_to_go = cog_quat_rotate(cog_quat_from_euler(pitch, yaw, 0), (cog_vec3){right, 0, -ahead});
    eye = cog_vec3_add(eye, cog_vec3_scale(way_to_go, SPEED / RATE));
    eye.y = fmaxf(eye.y, 0.3f);
    *(cog_transform *)ecs_api->entity_write(world, camera, scene_api->transform_component()) =
        (cog_transform){eye, cog_quat_from_euler(pitch, yaw, 0), {1, 1, 1}};
}

// ---- the game

static void show_places(void) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    record_places(buffer);
    record_lamps(buffer);
    record_walkers(buffer);
    // A lamp's head may have no cog_visibility of its own in the file.
    const cog_visibility visible[PLACE_COUNT] = {{true, WORLD_LAYER}, {true, WORLD_LAYER}, {true, WORLD_LAYER}};
    ecs_api->command_buffer_set_or_add(buffer, heads + STREET, PLACE_COUNT - STREET, scene_api->visibility_component(),
                                       visible);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    start_walkers();
    show_place(YARD);
    show_controls();
    is_shown = true;
    core_api->log(COG_LOG_INFO, "the yard is shown");
}

static void record_view(cog_command_buffer buffer) {
    const cog_transform transform = make_transform((cog_vec3){0}, 0, 1);
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
        (const void *const[]){&transform, &(cog_camera){.fov_y = 0.95f, .near_plane = 0.1f, .far_plane = 2000,
                                                        .layers = WORLD_LAYER}},
        2, &camera);
    const cog_light light = make_sun_light();
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->transform_component(), scene_api->light_component(),
                                scene_api->visibility_component()},
        (const void *const[]){&transform, &light, &(cog_visibility){.visible = true, .layers = WORLD_LAYER}}, 3, &sun);
}

static void update(void *) {
    ui_api->input(ui);
    if (!is_shown && has_loaded()) show_places();
    if (is_shown) {
        answer_pointer();
        answer_keys();
        look_around();
        move_camera();
        move_walkers();
        show_counts();
    }
    ui_api->update(ui);
    scene_api->update(scene);
}

int main(void) {
    cog_plugin_register_builtins();
    cog_plugin_register_builtins_3d();   // shadows, the loader of glTF models and skeletal animation
    cog_decoder_register_png();          // the pictures in the models
    cog_core_metrics_register();         // for show_counts; before core_api is got
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    fs_api = cog_fs_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    ui_api = cog_ui_api_get();
    mesh_anim_api = cog_mesh_anim_api_get();
    maps_drawn = core_api->metric_get("cog.scene.shadow_maps", COG_METRIC_COUNT, false);
    maps_kept = core_api->metric_get("cog.scene.shadow_maps_kept", COG_METRIC_COUNT, false);

    platform_api->set_window_title("cog: shadows");
    platform_api->set_window_size((cog_size){1000, 600});
    platform_api->set_update_rate(RATE, 0);

    fs_api->mount_read_only(fs_api->create_pack("data.pack"), "", 10);   // the example's data/

    world = ecs_api->world_create();
    scene = scene_api->create(world);
    ui = ui_api->create(scene);

    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    record_view(buffer);
    record_controls(buffer);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);

    load_models();
    platform_api->on_update(update, nullptr);
    platform_api->on_render(render, nullptr);
    cog_run();
    return 0;
}

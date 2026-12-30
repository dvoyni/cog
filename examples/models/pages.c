#include "pages.h"

#if HAS_PAGES

#include <cog.h>
#include <dirent.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const cog_core_api *core_api;           // got by find_pages, as the others
static const cog_platform_api *platform_api;
static const cog_fs_api *fs_api;
static const cog_gfx_api *gfx_api;
static const cog_ecs_api *ecs_api;
static const cog_scene_api *scene_api;
static const cog_mesh_anim_api *mesh_anim_api;

static char *join_texts(const char *first, const char *second, const char *third) {
    size_t size = strlen(first) + strlen(second) + strlen(third) + 1;
    char *text = malloc(size);
    if (!text) abort();
    snprintf(text, size, "%s%s%s", first, second, third);
    return text;
}

// ---- the folder, which cog reads through functions of the example's own, since it is outside the example's

#define MOUNT "khronos/"   // what the ids of the folder's files begin with

static const char *folder;

// A file's bytes. One that cog reads is held until cog lets go of it.
typedef struct held_read {
    struct held_read *next;
    uint64_t request;
    size_t   size;
    uint8_t  bytes[];
} held_read;

static held_read *held_reads;
static cog_mutex reads_lock;   // cog may let go of a file on any thread

// Reads the file at path in the folder, to be freed. NULL where it is not there, or cannot be read.
static held_read *load_file(const char *path, bool *is_there) {
    char *full_path = join_texts(folder, "/", path);
    FILE *file = fopen(full_path, "rb");
    free(full_path);
    *is_there = file;
    if (!file) return nullptr;
    fseek(file, 0, SEEK_END);
    long end = ftell(file);
    rewind(file);
    size_t size = end < 0 ? 0 : (size_t)end;
    held_read *read = malloc(sizeof *read + size);
    if (!read) abort();
    read->size = size;
    bool is_whole = end >= 0 && fread(read->bytes, 1, size, file) == size;
    fclose(file);
    if (is_whole) return read;
    free(read);
    return nullptr;
}

static void read_file(void *, cog_fs_request request, const char *path) {
    bool is_there;
    held_read *read = load_file(path, &is_there);
    if (!read) {
        fs_api->complete_read(request, is_there ? COG_FS_ERROR : COG_FS_NOT_FOUND, (cog_bytes){0});
        return;
    }
    read->request = request.id;
    core_api->mutex_lock(&reads_lock);
    read->next = held_reads;
    held_reads = read;
    core_api->mutex_unlock(&reads_lock);
    fs_api->complete_read(request, COG_FS_OK, (cog_bytes){read->bytes, read->size});
}

static void release_file(void *, cog_fs_request request) {
    core_api->mutex_lock(&reads_lock);
    held_read **at = &held_reads;
    while (*at && (*at)->request != request.id) at = &(*at)->next;
    held_read *read = *at;
    if (read) *at = read->next;
    core_api->mutex_unlock(&reads_lock);
    free(read);
}

static void stat_file(void *, cog_fs_request request, const char *) {
    fs_api->complete_stat(request, COG_FS_NOT_FOUND, (cog_fs_entry){0});
}

static void list_files(void *, cog_fs_request request, const char *) {
    fs_api->complete_list(request, COG_FS_NOT_FOUND, nullptr, 0);
}

// ---- its models

static char **model_ids;   // "khronos/Duck/glTF/Duck.gltf"
static uint32_t model_count;

static void add_model(const char *path) {
    const char *extension = strrchr(path, '.');
    if (!extension || (strcmp(extension, ".gltf") != 0 && strcmp(extension, ".glb") != 0)) return;
    model_ids = realloc(model_ids, (model_count + 1) * sizeof *model_ids);
    if (!model_ids) abort();
    model_ids[model_count++] = join_texts(MOUNT, path, "");
}

// Adds the models that many folders below path, "" for the folder itself and else ending in '/'.
static void add_models(const char *path, int depth) {
    char *full_path = join_texts(folder, "/", path);
    DIR *entries = opendir(full_path);
    free(full_path);
    if (!entries) return;   // a file, or nothing is fetched
    for (struct dirent *entry; (entry = readdir(entries));) {
        if (entry->d_name[0] == '.') continue;
        char *inner = join_texts(path, entry->d_name, depth ? "/" : "");
        if (depth) add_models(inner, depth - 1);
        else add_model(inner);
        free(inner);
    }
    closedir(entries);
}

static int compare_ids(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

// The id of the screenshot in the model's own folder, to be freed; NULL for none.
static char *find_screenshot(const char *model_id) {
    const char *model = model_id + strlen(MOUNT);
    char *model_folder = join_texts(model, "", "");
    model_folder[strcspn(model_folder, "/")] = 0;
    char *path = join_texts(model_folder, "/screenshot/", "");
    char *full_path = join_texts(folder, "/", path);
    char *found = nullptr;
    DIR *entries = opendir(full_path);
    for (struct dirent *entry; entries && !found && (entry = readdir(entries));)
        if (entry->d_name[0] != '.') found = join_texts(MOUNT, path, entry->d_name);
    if (entries) closedir(entries);
    free(full_path);
    free(path);
    free(model_folder);
    return found;
}

// ---- a model's clips, read from its file, since no api lists them: a game knows the names of its own

static char **motion_ids;   // of the page's model, "khronos/Fox/glTF-Binary/Fox.glb#motion/Walk", in the file's order
static uint32_t clip_count;

// The clip's motion goes by its name, or by its number where it has none, "", or one that a clip before it has.
static void add_clip(const char *model_id, const char *name) {
    char *motion_id = join_texts(model_id, "#motion/", name);
    bool is_named = *name;
    for (uint32_t i = 0; i < clip_count; i++) is_named = is_named && strcmp(motion_ids[i], motion_id) != 0;
    if (!is_named) {
        char number[sizeof "4294967295"];
        snprintf(number, sizeof number, "%u", clip_count);
        free(motion_id);
        motion_id = join_texts(model_id, "#motion/", number);
    }
    motion_ids = realloc(motion_ids, (clip_count + 1) * sizeof *motion_ids);
    if (!motion_ids) abort();
    motion_ids[clip_count++] = motion_id;
}

// The JSON of a model's file: a .gltf is all JSON, and a .glb has it after 20 bytes, its size in those from the 12th.
static cog_bytes get_json(const held_read *file) {
    if (file->size < 20 || memcmp(file->bytes, "glTF", 4) != 0) return (cog_bytes){file->bytes, file->size};
    uint32_t size = 0;
    for (uint32_t i = 0; i < 4; i++) size |= (uint32_t)file->bytes[12 + i] << 8 * i;
    return (cog_bytes){file->bytes + 20, size < file->size - 20 ? size : file->size - 20};
}

static void read_clip(cog_json *json, const char *model_id) {
    char *name = "";
    cog_json_string field;
    cog_json_begin_object(json);
    while (cog_json_take_field(json, &field)) {
        if (!cog_json_is_equal(field, "name")) {
            cog_json_skip(json);
            continue;
        }
        cog_json_string value = cog_json_read_string(json);
        name = COG_ARENA_ALLOC_ARRAY(core_api->get_thread_arena(), char, value.size + 1);
        cog_json_copy_string(json, value, name, value.size + 1);
    }
    add_clip(model_id, name);
}

// What is wrong with a file is left to cog to say, which loads it too.
static void find_clips(const char *model_id) {
    bool is_there;
    held_read *file = load_file(model_id + strlen(MOUNT), &is_there);
    if (!file) return;
    cog_json json = cog_json_open(get_json(file));
    cog_json_string field;
    cog_json_begin_object(&json);
    while (cog_json_take_field(&json, &field)) {
        if (!cog_json_is_equal(field, "animations")) {
            cog_json_skip(&json);
            continue;
        }
        cog_json_begin_array(&json);
        while (cog_json_take_item(&json)) read_clip(&json, model_id);
    }
    free(file);
}

static void forget_clips(void) {
    for (uint32_t i = 0; i < clip_count; i++) free(motion_ids[i]);
    free(motion_ids);
    motion_ids = nullptr;
    clip_count = 0;
}

// ---- what is around the model: words, and the screenshot in the window's right half, which stay from page to page

static constexpr cog_color WHITE = {255, 255, 255, 255}, BACKGROUND = {90, 96, 104, 255};
static constexpr float MARGIN = 0.1f;   // of the window's height, above and below the two halves, for the words

enum { FRAME_HEIGHT = 600 };   // what the frame's camera shows down the window, the origin at its centre

static cog_world frame_world;
static cog_scene frame_scene;
static cog_gfx_text title, clip_words, model_words, screenshot_words;
static cog_entity model_words_entity, screenshot_words_entity, screenshot_entity;
static cog_material screenshot_material;
static char *screenshot_id;          // NULL for none
static cog_gfx_texture screenshot;   // {0} where cog cannot show it

static cog_transform make_transform(cog_vec3 position) {
    return (cog_transform){position, cog_quat_identity(), {1, 1, 1}};
}

static cog_gfx_text record_words(cog_command_buffer buffer, const char *string, float y, cog_entity *entity) {
    cog_gfx_text text = gfx_api->text_create(
        core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"), string,
        &(cog_gfx_text_style){.size = 18, .align = COG_GFX_TEXT_ALIGN_CENTER});
    cog_transform transform = make_transform((cog_vec3){0, y, 0});
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->transform_component(), scene_api->text_component()},
        (const void *const[]){&transform, &(cog_text){.text = text, .color = WHITE}}, 2, entity);
    return text;
}

static void make_frame(void) {
    frame_world = ecs_api->world_create();
    frame_scene = scene_api->create(frame_world);
    screenshot_material = scene_api->material_create(core_api->new_resource_id(), &(cog_material_desc){
        .shader = gfx_api->shader_get("cog:shaders/unlit"), .blend = COG_GFX_BLEND_ALPHA});

    cog_command_buffer buffer = ecs_api->world_get_command_buffer(frame_world);
    cog_transform transform = make_transform((cog_vec3){0});
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
        (const void *const[]){&transform, &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .height = FRAME_HEIGHT,
                                                        .clear_color = BACKGROUND}},
        2, nullptr);
    title = record_words(buffer, "", 270, nullptr);
    record_words(buffer, "Left, Right: another model", -280, nullptr);
    clip_words = record_words(buffer, "", -255, nullptr);
    model_words = record_words(buffer, "", 0, &model_words_entity);
    screenshot_words = record_words(buffer, "", 0, &screenshot_words_entity);
    transform.scale = (cog_vec3){0};
    cog_mesh quad = scene_api->mesh_get("cog:meshes/quad");
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->transform_component(), scene_api->mesh_component(),
                                scene_api->material_component()},
        (const void *const[]){&transform, &quad, &screenshot_material}, 3, &screenshot_entity);
    ecs_api->world_submit(frame_world, buffer);
    ecs_api->world_drain_buffers(frame_world);
}

static void show_screenshot(const char *model_id) {
    screenshot_id = find_screenshot(model_id);
    // A .gif, which no decoder of cog's reads, would load as plain data, no texture.
    bool is_shown = screenshot_id && !strstr(screenshot_id, ".gif");
    screenshot = is_shown ? gfx_api->texture_get(screenshot_id) : (cog_gfx_texture){0};
    if (screenshot.id)
        scene_api->material_set_binding(screenshot_material, "base_color_texture",
                                        (cog_gfx_bind){.texture = screenshot});
}

static void hide_screenshot(void) {
    scene_api->material_set_binding(screenshot_material, "base_color_texture",
                                    (cog_gfx_bind){.texture = gfx_api->texture_get("cog:textures/white")});
    if (screenshot.id) core_api->resources_unload((const char *const *)&screenshot_id, 1);
    free(screenshot_id);
    screenshot_id = nullptr;
}

// Puts each half's things in its middle, the screenshot as large as fits, whatever size the window has.
static void update_frame(cog_resource_state model_state) {
    cog_resource_state state = screenshot.id ? gfx_api->texture_get_state(screenshot) : COG_RESOURCE_FAILED;
    gfx_api->text_update(model_words, model_state == COG_RESOURCE_PENDING ? "Loading" :
                         model_state == COG_RESOURCE_FAILED ? "It did not load: the log says why" : "", nullptr);
    gfx_api->text_update(screenshot_words, state == COG_RESOURCE_PENDING ? "Loading" :
                         state == COG_RESOURCE_FAILED ? "cog cannot show the screenshot,\na .gif or an animated .webp" :
                         "", nullptr);

    cog_size window = platform_api->get_window_size();
    float width = window.h ? (float)FRAME_HEIGHT * (float)window.w / (float)window.h : FRAME_HEIGHT;
    cog_component transform_component = scene_api->transform_component();
    cog_transform *transform = ecs_api->entity_write(frame_world, model_words_entity, transform_component);
    transform->position.x = -width / 4;
    transform = ecs_api->entity_write(frame_world, screenshot_words_entity, transform_component);
    transform->position.x = width / 4;
    transform = ecs_api->entity_write(frame_world, screenshot_entity, transform_component);
    transform->position.x = width / 4;
    transform->scale = (cog_vec3){0};
    if (state == COG_RESOURCE_READY) {
        cog_size size = gfx_api->texture_get_size(screenshot);
        float scale = fminf(width / 2 / (float)size.w, FRAME_HEIGHT * (1 - 2 * MARGIN) / (float)size.h);
        transform->scale = (cog_vec3){(float)size.w * scale, (float)size.h * scale, 1};
    }
}

// ---- the model, in the left half, in a world of its own, which goes with its page

static constexpr float FIELD_OF_VIEW = 0.5f;

static uint32_t page;   // 0 is the level's, 1 the first model's
static cog_world world;
static cog_scene scene;
static cog_query bounds_query, character_query;
static cog_prefab model;
static cog_entity camera;
static bool has_copy;   // false until the model has loaded, and with it the camera
static cog_box shown_box;   // around all that has been shown on the page
static uint32_t clip;   // the one that plays, of clip_count

// Every model has the same light, a sun from the camera's side and some from all around, and what its file has.
static void open_model(const char *id) {
    world = ecs_api->world_create();
    scene = scene_api->create(world);
    scene_api->set_ambient_light(scene, (cog_vec3){0.45f, 0.45f, 0.45f});
    bounds_query = ecs_api->query_create(
        world, (const cog_term[]){{scene_api->bounds_component(), COG_TERM_READONLY},
                                  {scene_api->world_transform_component(), COG_TERM_READONLY}}, 2);
    character_query = ecs_api->query_create(
        world, (const cog_term[]){{mesh_anim_api->skeleton_component(), COG_TERM_READONLY}}, 1);
    shown_box = (cog_box){{FLT_MAX, FLT_MAX, FLT_MAX}, {-FLT_MAX, -FLT_MAX, -FLT_MAX}};
    cog_transform transform = make_transform((cog_vec3){0});
    transform.rotation = cog_quat_from_euler(cog_deg_to_rad(-40), cog_deg_to_rad(-20), 0);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->transform_component(), scene_api->light_component()},
        (const void *const[]){&transform, &(cog_light){.type = COG_LIGHT_DIRECTIONAL, .intensity = 2}}, 2, nullptr);
    ecs_api->world_submit(world, buffer);
    has_copy = false;
    model = ecs_api->prefab_get(id);   // which loads it, until close_model
}

static void close_model(void) {
    scene_api->destroy(scene);
    ecs_api->world_destroy(world);
    core_api->resources_unload((const char *const *)&model_ids[page - 1], 1);
}

// All in the model that a clip can move, by joints or by morph targets, in the thread's arena, since a play moves what
// the query's chunks hold.
static cog_entity *find_characters(uint32_t *count) {
    uint32_t chunk_count;
    cog_chunk *chunks = ecs_api->query_chunks(character_query, &chunk_count);
    *count = 0;
    for (uint32_t i = 0; i < chunk_count; i++) *count += chunks[i].count;
    cog_entity *characters = COG_ARENA_ALLOC_ARRAY(core_api->get_thread_arena(), cog_entity, *count);
    uint32_t found_count = 0;
    for (uint32_t i = 0; i < chunk_count; i++)
        for (uint32_t row = 0; row < chunks[i].count; row++)
            characters[found_count++] = cog_chunk_ids(&chunks[i])[row];
    return characters;
}

// Plays the clip at index from its start, over and over, and names it. A file seldom has more than one character, and
// one that the clip is not for stands still.
static void play_clip(uint32_t index) {
    clip = index;
    uint32_t character_count;
    cog_entity *characters = find_characters(&character_count);
    char words[256];
    snprintf(words, sizeof words, "Clip %u of %u: %s%s   Space: the next", clip + 1, clip_count, strchr(motion_ids[clip], '#'),
             character_count ? "" : ", which moves nothing here");
    gfx_api->text_update(clip_words, words, nullptr);
    core_api->log(COG_LOG_INFO, "%s", words);
    if (!character_count) return;   // the file has no motion to ask for
    cog_motion motion = mesh_anim_api->motion_get(motion_ids[clip]);
    for (uint32_t i = 0; i < character_count; i++)
        mesh_anim_api->motion_play(scene, characters[i], nullptr, motion, COG_MOTION_LOOP, 0);
}

static void add_model_copy(void) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_instantiate_prefab(buffer, &(cog_prefab_copies){.prefab = model, .count = 1});
    cog_transform transform = make_transform((cog_vec3){0});
    transform.rotation = cog_quat_from_euler(cog_deg_to_rad(-15), cog_deg_to_rad(25), 0);
    ecs_api->command_buffer_create_entities(
        buffer, 1, (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
        (const void *const[]){&transform, &(cog_camera){.fov_y = FIELD_OF_VIEW, .near_plane = 1, .far_plane = 2,
                                                        .viewport = {0, MARGIN, 0.5f, 1 - 2 * MARGIN},
                                                        .clear_color = BACKGROUND}},
        2, &camera);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);   // so that the query finds what plays
    has_copy = true;
    if (clip_count) play_clip(0);
}

// Widens shown_box by all that is shown now, so that the camera does not follow what a clip moves to and fro. False
// while no mesh has arrived.
static bool widen_box(void) {
    cog_box *box = &shown_box;
    uint32_t count;
    cog_chunk *chunks = ecs_api->query_chunks(bounds_query, &count);
    for (uint32_t i = 0; i < count; i++) {
        const cog_bounds *bounds = cog_chunk_column(&chunks[i], 0);
        const cog_world_transform *transforms = cog_chunk_column(&chunks[i], 1);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            if (!transforms[row].shown) continue;
            const cog_box *part = &bounds[row].box;
            box->min.x = fminf(box->min.x, part->min.x);
            box->min.y = fminf(box->min.y, part->min.y);
            box->min.z = fminf(box->min.z, part->min.z);
            box->max.x = fmaxf(box->max.x, part->max.x);
            box->max.y = fmaxf(box->max.y, part->max.y);
            box->max.z = fmaxf(box->max.z, part->max.z);
        }
    }
    return box->min.x <= box->max.x;
}

// Moves the camera, which keeps its direction, back from the box's centre until every corner is in its view.
static void frame_model(const cog_box *box) {
    cog_transform *transform = ecs_api->entity_write(world, camera, scene_api->transform_component());
    cog_camera *view = ecs_api->entity_write(world, camera, scene_api->camera_component());
    cog_vec3 right = cog_quat_rotate(transform->rotation, (cog_vec3){1, 0, 0});
    cog_vec3 up = cog_quat_rotate(transform->rotation, (cog_vec3){0, 1, 0});
    cog_vec3 back = cog_quat_rotate(transform->rotation, (cog_vec3){0, 0, 1});
    cog_size window = platform_api->get_window_size();
    float slope_y = tanf(FIELD_OF_VIEW / 2);
    float slope_x = slope_y * (float)window.w * view->viewport.w /
                    fmaxf((float)window.h * view->viewport.h, 1);

    cog_vec3 center = cog_vec3_scale(cog_vec3_add(box->min, box->max), 0.5f);
    float distance = 0, nearest = 0;   // the camera's, and the nearest corner's, from the centre
    for (uint32_t i = 0; i < 8; i++) {
        cog_vec3 corner = cog_vec3_sub((cog_vec3){i & 1 ? box->max.x : box->min.x, i & 2 ? box->max.y : box->min.y,
                                                  i & 4 ? box->max.z : box->min.z}, center);
        float depth = cog_vec3_dot(corner, back);
        nearest = fmaxf(nearest, depth);
        distance = fmaxf(distance, depth + fmaxf(fabsf(cog_vec3_dot(corner, right)) / slope_x,
                                                 fabsf(cog_vec3_dot(corner, up)) / slope_y));
    }
    distance = distance > 0 ? distance * 1.05f : 1;
    transform->position = cog_vec3_add(center, cog_vec3_scale(back, distance));
    // The farthest corner is as far behind the centre as the nearest is before it.
    view->near_plane = fmaxf((distance - nearest) / 2, distance / 1000);
    view->far_plane = (distance + nearest) * 1.1f;
}

// ---- the pages

static cog_scene level_scene;

// In place of cog's own drawing, which would draw every scene over the last.
static void draw_page(void *, cog_gfx_texture target) {
    if (!page) {
        scene_api->render_forward(level_scene, target);
        return;
    }
    scene_api->render_forward(frame_scene, target);
    scene_api->render_forward(scene, target);
}

static void turn_page(uint32_t next_page) {
    if (page) {
        close_model();
        hide_screenshot();
        forget_clips();
        gfx_api->text_update(clip_words, "", nullptr);
    }
    page = next_page;
    if (!page) return;
    const char *id = model_ids[page - 1];
    char words[256];
    snprintf(words, sizeof words, "%s   %u of %u", id + strlen(MOUNT), page, model_count);
    gfx_api->text_update(title, words, nullptr);
    core_api->log(COG_LOG_INFO, "page: %s", words);
    show_screenshot(id);
    find_clips(id);
    open_model(id);
}

uint32_t find_pages(const char *models_folder, cog_scene scene_of_level) {
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    fs_api = cog_fs_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    mesh_anim_api = cog_mesh_anim_api_get();

    level_scene = scene_of_level;
    folder = models_folder;
    add_models("", 2);
    if (!model_count) return 0;
    qsort(model_ids, model_count, sizeof *model_ids, compare_ids);
    static const cog_fs_reader reader = {read_file, stat_file, list_files, release_file, nullptr};
    fs_api->mount_read_only(fs_api->create(&reader, nullptr), MOUNT, 0);
    return model_count;
}

bool update_pages(void) {
    if (!model_count) return false;
    bool is_right = platform_api->is_key_pressed(COG_KEY_RIGHT);
    if (is_right != platform_api->is_key_pressed(COG_KEY_LEFT)) {
        if (!frame_world.id) {
            make_frame();
            platform_api->on_render(draw_page, nullptr);
        }
        turn_page((page + (is_right ? 1 : model_count)) % (model_count + 1));
    }
    if (!page) return false;

    cog_resource_state state = ecs_api->prefab_get_state(model, false);
    if (!has_copy && state == COG_RESOURCE_READY) add_model_copy();
    else if (has_copy && clip_count && platform_api->is_key_pressed(COG_KEY_SPACE)) play_clip((clip + 1) % clip_count);
    ecs_api->world_drain_buffers(world);
    scene_api->update(scene);
    if (has_copy && widen_box()) {   // on every update, since its meshes arrive one after another
        frame_model(&shown_box);
        scene_api->update(scene);
    }
    update_frame(state);
    scene_api->update(frame_scene);
    return true;
}

#endif

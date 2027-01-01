// The spot lights that cast (architecture.md, Scene, Shadows). Once a frame, as the first camera asks, those largest on
// the screen are picked, by every camera that asked in the frame before and by that one. Each holds its place until
// another is that much larger and its shadow has faded out, and has a layer of an array, its own for as long, so that
// what is in it may be kept, drawn by the first camera of a frame that sees it and a thing that it lights, and read by
// every one that does.

#include "gfx/api.h"
#include "scene/builtin/scene.h"
#include "scene/builtin/shadows.h"
#include "cog.h"
#include "core/api.h"
#include "platform/api.h"

constexpr uint32_t spot_map_count = shadow_map_count - first_spot_map;
static_assert(spot_map_count == 64, "the most that most_spots may be");

static const char call[] = "scene_draw_shadows";

// A light that may cast, from the frame that picks it until another has its place and its shadow has faded out.
typedef struct spot_holder {
    cog_scene scene;
    cog_entity entity;
    float strength;          // of its shadow, 0 to 1
    bool is_leaving;         // another is to have its place
    float size;              // pixels, in the view of the camera that shows it largest, 0 where none sees it
    cog_scene_detail detail; // of that view
    uint32_t layer;          // its map's, counted from 1, 0 until something casts in it
} spot_holder;

// A light that may be picked.
typedef struct spot_contender {
    spot_holder light; // as it is from then on
    float weight;      // its size, and as many times that as keeps its place, if it holds one
    uint32_t place;    // among the holders, UINT32_MAX for none
} spot_contender;

// A camera that asked, drawn into a target of size.
typedef struct asking_camera {
    cog_scene scene;
    cog_entity entity;
    cog_size size;
    cog_scene_detail detail; // as the pass of its picture gives it
} asking_camera;

// What the frame's first camera picked, and what the next frame's picks by.
static struct {
    spot_holder holders[spot_map_count];
    uint32_t holder_count;
    asking_camera *cameras; // the frame's so far
    uint32_t camera_count, camera_capacity;
    double time;  // platform_api->loop_time as it picked
    bool is_full; // as many as may cast are seen, so that others may wait for a place
} picked;

// The maps that the frame has laid out, each at its layer, with the pass that draws it, the content number of what it
// shows, and whether maps holds that already.
static struct {
    struct { cog_scene scene; cog_scene_pass pass; uint64_t number; bool is_kept; } layers[spot_map_count];
    uint64_t laid_out; // a bit for each layer, the first the lowest
    uint64_t frame;
    cog_gfx_texture maps; // that they are in
} mapped;

// Whether light may cast for a camera of layers. One with no width lights nothing.
static bool is_casting(const scene_light *light, uint32_t layers) {
    return light->kind == COG_LIGHT_SPOT && light->cast_shadows && (light->layers & layers) && light->outer_cos < 1;
}

// The layers that camera shows.
static uint32_t get_layers(const cog_camera *camera) {
    return camera->layers ? camera->layers : 1;
}

// The holder that entity's light is, NULL for none.
static spot_holder *find_holder(cog_entity entity) {
    for (uint32_t i = 0; i < picked.holder_count; i++)
        if (cog_entity_equal(picked.holders[i].entity, entity)) return &picked.holders[i];
    return nullptr;
}

static bool is_larger(const spot_contender *a, const spot_contender *b) {
    return a->weight > b->weight || (a->weight == b->weight && a->place < b->place);
}

// Puts added among the contenders, the largest first and no more than most of them, in the place of what they have of the
// same light, where that is smaller.
static void add_contender(spot_contender *contenders, uint32_t *count, uint32_t most, const spot_contender *added) {
    if (!most) return;
    uint32_t place = 0;
    while (place < *count && !cog_entity_equal(contenders[place].light.entity, added->light.entity)) place++;
    if (place == *count && *count < most) {
        ++*count;
    } else {
        if (place == most) place--;
        if (!is_larger(added, &contenders[place])) return;
    }
    for (; place && is_larger(added, &contenders[place - 1]); place--) contenders[place] = contenders[place - 1];
    contenders[place] = *added;
}

// Adds the lights that asking sees, of those that its picture's shaders are told of: none where it is gone.
static void add_seen_lights(const asking_camera *asking, const cog_shadow_settings *settings,
                            spot_contender *contenders, uint32_t *count) {
    const cog_world world = scene_get_world(asking->scene, call);
    const cog_camera *camera = ecs_api->entity_read(world, asking->entity, scene_components.camera);
    cog_mat4 view, projection;
    cog_vec3 position;
    if (!camera || !scene_camera_get_view(world, asking->entity, camera, scene_camera_viewport(camera, asking->size),
                                          &view, &projection, &position))
        return;
    const cog_mat4 view_projection = cog_mat4_mul(projection, view);
    const scene_frustum frustum = scene_frustum_of(view_projection);
    const cog_scene_detail detail = scene_get_picture_detail(
        asking->scene, &(cog_scene_pass){.camera = asking->entity, .detail = asking->detail}, asking->size);
    const scene_lights *lights = scene_get_lights(asking->scene, call);
    cog_arena *arena = core_api->get_thread_arena();
    const size_t start = core_api->arena_mark(arena);
    uint32_t *indices = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, lights->count);
    const uint32_t seen_count = scene_lights_cull(lights, view_projection, indices);
    for (uint32_t i = 0; i < seen_count && i < told_light_count; i++) {
        const scene_light *light = &lights->lights[indices[i]];
        if (!is_casting(light, get_layers(camera))) continue;
        const scene_cone_sphere sphere = scene_fit_cone_sphere(light);
        if (!scene_frustum_reaches_sphere(&frustum, sphere.middle, sphere.radius)) continue;
        const cog_vec3 away = cog_vec3_sub(position, sphere.middle);
        const float distance = cog_vec3_length(away);
        const cog_vec3 nearest = distance > sphere.radius
            ? cog_vec3_add(sphere.middle, cog_vec3_scale(away, sphere.radius / distance)) : position;
        const float size = 2 * sphere.radius * cog_scene_detail_get_pixels(&detail, nearest);
        // Where there was a place to spare, no light in view was without one, so this one is new, and its shadow whole.
        spot_contender added = {.light = {.scene = asking->scene, .entity = lights->entities[indices[i]],
                                          .strength = picked.is_full && settings->spot_fade_time > 0 ? 0 : 1,
                                          .size = size, .detail = detail},
                                .weight = size, .place = UINT32_MAX};
        spot_holder *holder = find_holder(added.light.entity);
        if (holder) {
            added.place = (uint32_t)(holder - picked.holders);
            if (!holder->is_leaving) added.weight *= settings->spot_takeover;
        }
        if (holder && size > holder->size) {
            holder->size = size;
            holder->detail = detail;
        }
        add_contender(contenders, count, settings->most_spots, &added);
    }
    core_api->arena_reset_to(arena, start);
}

// Picks the frame's lights, as camera is the first to ask, and has their shadows fade.
static void pick_lights(const asking_camera *camera, const cog_shadow_settings *settings) {
    cog_arena *arena = core_api->get_thread_arena();
    const size_t start = core_api->arena_mark(arena);
    spot_contender *contenders = COG_ARENA_ALLOC_ARRAY(arena, spot_contender, spot_map_count);
    uint32_t count = 0;
    // One that nobody sees keeps its place while there is room, so that its shadow is whole as it is seen again.
    for (uint32_t i = 0; i < picked.holder_count; i++) {
        picked.holders[i].size = 0;
        add_contender(contenders, &count, settings->most_spots, &(spot_contender){picked.holders[i], 0, i});
    }
    for (uint32_t i = 0; i < picked.camera_count; i++)
        if (!cog_entity_equal(picked.cameras[i].entity, camera->entity))
            add_seen_lights(&picked.cameras[i], settings, contenders, &count);
    add_seen_lights(camera, settings, contenders, &count);
    picked.camera_count = 0;

    const double now = platform_api->loop_time();
    const float step = settings->spot_fade_time > 0 ? (float)(now - picked.time) / settings->spot_fade_time : 1;
    picked.time = now;
    bool is_kept[spot_map_count] = {};
    for (uint32_t i = 0; i < count; i++)
        if (contenders[i].place != UINT32_MAX) is_kept[contenders[i].place] = true;
    uint32_t left = 0;
    for (uint32_t i = 0; i < picked.holder_count; i++) {
        spot_holder holder = picked.holders[i];
        holder.is_leaving = !is_kept[i];
        holder.strength = cog_clamp(holder.strength + (is_kept[i] ? step : -step), 0, 1);
        if (is_kept[i] || (holder.size && holder.strength)) picked.holders[left++] = holder;
    }
    // The others wait until a shadow has faded out.
    for (uint32_t i = 0; i < count && left < settings->most_spots; i++)
        if (contenders[i].place == UINT32_MAX) picked.holders[left++] = contenders[i].light;
    picked.holder_count = left;
    uint32_t seen_count = 0;
    for (uint32_t i = 0; i < left; i++) seen_count += picked.holders[i].size > 0;
    picked.is_full = seen_count >= settings->most_spots;
    core_api->arena_reset_to(arena, start);
}

static void remember_camera(const asking_camera *camera) {
    if (picked.camera_count == picked.camera_capacity) {
        picked.camera_capacity = picked.camera_capacity ? picked.camera_capacity * 2 : 4;
        picked.cameras = core_api->realloc(picked.cameras, picked.camera_capacity * sizeof *picked.cameras);
    }
    picked.cameras[picked.camera_count++] = *camera;
}

// The lowest layer that no light has: there is one, since there are as many as lights may have places.
static uint32_t find_free_layer(void) {
    uint64_t free = UINT64_MAX;
    for (uint32_t i = 0; i < picked.holder_count; i++)
        if (picked.holders[i].layer) free &= ~(1ull << (picked.holders[i].layer - 1));
    return (uint32_t)__builtin_ctzll(free);
}

// Lays out what casts in light, which holder is, things at detail, at holder's layer, one of its own from then on,
// which draw_maps draws: false where nothing casts.
static bool add_light(spot_holder *holder, const scene_light *light, cog_scene_detail detail,
                      const cog_shadow_settings *settings, gpu_shadows *values) {
    const float border = scene_find_map_border(settings->spot_edge, settings->normal_bias);
    const uint32_t layer = holder->layer ? holder->layer - 1 : find_free_layer();
    const scene_spot_view fitted =
        scene_fit_spot_view(light, settings->spot_near, settings->spot_widest_angle, settings->spot_size, border);
    cog_scene_pass pass = {
        .name = "depth",
        .view = fitted.view,
        .projection = fitted.projection,
        .layers = light->layers,
        .targets.depth = {.texture = mapped.maps, .layer = layer, .clear = {1}},
        .detail = detail,
        .level_choice = settings->level_choice,
        .shows_both_faces = true,
        .depth_bias = settings->constant_bias,
        .depth_bias_slope = settings->slope_bias,
    };
    uint64_t number;
    const scene_map_content content =
        scene_lay_out_map(holder->scene, &pass, nullptr, settings, first_spot_map + layer, &number);
    if (content == SCENE_MAP_EMPTY) return false;
    values->maps[first_spot_map + layer] = scene_make_gpu_shadow_map(&pass.view, &pass.projection, fitted.texel);
    holder->layer = layer + 1;
    mapped.laid_out |= 1ull << layer;
    mapped.layers[layer].scene = holder->scene;
    mapped.layers[layer].pass = pass;
    mapped.layers[layer].number = number;
    mapped.layers[layer].is_kept = content == SCENE_MAP_KEPT;
    return true;
}

// Draws the maps laid out, but for those of drawn, drawn or kept for an earlier camera, or all of them, those to be kept
// too, where the array had to be made anew, for picture, the pass of the camera that is next: what an earlier one's
// bindings point at may be gone.
static void draw_maps(const cog_shadow_settings *settings, const cog_scene_pass *picture, uint64_t drawn) {
    const uint64_t laid_out = mapped.laid_out;
    const cog_gfx_texture maps =
        scene_get_maps(SCENE_SPOT_MAPS, settings, spot_map_count - (uint32_t)__builtin_clzll(laid_out),
                       (uint32_t)__builtin_popcountll(laid_out));
    const bool is_new = maps.id != mapped.maps.id;
    uint64_t left = is_new ? laid_out : laid_out & ~drawn;
    mapped.maps = maps;
    for (; left; left &= left - 1) {
        const uint32_t layer = (uint32_t)__builtin_ctzll(left);
        typeof(mapped.layers[0]) *map = &mapped.layers[layer];
        if (map->is_kept && !is_new) {
            scene_count_kept_map();
            continue;
        }
        map->pass.targets.depth.texture = maps;
        if (map->is_kept)
            scene_lay_out_map(map->scene, &map->pass, nullptr, settings, first_spot_map + layer, &map->number);
        map->is_kept = false;
        scene_give_own_bindings(&map->pass, picture);
        scene_draw_map(map->scene, &map->pass, first_spot_map + layer, map->number);
    }
}

cog_gfx_texture scene_draw_spot_maps(cog_scene scene, cog_entity camera_entity, cog_size size,
                                     const cog_scene_pass *pass, const cog_shadow_settings *settings,
                                     gpu_shadows *values) {
    cog_world world;
    const scene_lights *lights = scene_get_lights(scene, call);
    const cog_camera *camera = scene_camera_of(scene, camera_entity, "camera", &world, call);
    cog_mat4 view, projection;
    cog_vec3 position;
    if (!camera || !scene_camera_get_view(world, camera_entity, camera, scene_camera_viewport(camera, size), &view,
                                          &projection, &position))
        return (cog_gfx_texture){};
    const uint64_t frame = platform_api->loop_frames();
    const asking_camera asking = {scene, camera_entity, size, pass->detail};
    if (mapped.frame != frame) {
        mapped.laid_out = 0;
        pick_lights(&asking, settings);
    }
    mapped.frame = frame;
    remember_camera(&asking);

    cog_arena *arena = core_api->get_thread_arena();
    const size_t start = core_api->arena_mark(arena);
    uint32_t *indices = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, lights->count);
    const uint32_t count = scene_lights_cull(lights, cog_mat4_mul(projection, view), indices);
    const uint64_t drawn = mapped.laid_out;
    bool is_read = false;
    for (uint32_t i = 0; i < count && i < told_light_count; i++) {
        const scene_light *light = &lights->lights[indices[i]];
        spot_holder *holder =
            is_casting(light, get_layers(camera)) ? find_holder(lights->entities[indices[i]]) : nullptr;
        if (!holder) continue;
        if (!holder->layer || !(mapped.laid_out & 1ull << (holder->layer - 1))) {
            // One that only a camera new in the frame sees was measured for none.
            const cog_scene_detail detail =
                holder->size ? holder->detail : scene_get_picture_detail(scene, pass, size);
            if (!scene_shows_receiver(scene, pass, light) || !add_light(holder, light, detail, settings, values))
                continue;
        }
        // Its map's place and 1 more, and how strong it is.
        values->lights[i] = (first_spot_map + holder->layer) | (uint32_t)(holder->strength * 0xffff) << 16;
        is_read = true;
    }
    if (is_read) draw_maps(settings, pass, drawn);
    core_api->arena_reset_to(arena, start);
    values->spot_edge[0] = (float)settings->spot_edge.samples;
    values->spot_edge[1] = settings->spot_edge.spacing;
    return is_read ? mapped.maps : (cog_gfx_texture){};
}

void scene_forget_spot_picks(cog_scene scene) {
    uint32_t left = 0;
    for (uint32_t i = 0; i < picked.camera_count; i++)
        if (picked.cameras[i].scene.id != scene.id) picked.cameras[left++] = picked.cameras[i];
    picked.camera_count = left;
    // Its world may have another scene, in which its lights are picked anew.
    left = 0;
    for (uint32_t i = 0; i < picked.holder_count; i++)
        if (picked.holders[i].scene.id != scene.id) picked.holders[left++] = picked.holders[i];
    picked.holder_count = left;
    picked.is_full = false;
    // Within a frame too, since none of its lights can be drawn again.
    mapped.laid_out = 0;
}

void scene_forget_spot_layers(void) {
    for (uint32_t i = 0; i < picked.holder_count; i++) picked.holders[i].layer = 0;
    mapped.maps = (cog_gfx_texture){};
}

void scene_free_spot_picks(void) {
    core_api->free(picked.cameras);
    picked = (typeof(picked)){};
}

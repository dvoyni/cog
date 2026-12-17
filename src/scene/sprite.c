// Sprite nodes (api.md, scene; architecture.md, Scene, Sprites): cog_legacy_node_set_sprite sets the quad, writes the sprite's
// CogSprite at offset 0 of the node's material instance data, and sets the scene's sprite material for its atlas;
// cog_legacy_node_set_sprite_color writes the CogSprite's colour.
//
// Scene keeps one sprite material per atlas, cog_scene_atlas_material's: cog:shaders/sprite, alpha blending, and the
// atlas's texture with a sampler of the atlas's filter bound in group 1. A node's own material, one that is none of
// the materials scene keeps, is kept, and so are the bytes after the CogSprite, its custom fields.
//
// Each sprite node keeps a record of the sprite kind beside its attachments: the sprite it waits for, given before it
// was placed, its mesh let go so it draws nothing, which render's prepare sets once it is; and what its instance data
// holds, so a change of sprite keeps the colour while a node never given one draws white. The record goes with its
// node. Letting a destroyed atlas's material go is not done yet: the material and its sampler stay. cog:shaders/sprite
// draws 9-slice and wrapped sprites from the CogSprite alone, so they batch with the rest.
//
// A sprite node playing a flipbook keeps its CogSprite: cog:wgsl/sprite takes the current frame's page, UV, size and
// pivot from the flipbook's table, the size only where the CogSprite's flags hold cog_scene_sprite_pixel_size, and
// the node's bounds cover every frame.

#include "core/core.h"
#include "gfx/gfx.h"
#include "scene/scene.h"
#include "cog.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

constexpr uint32_t color_at = offsetof(cog_scene_sprite, color);

static_assert(sizeof(cog_color) == sizeof(uint32_t));

// Sets node, whose record is record, to draw the placed sprite of info at size, {0, 0} its pixel size: the quad, its
// atlas's material unless node has its own, and its CogSprite at offset 0, in the colour node holds, else white.
static void set(cog_legacy_node node, cog_scene_sprite_node *record, const cog_gfx_sprite_info *info, cog_vec2 size,
                const char *call) {
    bool pixel_size = size.x == 0 && size.y == 0;
    if (pixel_size) size = (cog_vec2){(float)info->size.w, (float)info->size.h};
    cog_scene_sprite data = {
        .uv = info->uv,
        .nine_slice = info->desc.nine_slice,
        .size = size,
        .pivot = info->desc.pivot,
        .page = info->layer,
        .flags = info->desc.flags | (pixel_size ? cog_scene_sprite_pixel_size : 0),
        .color = 0xffffffff,
    };
    if (record->holds >= COG_SCENE_SPRITE_COLOR)
        memcpy(&data.color, (const unsigned char *)cog_scene_node_instance_data(node).ptr + color_at, sizeof data.color);
    // Embedded, so loaded for good.
    static cog_mesh quad;
    static cog_gfx_shader shader;
    if (!quad.id) quad = cog_mesh_get("cog:meshes/quad"), shader = cog_gfx_shader_get("cog:shaders/sprite");
    cog_legacy_node_set_mesh(node, quad);
    cog_material material = cog_legacy_node_get_material(node);
    if (!material.id || cog_scene_material_kept(material))
        cog_legacy_node_set_material(
            node, cog_scene_atlas_material(info->atlas, shader,
                                           cog_scene_legacy_instance_component(COG_SPRITE_INSTANCE_SIZE), call));
    cog_legacy_node_set_material_instance_data(node, 0, COG_BYTES(data));
    record->holds = COG_SCENE_SPRITE_WHOLE;
}

void cog_legacy_node_set_sprite(cog_legacy_node node, cog_gfx_sprite sprite, cog_vec2 size) {
    static const char call[] = "cog_legacy_node_set_sprite";
    if (!cog_scene_node_usable(node, call) || !sprite.id) return;
    cog_resource_state state;
    cog_gfx_sprite_info info;
    // A stale sprite fails the call; one that failed was logged where it failed.
    bool now = cog_gfx_sprite_placed(sprite, call, &info, &state);
    if (!now && state == COG_RESOURCE_FAILED) return;
    cog_scene_attach(node, COG_SCENE_SPRITE, call);
    cog_scene_sprite_node *record = cog_scene_get_record(node, COG_SCENE_SPRITE, call);
    record->waiting = now ? (cog_gfx_sprite){} : sprite;
    record->size = size;
    if (now)
        set(node, record, &info, size, call);
    else
        cog_legacy_node_set_mesh(node, (cog_mesh){});
}

void cog_legacy_node_set_sprite_color(cog_legacy_node node, cog_color color) {
    if (!cog_scene_attach(node, COG_SCENE_SPRITE, __func__)) return;
    cog_scene_sprite_node *record = cog_scene_get_record(node, COG_SCENE_SPRITE, __func__);
    // R, G, B and A a byte each from the lowest, as CogSprite's colour holds them.
    cog_legacy_node_set_material_instance_data(node, color_at, COG_BYTES(color));
    if (record->holds < COG_SCENE_SPRITE_COLOR) record->holds = COG_SCENE_SPRITE_COLOR;
}

void cog_scene_sprites_resolve(cog_scene scene) {
    static const char call[] = "cog_legacy_node_set_sprite";
    const cog_scene_table *table = cog_scene_get_table(scene, COG_SCENE_SPRITE, call);
    // Setting a sprite attaches nothing of the sprite kind, so the table stays as it is.
    for (uint32_t i = 0; table && i < table->count; i++) {
        cog_scene_sprite_node *record = (cog_scene_sprite_node *)table->records + i;
        if (!record->waiting.id) continue;
        cog_resource_state state;
        cog_gfx_sprite_info info;
        bool now = cog_gfx_sprite_placed(record->waiting, call, &info, &state);
        if (now || state == COG_RESOURCE_FAILED) record->waiting = (cog_gfx_sprite){};
        if (now) set(table->nodes[i], record, &info, record->size, call);
    }
}

bool cog_scene_sprite_whole(cog_legacy_node node, const char *call) {
    const cog_scene_sprite_node *record = cog_scene_get_record(node, COG_SCENE_SPRITE, call);
    return record && record->holds == COG_SCENE_SPRITE_WHOLE;
}

// The span from low to high scaled by size around pivot, (position - pivot) * size, as cog_sprite_position places it,
// widening *min and *max to it.
static void widen(float low, float high, float size, float pivot, float *min, float *max) {
    float a = (low - pivot) * size, b = (high - pivot) * size;
    *min = fminf(*min, fminf(a, b));
    *max = fmaxf(*max, fmaxf(a, b));
}

cog_box cog_scene_sprite_bounds(cog_legacy_node node, cog_box bounds, const char *call) {
    if (!cog_scene_sprite_whole(node, call)) return bounds;
    cog_scene_sprite sprite;
    memcpy(&sprite, cog_scene_node_instance_data(node).ptr, sizeof sprite);
    uint32_t count;
    const cog_scene_flipbook_frame *frames = cog_scene_node_flipbook(node, &count, call);
    bool pixel_size = sprite.flags & cog_scene_sprite_pixel_size;
    cog_box placed = {{INFINITY, INFINITY, bounds.min.z}, {-INFINITY, -INFINITY, bounds.max.z}};
    // The sprite's own place, or every frame's, so the largest counts.
    for (uint32_t i = 0; i < (frames ? count : 1); i++) {
        cog_vec2 size = frames && pixel_size ? frames[i].size : sprite.size;
        cog_vec2 pivot = frames ? frames[i].pivot : sprite.pivot;
        widen(bounds.min.x, bounds.max.x, size.x, pivot.x, &placed.min.x, &placed.max.x);
        widen(bounds.min.y, bounds.max.y, size.y, pivot.y, &placed.min.y, &placed.max.y);
    }
    return placed;
}

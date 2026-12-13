// Sprite nodes (api.md, scene; architecture.md, Scene, Sprites): cog_node_set_sprite sets the quad, writes the sprite's
// CogSprite at offset 0 of the node's material instance data, and sets the scene's sprite material for its atlas.
//
// Scene keeps one sprite material per atlas, made the first time a sprite of the atlas is set and kept for good:
// cog:shaders/sprite, alpha blending, and the atlas's texture with a sampler of the atlas's filter bound in group 1. A
// node's own material, one that is none of these, is kept. Node calls are the update's, never at once with render, so
// the table takes no lock. Pivot and colour, the shared instance block of custom sprite materials, and letting a
// destroyed atlas's material go are #1559's; 9-slice and wrapping #1560's.

#include "core/core.h"
#include "gfx/gfx.h"
#include "scene/scene.h"
#include "cog.h"

// The sprite material of each atlas a sprite node was given.
static struct {
    struct atlas_material {
        cog_gfx_atlas atlas;
        cog_material material;
    } *entries;
    uint32_t count, capacity;
} materials;

// The sprite material of atlas, whose pages are texture and whose sprites are sampled with filter: made the first time.
static cog_material material_of(cog_gfx_atlas atlas, cog_gfx_texture texture, cog_gfx_filter filter,
                                const char *call) {
    for (uint32_t i = 0; i < materials.count; i++)
        if (materials.entries[i].atlas.id == atlas.id) return materials.entries[i].material;
    cog_gfx_sampler sampler = cog_gfx_sampler_create(
        cog_new_resource_id(),
        &(cog_gfx_sampler_desc){.filter = filter, .mip_filter = filter, .address = COG_GFX_ADDRESS_CLAMP});
    cog_material material = cog_material_create(cog_new_resource_id(),
                                                &(cog_material_desc){
                                                    .shader = cog_gfx_shader_get("cog:shaders/sprite"),
                                                    .blend = COG_GFX_BLEND_ALPHA,
                                                    .instance_size = COG_SPRITE_INSTANCE_SIZE,
                                                });
    cog_scene_material_set_binding(material, "atlas_texture", (cog_gfx_bind){.texture = texture}, call);
    cog_scene_material_set_binding(material, "atlas_sampler", (cog_gfx_bind){.sampler = sampler}, call);
    if (materials.count == materials.capacity) {
        materials.capacity = materials.capacity ? materials.capacity * 2 : 8;
        materials.entries = cog_realloc(materials.entries, materials.capacity * sizeof *materials.entries);
    }
    materials.entries[materials.count++] = (struct atlas_material){atlas, material};
    return material;
}

// Whether material is one of the sprite materials scene keeps.
static bool kept_by_scene(cog_material material) {
    for (uint32_t i = 0; i < materials.count; i++)
        if (materials.entries[i].material.id == material.id) return true;
    return false;
}

void cog_node_set_sprite(cog_node node, cog_gfx_sprite sprite, cog_vec2 size) {
    static const char call[] = "cog_node_set_sprite";
    cog_gfx_sprite_info info;
    cog_gfx_texture texture;
    cog_gfx_filter filter;
    // A sprite not placed yet, its id or its atlas's still loading, sets nothing (#1559).
    if (!cog_scene_node_usable(node, call) || !cog_gfx_sprite_placed(sprite, call, &info, &texture, &filter)) return;
    if (size.x == 0 && size.y == 0) size = (cog_vec2){(float)info.size.w, (float)info.size.h};
    cog_scene_sprite data = {
        .uv = info.uv,
        .nine_slice = info.desc.nine_slice,
        .size = size,
        .pivot = info.desc.pivot,
        .page = info.layer,
        .flags = info.desc.flags,
        .color = 0xffffffff,
    };
    // Embedded, so loaded for good.
    static cog_mesh quad;
    if (!quad.id) quad = cog_mesh_get("cog:meshes/quad");
    cog_node_set_mesh(node, quad);
    cog_material material = cog_node_get_material(node);
    if (!material.id || kept_by_scene(material))
        cog_node_set_material(node, material_of(info.atlas, texture, filter, call));
    cog_node_set_material_instance_data(node, 0, COG_BYTES(data));
}

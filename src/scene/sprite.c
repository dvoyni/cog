// Sprite nodes (api.md, scene; architecture.md, Scene, Sprites): cog_node_set_sprite sets the quad, writes the sprite's
// CogSprite at offset 0 of the node's material instance data, and sets the scene's sprite material for its atlas.
//
// Scene keeps one sprite material per atlas, cog_scene_atlas_material's: cog:shaders/sprite, alpha blending, and the
// atlas's texture with a sampler of the atlas's filter bound in group 1. A node's own material, one that is none of
// the materials scene keeps, is kept. Pivot and colour, the shared instance block of custom sprite materials, and letting a
// destroyed atlas's material go are #1559's; 9-slice and wrapping #1560's.

#include "core/core.h"
#include "gfx/gfx.h"
#include "scene/scene.h"
#include "cog.h"

void cog_node_set_sprite(cog_node node, cog_gfx_sprite sprite, cog_vec2 size) {
    static const char call[] = "cog_node_set_sprite";
    cog_gfx_sprite_info info;
    // A sprite not placed yet, its id or its atlas's still loading, sets nothing (#1559).
    if (!cog_scene_node_usable(node, call) || !cog_gfx_sprite_placed(sprite, call, &info)) return;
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
    static cog_gfx_shader shader;
    if (!quad.id) quad = cog_mesh_get("cog:meshes/quad"), shader = cog_gfx_shader_get("cog:shaders/sprite");
    cog_node_set_mesh(node, quad);
    cog_material material = cog_node_get_material(node);
    if (!material.id || cog_scene_material_kept(material))
        cog_node_set_material(node, cog_scene_atlas_material(info.atlas, shader, COG_SPRITE_INSTANCE_SIZE, call));
    cog_node_set_material_instance_data(node, 0, COG_BYTES(data));
}

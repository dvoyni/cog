// mesh_anim's embedded resources (api.md, Resources; architecture.md, Morph targets, How the vertices are moved): the
// shader and the pipeline of the dispatch that moves the vertices of meshes with morph targets, under ids, so that they
// come back by themselves after a device loss. The WGSL is the file in src/mesh_anim/builtin/wgsl/, which build.zig
// takes the comments out of.

#include "gfx/api.h"
#include "mesh_anim/builtin/mesh_anim.h"
#include "scene/api.h"
#include "cog.h"
#include "core/api.h"

static const char morph_dispatch_wgsl[] = {
#embed <mesh_anim/builtin/wgsl/morph_dispatch.wgsl>
    , 0};

static const char shader_id[] = "cog:shaders/morph_dispatch", pipeline_id[] = "cog:pipelines/morph_dispatch";

static bool is_embedded; // atomically

static void load_shader(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->shader_create(res, morph_dispatch_wgsl, nullptr, 0);
}

static void load_pipeline(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_api->pipeline_create(
        res, &(cog_gfx_pipeline_desc){.shader = gfx_api->shader_get(shader_id), .compute = "cs_main"});
}

void mesh_anim_embed_morph_dispatch(void) {
    static cog_mutex embedding;
    if (__atomic_load_n(&is_embedded, __ATOMIC_ACQUIRE)) return;
    core_api->mutex_lock(&embedding);
    if (!is_embedded) {
        // scene embeds its WGSL, which the shader includes, at its first call that may need it, as this is.
        scene_api->mesh_get("cog:meshes/quad");
        core_api->resource_embed(shader_id, load_shader, nullptr);
        core_api->resource_embed(pipeline_id, load_pipeline, nullptr);
        __atomic_store_n(&is_embedded, true, __ATOMIC_RELEASE);
    }
    core_api->mutex_unlock(&embedding);
}

cog_gfx_pipeline mesh_anim_get_morph_pipeline(void) {
    if (!__atomic_load_n(&is_embedded, __ATOMIC_ACQUIRE)) return (cog_gfx_pipeline){};
    const cog_gfx_pipeline pipeline = gfx_api->pipeline_get(pipeline_id);
    return gfx_api->pipeline_get_state(pipeline) == COG_RESOURCE_READY ? pipeline : (cog_gfx_pipeline){};
}

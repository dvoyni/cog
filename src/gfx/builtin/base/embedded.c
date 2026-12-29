// The embedded textures and samplers, "cog:textures/*" and "cog:samplers/*", and the white sprite, "cog:sprites/white"
// (api.md, Resources; architecture.md, Resources and Scene, Sprites): each created by a loader of its own into its id's
// handle, so a reload makes it again in the same handle. The white sprite is one white pixel in an atlas of its own,
// made once before it and held for good, so a reload's insert keeps the sprite in its place.

#include "gfx/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <string.h>

// A 1×1 RGBA8 texture's texel, unencoded, the same in each of a cube's faces.
typedef struct texel {
    const char *id;
    uint8_t rgba[4];
    cog_gfx_texture_type type;
} texel;

static const texel textures[] = {
    {"cog:textures/white", {255, 255, 255, 255}},
    {"cog:textures/black", {0, 0, 0, 255}},
    {"cog:textures/normal", {128, 128, 255, 255}},
    {"cog:textures/white_array", {255, 255, 255, 255}, COG_GFX_TEXTURE_2D_ARRAY},
    {"cog:textures/white_cube", {255, 255, 255, 255}, COG_GFX_TEXTURE_CUBE},
    {"cog:textures/white_3d", {255, 255, 255, 255}, COG_GFX_TEXTURE_3D},
};

typedef struct sampler {
    const char *id;
    cog_gfx_sampler_desc desc;
} sampler;

static const sampler samplers[] = {
    {"cog:samplers/linear_clamp", {.address = COG_GFX_ADDRESS_CLAMP}},
    {"cog:samplers/linear_repeat", {.address = COG_GFX_ADDRESS_REPEAT}},
    {"cog:samplers/linear_mirror", {.address = COG_GFX_ADDRESS_MIRROR}},
    {"cog:samplers/nearest_clamp",
     {.filter = COG_GFX_FILTER_NEAREST, .mip_filter = COG_GFX_FILTER_NEAREST, .address = COG_GFX_ADDRESS_CLAMP}},
    {"cog:samplers/nearest_repeat",
     {.filter = COG_GFX_FILTER_NEAREST, .mip_filter = COG_GFX_FILTER_NEAREST, .address = COG_GFX_ADDRESS_REPEAT}},
    {"cog:samplers/nearest_mirror",
     {.filter = COG_GFX_FILTER_NEAREST, .mip_filter = COG_GFX_FILTER_NEAREST, .address = COG_GFX_ADDRESS_MIRROR}},
};

static void load_texture(void *payload, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    const texel *t = payload;
    uint8_t faces[6][4];
    for (int i = 0; i < 6; i++) memcpy(faces[i], t->rgba, sizeof t->rgba);
    gfx_texture_create(res, &(cog_gfx_texture_desc){
                                .type = t->type,
                                .format = COG_GFX_FORMAT_RGBA8,
                                .size = {1, 1},
                                .data = {faces, t->type == COG_GFX_TEXTURE_CUBE ? sizeof faces : sizeof t->rgba},
                            });
}

// The white sprite's atlas: a single small page, the pixel's padding filled from it, so every filter reads white.
static cog_gfx_atlas white_atlas;

static void load_white_sprite(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    static const uint8_t white[4] = {255, 255, 255, 255};
    gfx_atlas_insert(res, white_atlas, COG_BYTES(white), (cog_size){1, 1}, nullptr);
}

static void load_sampler(void *payload, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    gfx_sampler_create(res, &((const sampler *)payload)->desc);
}

void cog_gfx_embed_defaults(void) {
    static uint32_t embedded;
    static cog_mutex embedding;
    if (__atomic_load_n(&embedded, __ATOMIC_ACQUIRE)) return;
    core_api->mutex_lock(&embedding);
    if (!embedded) {
        for (size_t i = 0; i < sizeof textures / sizeof *textures; i++)
            core_api->resource_embed(textures[i].id, load_texture, (void *)&textures[i]);
        for (size_t i = 0; i < sizeof samplers / sizeof *samplers; i++)
            core_api->resource_embed(samplers[i].id, load_sampler, (void *)&samplers[i]);
        const cog_gfx_atlas_desc white_desc = {
            .format = COG_GFX_FORMAT_RGBA8, .filter = COG_GFX_FILTER_NEAREST, .page_size = 16};
        // The first get may be a loader's, which creates only into its own id's handles, so put as a part.
        white_atlas = cog_gfx_atlas_create_part(core_api->new_resource_id(), &white_desc, "gfx_api->sprite_get");
        core_api->resource_embed("cog:sprites/white", load_white_sprite, nullptr);
        __atomic_store_n(&embedded, 1, __ATOMIC_RELEASE);
    }
    core_api->mutex_unlock(&embedding);
}

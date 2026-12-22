// The render callback's target, whose GPU objects the implementation gives it; and textures following the screen: made
// at the screen's size times their scale, and made again under the same object whenever the screen's size has changed as
// a frame's target is acquired, so a game never makes its own targets again on a resize (api.md, Textures;
// architecture.md, Graphics, Resources; base.h). The screen's size is the one the window last reported, which a test's
// offscreen target follows too, and the frame's target has once acquired, so every system's window shares this. All of
// it is the main thread's.

#include "gfx/builtin/base/base.h"
#include "platform/api.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>

uint32_t cog_gfx_screen_remakes;

// The textures following the screen, made and not yet released.
static struct {
    cog_gfx_object **items;
    uint32_t count, capacity;
} following;

static int32_t scaled(int32_t side, float scale) {
    int32_t pixels = (int32_t)((float)side * scale + 0.5f);
    return pixels > 0 ? pixels : 1;
}

cog_size cog_gfx_screen_scaled(cog_size screen, float scale) {
    return (cog_size){scaled(screen.w, scale), scaled(screen.h, scale)};
}

void cog_gfx_set_screen_size(cog_gfx_object *object, cog_size size) {
    __atomic_store_n(&object->texture.size.w, size.w, __ATOMIC_RELAXED);
    __atomic_store_n(&object->texture.size.h, size.h, __ATOMIC_RELAXED);
}

cog_gfx_object *cog_gfx_screen_create(cog_gfx_format format, cog_size size, cog_gfx_texture *handle) {
    // Its handle's reference, and the implementation's.
    cog_gfx_object *screen = cog_gfx_object_new(COG_GFX_KIND_TEXTURE, nullptr, 0);
    screen->screen = true;
    screen->texture = (cog_gfx_texture_shape){
        .format = format, .size = size, .layers = 1, .mips = 1, .samples = 1, .render_target = true};
    cog_resource res = core_api->new_resource_id();
    screen->handle = res.id;
    handle->id = core_api->resource_put_part(res, &cog_gfx_texture_resource, screen, COG_RESOURCE_READY, "cog_run");
    return screen;
}

bool cog_gfx_make_screen_sized(cog_gfx_object *object, char why[cog_gfx_why_size]) {
    cog_size screen = platform_api->window_reported_size();
    cog_gfx_set_screen_size(object, cog_gfx_screen_scaled(screen, object->texture.screen_scale));
    if (!cog_gfx_hooks.make(object, why)) return false;
    if (following.count == following.capacity) {
        following.capacity = following.capacity ? following.capacity * 2 : 8;
        following.items = core_api->realloc(following.items, following.capacity * sizeof *following.items);
    }
    following.items[following.count++] = object;
    return true;
}

void cog_gfx_unfollow_screen(cog_gfx_object *object) {
    for (uint32_t i = 0; i < following.count; i++) {
        if (following.items[i] != object) continue;
        following.items[i] = following.items[--following.count];
        return;
    }
}

void cog_gfx_follow_screen(cog_size screen) {
    if (screen.w <= 0 || screen.h <= 0) return;
    for (uint32_t i = 0; i < following.count; i++) {
        cog_gfx_object *object = following.items[i];
        cog_size size = cog_gfx_screen_scaled(screen, object->texture.screen_scale);
        cog_size had = cog_gfx_shape_size_get(&object->texture);
        if (size.w == had.w && size.h == had.h) continue;
        cog_gfx_hooks.unmake(object);
        cog_gfx_set_screen_size(object, size);
        __atomic_add_fetch(&cog_gfx_screen_remakes, 1, __ATOMIC_RELAXED);
        char why[cog_gfx_why_size];
        if (!cog_gfx_hooks.make(object, why))
            core_api->fail_later("texture 0x%016" PRIx64 ": not made again at {%" PRId32 ", %" PRId32 "}: %s",
                           object->handle, size.w, size.h, why);
    }
}

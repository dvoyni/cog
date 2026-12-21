// What a scene's frames upload to its GPU mirror, from scene's inspection hook (scene/builtin/scene.h).

#include "uploads.h"

#include "scene/builtin/scene.h"

static const cog_scene_api *scene_api; // got as counting starts
static cog_scene counted;
static uploads uploaded;

static void render(void *payload, cog_gfx_texture target) {
    (void)payload;
    scene_api->render_forward(counted, target);
    const scene_upload *columns = scene_uploads(counted);
    uploaded.entities += columns[SCENE_COLUMN_WORLD].entities;
    for (int i = 0; i < SCENE_COLUMN_COUNT; i++) uploaded.bytes += columns[i].bytes;
}

void uploads_count(cog_scene scene) {
    scene_api = cog_scene_api_get();
    counted = scene;
    uploaded = (uploads){0};
    cog_platform_api_get()->on_render(scene.id ? render : NULL, NULL);
}

uploads uploads_take(void) {
    uploads taken = uploaded;
    uploaded = (uploads){0};
    return taken;
}

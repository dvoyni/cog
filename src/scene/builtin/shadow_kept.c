// Which shadow maps are kept and not drawn again (architecture.md, Scene, Shadows). A map is known by its place among
// all, and told by what it holds: the view it was last drawn by, and a content number of all that it showed. So it does
// not matter which light, camera or scene it was for, and a map given to another light is drawn as that one's view or
// things differ. The view comes first, since a number takes looking at each thing: where that is another the map is
// drawn whatever it shows, and with no number, so that it is once more as its view stands still. So is a sun's where its
// camera has moved, whose view a whole texel of the map may not have taken along yet.

#include "scene/builtin/scene.h"
#include "scene/builtin/shadows.h"
#include "cog.h"
#include "core/api.h"

// architecture.md, cog's metrics
static cog_kept_metric maps_drawn = {"cog.scene.shadow_maps", COG_METRIC_COUNT, false};
static cog_kept_metric maps_kept = {"cog.scene.shadow_maps_kept", COG_METRIC_COUNT, false};

// What each map holds, by its place: the view it was drawn by and its content, 0 for none made.
static struct { uint64_t view, number; } held_maps[shadow_map_count];

// A number of all that pass, that of the map at place, has before it is laid out. The texture is in it, which another
// takes the place of with nothing in it, and of the projection how wide it is, since how deep it is lies in the content.
static uint64_t make_view_number(uint32_t place, const cog_scene_pass *pass) {
    uint64_t number = scene_mix_number(1, pass->targets.depth.texture.id);
    number = scene_mix_bytes(number, &pass->view, sizeof pass->view);
    number = scene_mix_bytes(number, pass->projection.m, sizeof *pass->projection.m);
    const cog_vec3 *camera = &pass->detail.position;
    return place < first_spot_map ? scene_mix_bytes(number, camera, sizeof *camera) : number;
}

bool scene_find_held_number(uint32_t place, const cog_scene_pass *pass, uint64_t *number) {
    if (held_maps[place].view != make_view_number(place, pass)) return false;
    *number = held_maps[place].number;
    return true;
}

void scene_count_kept_map(void) {
    metric_count(&maps_kept, 1);
}

void scene_hold_map(uint32_t place, const cog_scene_pass *pass, uint64_t number) {
    metric_count(&maps_drawn, 1);
    held_maps[place].view = make_view_number(place, pass);
    held_maps[place].number = number;
}

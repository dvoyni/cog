// Layout's time alone, from ui's private header (ui/ui.h): ui_layout over the items the last cog_ui_update gathered.

#include "layout.h"

#include "ecs/api.h"
#include "ui/ui.h"

#include <time.h>

static double now(void) {
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

// The stand-in's infos, by text id, each what gfx gave at its first ask: open addressing, more slots than the texts of
// every scenario together.
enum { SLOTS = 1 << 14 };
static struct {
    uint64_t id;
    cog_gfx_text_info info;
} kept[SLOTS];

// What layout reached a text's info through before the stand-in took its place: gfx's.
static cog_gfx_text_info (*real_text_get_info)(cog_gfx_text text);

static cog_gfx_text_info stand_in(cog_gfx_text text) {
    uint32_t slot = (uint32_t)(text.id * 0x9E3779B97F4A7C15u >> 50);
    while (kept[slot].id && kept[slot].id != text.id) slot = (slot + 1) % SLOTS;
    if (!kept[slot].id) kept[slot].id = text.id, kept[slot].info = real_text_get_info(text);
    return kept[slot].info;
}

// One layout of every root, in seconds, as ui_place_root lays each out.
static double lay_out(ui_object *u) {
    double start = now();
    for (uint32_t r = 0; r < u->root_count; r++) {
        const ui_root *root = &u->roots[r];
        bool free_root = !root->camera.index;
        const cog_ui_element *element = u->items[root->start].element;
        ui_layout(&u->items[root->start],
                  free_root ? (cog_rect){0} : element->flags & COG_UI_COVER_SCREEN ? root->view.whole : root->view.area,
                  free_root ? 0 : root->view.pixels, &u->logged);
    }
    return now() - start;
}

layout_times layout_measure(cog_ui ui) {
    ui_object *u = ui_usable(ui, __func__);
    if (!u) return (layout_times){0};
    // What the game wrote, read again: the writes the update applied may have moved the rows.
    for (uint32_t i = 0; i < u->count; i++)
        u->items[i].element = ecs_api->entity_read(u->world, u->items[i].entity, cog_ui_element_component());
    layout_times times = {.real = lay_out(u)};
    real_text_get_info = ui_text_get_info;
    ui_text_get_info = stand_in;
    lay_out(u); // fills the stand-in's infos
    times.stood_in = lay_out(u);
    ui_text_get_info = real_text_get_info;
    // Slid and cut again, as the update left them, for the next input's hit tests.
    for (uint32_t r = 0; r < u->root_count; r++) ui_place_root(u, r);
    return times;
}

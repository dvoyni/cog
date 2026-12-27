// ui's register function and the api it registers (architecture.md, Plugins; api.md, ui).

#include "ui/builtin/ui.h"
#include "cog.h"

static const cog_ui_api api = {
    .create = ui_create,
    .destroy = ui_destroy,
    .input = ui_input,
    .update = ui_update,
    .get_uis = ui_get_uis,
    .get_scene = ui_get_scene,
    .element_component = ui_element_component,
    .box_component = ui_box_component,
    .state_component = ui_state_component,
    .looks_component = ui_looks_component,
    .neighbours_component = ui_neighbours_component,
    .name_component = ui_name_component,
    .scroll_component = ui_scroll_component,
    .field_component = ui_field_component,
    .selection_component = ui_selection_component,
    .get_interactions = ui_get_interactions,
    .is_pointer_taken = ui_is_pointer_taken,
    .get_window_rect = ui_get_window_rect,
    .get_target_at = ui_get_target_at,
    .scroll_into_view = ui_scroll_into_view,
    .focus = ui_focus,
    .get_focus = ui_get_focus,
    .is_navigation_taken = ui_is_navigation_taken,
    .is_focus_shown = ui_is_focus_shown,
    .dismiss = ui_dismiss,
    .get_bindings = ui_get_bindings,
    .set_bindings = ui_set_bindings,
    .get_settings = ui_get_settings,
    .set_settings = ui_set_settings,
    .start_editing = ui_start_editing,
    .stop_editing = ui_stop_editing,
    .get_editing = ui_get_editing,
    .insert_text = ui_insert_text,
    .delete_backward = ui_delete_backward,
    .test_click = ui_test_click,
};

// cog's ui, in the place of whatever is there.
static void *construct_api(void *, const void *, uint32_t *out_version) {
    *out_version = COG_UI_API_VERSION;
    return (void *)&api;
}

void cog_ui_builtin_register(void) {
    ui_register_components();
    cog_api_register(COG_UI_API, construct_api, nullptr);
}

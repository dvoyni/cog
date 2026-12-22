// The text input api every implementation of platform registers beside its own (architecture.md, Input and Plugins;
// api.md, text_input), over window.c's records and input.c's.

#include "platform/builtin/base/base.h"
#include "cog.h"

static const cog_text_input_api api = {
    .set_text_input = platform_set_text_input,
    .set_text_input_area = platform_set_text_input_area,
    .get_text_input = platform_get_text_input,
    .get_text_composition = platform_get_text_composition,
    .get_keyboard_area = platform_get_keyboard_area,
};

// platform's text input, in the place of whatever is there.
static void *construct_api(void *, const void *, uint32_t *out_version) {
    *out_version = COG_TEXT_INPUT_API_VERSION;
    return (void *)&api;
}

void cog_platform_register_text_input(void) {
    cog_api_register(COG_TEXT_INPUT_API, construct_api, nullptr);
}

// localization's register function, and the api and the loader it registers (architecture.md, Plugins).

#include "core/api.h"
#include "localization/builtin/localization.h"

static const cog_localization_api api = {
    .load_translations = localization_load_translations,
    .table_insert = localization_table_insert,
    .table_destroy = localization_table_destroy,
    .set_language = localization_set_language,
    .get_language = localization_get_language,
    .find_closest = localization_find_closest,
    .get = localization_get,
    .format = localization_format,
};

// cog's localization, in the place of whatever is there.
static void *construct_api(void *, const void *, uint32_t *out_version) {
    *out_version = COG_LOCALIZATION_API_VERSION;
    return (void *)&api;
}

void cog_localization_builtin_register(void) {
    cog_api_register(COG_LOCALIZATION_API, construct_api, nullptr);
    core_api->loader_register("*.strings.json", COG_LOADER_READ_FILE, localization_load_strings_file, nullptr);
}

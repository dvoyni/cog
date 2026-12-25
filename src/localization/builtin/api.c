// localization's register function and the api it registers (architecture.md, Plugins).

#include "localization/builtin/localization.h"

static const cog_localization_api api = {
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
}

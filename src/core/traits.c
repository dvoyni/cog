// The reading of a file's traits that gfx's and audio's readers and the loader of models share (traits.h;
// architecture.md, Resources).

#include "core/traits.h"
#include "core/api.h"

#include <inttypes.h>
#include <string.h>

static const cog_trait *find_trait(const cog_trait *known, size_t count, cog_json_string name) {
    for (size_t i = 0; i < count; i++)
        if (cog_json_is_equal(name, known[i].name)) return &known[i];
    return nullptr;
}

bool cog_traits_read(const char *call, cog_resource res, const char *path, cog_bytes traits, const cog_trait *known,
                     size_t count, void *desc) {
    if (!path || !desc) {
        core_api->fail_at_call(call, "%s is NULL", path ? "desc" : "path");
        return false;
    }
    if (!traits.ptr) return true;
    cog_json in = cog_json_open(traits);
    cog_json_string name;
    cog_json_begin_object(&in);
    while (cog_json_take_field(&in, &name)) {
        const cog_trait *trait = find_trait(known, count, name);
        if (trait && trait->read) {
            trait->read(&in, desc);
            continue;
        }
        if (!trait && !cog_json_is_equal(name, "game"))
            core_api->log(COG_LOG_WARN, "\"%s.traits\": line %" PRIu32 ": cog knows no trait \"%.*s\"", path,
                          cog_json_get_line(&in), name.size < 64 ? (int)name.size : 64, name.ptr);
        cog_json_skip(&in);
    }
    if (cog_json_close(&in)) return true;
    core_api->resource_fail(res, "\"%s.traits\": %s", path, in.problem);
    return false;
}

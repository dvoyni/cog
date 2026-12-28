// CPU data: bytes kept in memory as a resource, created into a handle like any other and got by id, and the built-in
// "*" loader that makes it from a file (api.md, Resources; architecture.md, Resources).

#include "core/builtin/core.h"
#include "cog.h"
#include "core/api.h"

#include <string.h>

typedef struct data {
    size_t size;
    unsigned char bytes[];
} data;

static void destroy(void *object) {
    core_api->free(object);
}

const cog_resource_type cog_data_type = {.name = "data", .destroy = destroy};

void core_data_create(cog_resource res, cog_bytes bytes) {
    if (!bytes.ptr && bytes.size) {
        core_fail_at_call("core_api->data_create", "data.ptr is NULL with a size of %zu", bytes.size);
        return;
    }
    data *d = core_api->alloc(sizeof *d + bytes.size);
    d->size = bytes.size;
    if (bytes.size) memcpy(d->bytes, bytes.ptr, bytes.size);
    core_resource_put(res, &cog_data_type, d, COG_RESOURCE_READY, "core_api->data_create");
}

cog_bytes core_data_get(const char *id) {
    void *object;
    core_resource_get(id, &cog_data_type, "core_api->data_get", &object);
    const data *d = object;
    return d ? (cog_bytes){d->bytes, d->size} : (cog_bytes){};
}

void cog_data_load(void *, cog_resource res, const char *, cog_bytes file, cog_bytes, bool) {
    core_data_create(res, file);
}

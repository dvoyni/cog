// CPU data: bytes kept in memory as a resource, created into a handle like any other and got by id, and the built-in
// "*" loader that makes it from a file (api.md, Resources; architecture.md, Resources).

#include "core/core.h"
#include "cog.h"

#include <string.h>

typedef struct data {
    size_t size;
    unsigned char bytes[];
} data;

static const cog_resource_type data_type = {.name = "data", .destroy = cog_free};

void cog_data_create(cog_resource res, cog_bytes bytes) {
    if (!bytes.ptr && bytes.size) {
        cog_fail_at_call(__func__, "data.ptr is NULL with a size of %zu", bytes.size);
        return;
    }
    data *d = cog_alloc(sizeof *d + bytes.size);
    d->size = bytes.size;
    if (bytes.size) memcpy(d->bytes, bytes.ptr, bytes.size);
    cog_resource_put(res, &data_type, d, COG_RESOURCE_READY, __func__);
}

cog_bytes cog_data_get(const char *id) {
    void *object;
    cog_resource_get(id, &data_type, __func__, &object);
    const data *d = object;
    return d ? (cog_bytes){d->bytes, d->size} : (cog_bytes){};
}

void cog_data_load(void *, cog_resource res, const char *, cog_bytes file, bool) {
    cog_data_create(res, file);
}

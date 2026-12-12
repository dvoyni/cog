// core's functions as stubs: each does nothing and returns its zero value until its ticket implements it,
// moving it out of this file.

#include "core/core.h"
#include "cog.h"

// Jobs
void cog_set_background_budget(float) {}

// Resources
cog_resource cog_resource_id(const char *) { return (cog_resource){}; }
cog_resource cog_new_resource_id(void) { return (cog_resource){}; }
void cog_resource_fail(cog_resource, const char *, ...) {}
void cog_on_resource_request(const char *, bool, cog_resource_loader_fn, void *) {}
void cog_on_resource_progress(cog_resource_progress_fn, void *) {}
void cog_resources_load(const char *const *, uint32_t) {}
void cog_resources_unload(const char *const *, uint32_t) {}
cog_resource_state cog_get_resource_state(const char *) { return 0; }
void cog_data_create(cog_resource, cog_bytes) {}
cog_bytes cog_data_get(const char *) { return (cog_bytes){}; }

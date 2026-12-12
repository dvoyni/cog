// core's functions as stubs: each does nothing and returns its zero value until its ticket implements it,
// moving it out of this file.

#include "core/core.h"
#include "cog.h"

// Resources
cog_resource cog_resource_id(const char *) { return (cog_resource){}; }
cog_resource cog_new_resource_id(void) { return (cog_resource){}; }
void cog_on_resource_progress(cog_resource_progress_fn, void *) {}
void cog_data_create(cog_resource, cog_bytes) {}
cog_bytes cog_data_get(const char *) { return (cog_bytes){}; }

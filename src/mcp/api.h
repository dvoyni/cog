// How the other modules' tools reach MCP: through the registry's mcp api, as every plugin does (architecture.md, MCP:
// Offering a tool, and Plugins).
//
// `mcp_api` reads as the pointer the docs name MCP's functions by, `mcp_api->tool_register`: each source file gets the
// registered MCP when it first calls it and keeps it. Without MCP registered it ends the process with a fatal log,
// since a tool is for nothing without it. mcp's own sources call its functions directly; and a test names its own
// `mcp_api`, which the harness fills.

#ifndef COG_MCP_API_H
#define COG_MCP_API_H

#include "cog.h"
#include "core/api.h"

static const cog_mcp_api *mcp_api_kept;

// The MCP this file keeps, got from the registry on its first call. Two threads getting it at once get the same
// pointer, so either keeping it is the same.
[[gnu::unused]] static inline const cog_mcp_api *mcp_api_get(void) {
    const cog_mcp_api *api = __atomic_load_n(&mcp_api_kept, __ATOMIC_RELAXED);
    if (api) return api;
    api = cog_mcp_api_get();
    if (!api)
        core_api->log(COG_LOG_FATAL, "a tool requires " COG_MCP_API ", which is not registered: register it "
                                     "before the tools, with cog_mcp_builtin_register()");
    __atomic_store_n(&mcp_api_kept, api, __ATOMIC_RELAXED);
    return api;
}

#define mcp_api (mcp_api_get())

#endif

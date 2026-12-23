// cog/plugins/mcp.h: MCP's plugin: an agent, a person's AI assistant or a script, attaches through it to the running
// game. Transcribed from docs/api.md, mcp; a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_MCP_H
#define COG_PUBLIC_MCP_H

#include "core.h"

#ifdef __cplusplus
extern "C" {
#endif

// Registers MCP's plugin, which cog_plugin_register_builtins does not: a game calls it after its composition, in the
// builds it wants agents in. From the first frame it listens on 127.0.0.1 alone, and on the web it logs one line and
// does nothing.
// port: 0 = 7654. name: which game answers. instructions: what the game is, for an agent; may be NULL. Both are
// copied; a NULL or empty name does nothing and sets the last error. Requires core, registered before it.
COG_API void cog_mcp_builtin_register(uint16_t port, const char *name, const char *instructions);

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_MCP_H

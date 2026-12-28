// cog_plugin_register_builtin_mcp_tools, in an object file of its own: nothing else of cog's names the modules' tools,
// so a static game that does not call it links neither them nor MCP (architecture.md, MCP: What a game without it
// carries). It names no module's implementation, so a game that calls it links those it registers alone.

#include "cog.h"

void cog_plugin_register_builtin_mcp_tools(void) {
    cog_core_mcp_register();
    if (cog_platform_api_get()) cog_platform_mcp_register();
    if (cog_gfx_api_get()) cog_gfx_mcp_register();
    if (cog_audio_api_get()) cog_audio_mcp_register();
    if (cog_ecs_api_get()) cog_ecs_mcp_register();
    if (cog_ui_api_get()) cog_ui_mcp_register();
}

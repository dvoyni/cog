// gfx_capture, called by the tests' own client on headless gfx, which has no picture to give (architecture.md, MCP: cog's
// tools, A picture, and Testing).

#include "cog.h"
#include "test.h"

#if !defined(__wasm__)

#include "gfx/mcp.h"
#include "mcp/builtin/calls.h"
#include "mcp/game.h"

static void register_on_headless(void) {
    cog_gfx_headless_register();
    cog_gfx_mcp_register();
    core_api->set_log_level(COG_LOG_FATAL); // gfx says it as an error too
}

TEST_WITH_TOOLS(headless_gfx_has_no_picture_and_says_so, register_on_headless) {
    client agent;
    CHECK(open_client(&agent, port));
    static const char body[] = CALL("\"name\":\"gfx_capture\"");
    CHECK_EQ_INT(200, post(&agent, HOST, body, sizeof body - 1));
    bool has_failed;
    CHECK_EQ_STR("gfx_api->read_frame: headless gfx draws nothing, so there is no frame to read",
                 read_result(&agent, &has_failed));
    CHECK(has_failed);
}

#endif

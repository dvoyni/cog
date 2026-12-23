// Wickwalk's own tool for an agent, which attaches to the running game through MCP to look at it and play it: where the
// lamplighter stands and what is around it. cog's own tools press the keys, take the picture and find the menus'
// buttons. Only a build with GAME_MCP has it, and in any other this file is empty.

#ifdef GAME_MCP

#include "game.h"

// Writes a place in the yard as the window pixel over it, where a click throws a spark at it.
static void write_place(cog_mcp_call call, cog_vec2 at) {
    cog_size window = platform_api->get_window_size();
    mcp_api->call_write_number(call, "x", (float)window.w / 2 + at.x * (float)game.zoom);
    mcp_api->call_write_number(call, "y", (float)window.h / 2 - at.y * (float)game.zoom);
}

// Writes name, a list of the places of what query matches, its first term a thing, and with lit_term, the place of
// lantern among its terms, whether each is lit.
static void write_things(cog_mcp_call call, const char *name, cog_query query, int lit_term) {
    mcp_api->call_begin_list(call, name);
    uint32_t count;
    cog_chunk *chunks = ecs_api->query_chunks(query, &count);
    for (uint32_t i = 0; i < count; i++) {
        const thing *things = cog_chunk_column(&chunks[i], 0);
        const lantern *lanterns = lit_term ? cog_chunk_column(&chunks[i], lit_term) : nullptr;
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            mcp_api->call_begin_object(call, nullptr);
            write_place(call, things[row].at);
            if (lanterns) mcp_api->call_write_bool(call, "is_lit", lanterns[row].lit);
            mcp_api->call_end_object(call);
        }
    }
    mcp_api->call_end_list(call);
}

static bool describe_yard(void *, void *, cog_mcp_call call) {
    if (game.level_index < 0) return mcp_api->call_fail(call, "no level has loaded yet: step the game and ask again");
    mcp_api->call_write_string(call, "level", game.level.name);
    mcp_api->call_write_number(call, "lives", game.lives);
    mcp_api->call_begin_object(call, "lamplighter");
    write_place(call, thing_of(game.player)->at);
    mcp_api->call_end_object(call);
    write_things(call, "lanterns", game.queries.lanterns, 2);
    write_things(call, "wisps", game.queries.wisps, 0);
    return true;
}

void yard_tool_register(void) {
    mcp_api->tool_register(&(cog_mcp_tool_desc){
        .name = "wickwalk_yard",
        .description = "Where the lamplighter stands and what is around it: the level's name, the lives left, the "
                       "lanterns, each lit or dark, and the wisps. Places are window pixels, to click at. Ask it, "
                       "rather than a picture, which lanterns are lit.",
        .call = describe_yard,
        .is_read_only = true,
    });
}

#endif

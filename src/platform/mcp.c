// platform's tools for an agent: the loop paused, stepped and resumed (architecture.md, MCP: cog's tools). Over
// platform's api alone, so they serve each of its implementations, and in an object file that nothing else of cog's
// names but cog_plugin_register_builtin_mcp_tools, so a game without them links none of it.

#include "mcp/api.h"
#include "platform/api.h"
#include "cog.h"

// Answers with whether the loop is paused; true, to return at once.
static bool answer_is_paused(cog_mcp_call call) {
    mcp_api->call_write_bool(call, "is_paused", platform_api->is_loop_paused());
    return true;
}

static bool pause_loop(void *, void *, cog_mcp_call call) {
    platform_api->loop_pause();
    return answer_is_paused(call);
}

static bool resume_loop(void *, void *, cog_mcp_call call) {
    platform_api->loop_resume();
    return answer_is_paused(call);
}

typedef struct step_state {
    uint32_t updates;     // as many as were asked for; 0 until the step has begun
    uint32_t left;        // how many of them are still to run
    uint64_t last_update; // the number of the last
} step_state;

// Called with no update running, after the render, so the updates counted have run and been drawn. With none left the
// step is over, whatever its last was to be: it was resumed, or the game has no update callback, or took it away.
static bool step_loop(void *, void *state, cog_mcp_call call) {
    step_state *step = state;
    uint64_t update = mcp_api->call_get_update(call);
    if (!step->updates) {
        double updates = mcp_api->call_get_number(call, "updates", 0);
        if (!(updates >= 1 && updates <= UINT32_MAX) || updates != (uint32_t)updates)
            return mcp_api->call_fail(call, "updates must be a whole number from 1 to 4294967295");
        step->updates = (uint32_t)updates;
        platform_api->loop_step(step->updates);
        // The loop adds a step to what is left of those before it, so this one's updates are the last.
        step->last_update = update + platform_api->loop_get_steps_left();
    }
    if (update >= step->last_update || !platform_api->loop_get_steps_left()) return answer_is_paused(call);
    uint64_t left = step->last_update - update;
    step->left = left < step->updates ? (uint32_t)left : step->updates;
    return false;
}

// Takes what is left of a step given up off the loop, leaving it paused and the other steps' updates to run. The loop
// takes updates off only by a resume, after which no update can start before the step, both being between two updates.
static void drop_step(void *, void *state) {
    const step_state *step = state;
    uint32_t left = platform_api->loop_get_steps_left();
    if (!step->left || !left) return;
    platform_api->loop_resume();
    platform_api->loop_step(left > step->left ? left - step->left : 0);
}

void cog_platform_mcp_register(void) {
    static const cog_mcp_parameter step_parameters[] = {
        {.name = "updates",
         .type = COG_MCP_NUMBER,
         .description = "How many updates to run, 1 or more. At 60 a second about 1800 fit in one call; one that takes "
                        "longer than 30 seconds is given up, and the rest of its updates are not run.",
         .is_required = true},
    };
    mcp_api->tool_register(&(cog_mcp_tool_desc){
        .name = "platform_pause",
        .description = "Pauses the game: it runs no more updates, so it stands still, its window still drawn. "
                       "A step under way runs to its end.",
        .call = pause_loop,
    });
    mcp_api->tool_register(&(cog_mcp_tool_desc){
        .name = "platform_step",
        .description = "Runs the game for a number of updates, one a drawn frame, and leaves it paused, pausing it "
                       "first where it runs. Answers once the last has run and been drawn, so a picture taken next "
                       "shows it.",
        .parameters = step_parameters,
        .parameter_count = 1,
        .call = step_loop,
        .cancel = drop_step,
        .state_size = sizeof(step_state),
    });
    mcp_api->tool_register(&(cog_mcp_tool_desc){
        .name = "platform_resume",
        .description = "Lets a paused game run on by itself, dropping what is left of a step.",
        .call = resume_loop,
    });
}

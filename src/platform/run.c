// cog_run and cog_test_run, the platform api's entry, outside every implementation: each gets core and platform from
// the registry, ending the process where either is missing, and calls the registered platform's run or test_run, so
// the loop is whichever platform the game composed, and a plugin wrapping platform sees each arrive (api.md, platform,
// The loop's run; architecture.md, Composition and Entry points).

#include "cog.h"
#include "core/api.h"

// The registered platform, named by call: without core, core_api_get ends the process, writing why on the console;
// without platform, a fatal log naming it does.
static const cog_platform_api *required_platform_get(const char *call) {
    (void)core_api;
    const cog_platform_api *platform = cog_platform_api_get();
    if (!platform)
        core_api->log(COG_LOG_FATAL,
                      "%s requires " COG_PLATFORM_API ", which is not registered: compose first, with "
                      "cog_plugin_register_builtins()",
                      call);
    return platform;
}

void cog_run(void) {
    required_platform_get("cog_run")->run();
}

int cog_test_run(const cog_test_desc *desc, cog_test_fn body, void *payload) {
    return required_platform_get("cog_test_run")->test_run(desc, body, payload);
}

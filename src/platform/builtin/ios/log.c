// iOS's log: core_api->log's lines written to the unified log, for Xcode and Console.app, under cog's subsystem, each level at
// its type (api.md, Logging). core's log.c writes them to stderr too.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "core/api.h"

#include <dispatch/dispatch.h>
#include <os/log.h>

// cog's level the game sees by default, INFO, is the type the unified log shows by default, and so is WARN, which the
// line's prefix tells apart.
static const os_log_type_t types[] = {
    [COG_LOG_TRACE] = OS_LOG_TYPE_DEBUG,   [COG_LOG_DEBUG] = OS_LOG_TYPE_DEBUG, [COG_LOG_INFO] = OS_LOG_TYPE_DEFAULT,
    [COG_LOG_WARN] = OS_LOG_TYPE_DEFAULT,  [COG_LOG_ERROR] = OS_LOG_TYPE_ERROR, [COG_LOG_FATAL] = OS_LOG_TYPE_FAULT,
};

static os_log_t cog_os_log;

static void make_log(void *) {
    cog_os_log = os_log_create("com.dvoyni.cog", "cog");
}

void cog_ios_log_write(cog_log_level level, const char *line) {
    static dispatch_once_t once;
    dispatch_once_f(&once, nullptr, make_log);
    os_log_with_type(cog_os_log, types[level], "%{public}s", line);
}

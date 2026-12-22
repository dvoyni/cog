// Platform info and the language, shared by every system: the strings' storage and the locale tag's form over each
// system's cog_system_read_info, with the GPU fields from gfx's api (api.md, Platform info and locale; architecture.md,
// Platform info and device; base.h). The system's answers are read once, at the first platform_api->get_platform_info
// or locale_api->get_language, and kept for good, so the strings one call gives stay valid and unchanged whatever
// thread calls next.

#include "platform/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <string.h>

static struct {
    cog_mutex lock; // guards reading the system's answers
    bool read;
    cog_system_info system;
} info;

void cog_locale_make_tag(char *locale) {
    locale[strcspn(locale, ".@")] = '\0';
    if (!strcmp(locale, "C") || !strcmp(locale, "POSIX")) locale[0] = '\0';
    for (char *c = locale; *c; c++)
        if (*c == '_') *c = '-';
}

// From any thread: what the system tells of itself, its locale as a tag, read at the first call and kept for good.
static const cog_system_info *system_info_get(void) {
    core_api->mutex_lock(&info.lock);
    if (!info.read) {
        cog_system_read_info(&info.system);
        cog_locale_make_tag(info.system.locale);
        info.read = true;
    }
    core_api->mutex_unlock(&info.lock);
    return &info.system;
}

// The platform built for.
#if defined(__wasm__)
constexpr cog_platform platform = COG_PLATFORM_WEB;
#elif defined(_WIN32)
constexpr cog_platform platform = COG_PLATFORM_WINDOWS;
#elif defined(__ANDROID__)
constexpr cog_platform platform = COG_PLATFORM_ANDROID;
#elif TARGET_OS_IOS
constexpr cog_platform platform = COG_PLATFORM_IOS;
#elif TARGET_OS_OSX
constexpr cog_platform platform = COG_PLATFORM_MACOS;
#else
constexpr cog_platform platform = COG_PLATFORM_LINUX;
#endif

cog_platform_info platform_get_platform_info(void) {
    const cog_system_info *system = system_info_get();
    const cog_gfx_api *gfx = cog_loop_gfx_get(); // "" for the GPU without gfx
    return (cog_platform_info){
        .platform = platform,
        .os_name = system->os_name,
        .os_version = system->os_version,
        .device_vendor = system->device_vendor,
        .device_name = system->device_name,
        .cpu_name = system->cpu_name,
        .cpu_cores = system->cpu_cores,
        .gpu_vendor = gfx ? gfx->adapter_vendor() : "",
        .gpu_name = gfx ? gfx->adapter_name() : "",
        .ram_total = system->ram_total,
        .ram_available = cog_system_ram_available(),
    };
}

static const char *get_language(void) {
    return system_info_get()->locale;
}

// ---- The language's api, builtin's and headless's alike

static const cog_locale_api locale_functions = {
    .get_language = get_language,
};

// platform's language, in the place of whatever is there.
static void *construct_locale_api(void *, const void *, uint32_t *out_version) {
    *out_version = COG_LOCALE_API_VERSION;
    return (void *)&locale_functions;
}

void cog_platform_register_locale(void) {
    cog_api_register(COG_LOCALE_API, construct_locale_api, nullptr);
}

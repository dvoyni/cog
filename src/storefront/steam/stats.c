// Achievements and stats on Steam, and when they upload (architecture.md, Steam). Setting one changes only Steam's
// memory in the process; an upload sends all that is there, and shows a new achievement's popup.

#include "storefront/steam/steam.h"
#include "cog.h"
#include "core/api.h"

static constexpr double upload_interval = 60;   // seconds

// Read and written with Steam's mutex held.
static bool has_changes;          // what is set and not uploaded yet
static double next_upload_time;   // by core's clock, what changes wait for; an unlock makes it 0, to wait for nothing

// Fails call and returns false unless name is one.
static bool check_name(const char *call, const char *name) {
    if (name && *name) return true;
    core_api->fail_at_call(call, "name is %s", name ? "empty" : "NULL");
    return false;
}

void cog_steam_unlock_achievement(const char *name) {
    static const char call[] = "storefront_api->unlock_achievement";
    if (!check_name(call, name) || !cog_steam.is_open) return;
    cog_steam_lock();
    bool is_unlocked = false;
    bool is_known = cog_steam.SteamAPI_ISteamUserStats_GetAchievement(cog_steam.user_stats, name, &is_unlocked);
    bool is_new = !(is_known && is_unlocked);
    bool is_refused = is_new && !cog_steam.SteamAPI_ISteamUserStats_SetAchievement(cog_steam.user_stats, name);
    if (is_new && !is_refused) {
        has_changes = true;
        next_upload_time = 0;
    }
    cog_steam_unlock();
    if (is_refused) core_api->fail_later("%s: Steam refuses the achievement \"%s\"", call, name);
}

void cog_steam_set_stat(const char *name, int32_t value) {
    static const char call[] = "storefront_api->set_stat";
    if (!check_name(call, name) || !cog_steam.is_open) return;
    cog_steam_lock();
    int32_t current = 0;
    bool is_known = cog_steam.SteamAPI_ISteamUserStats_GetStatInt32(cog_steam.user_stats, name, &current);
    bool is_new = !(is_known && current == value);
    bool is_refused = is_new && !cog_steam.SteamAPI_ISteamUserStats_SetStatInt32(cog_steam.user_stats, name, value);
    if (is_new && !is_refused) has_changes = true;
    cog_steam_unlock();
    if (is_refused) core_api->fail_later("%s: Steam refuses the stat \"%s\"", call, name);
}

void cog_steam_upload_changes(bool is_last) {
    cog_steam_lock();
    double now = core_api->get_time();
    bool is_due = has_changes && (is_last || now >= next_upload_time);
    if (is_due) {
        has_changes = !cog_steam.SteamAPI_ISteamUserStats_StoreStats(cog_steam.user_stats);
        next_upload_time = now + upload_interval;
    }
    bool has_failed = is_due && has_changes;
    cog_steam_unlock();
    if (has_failed) core_api->log(COG_LOG_WARN, "storefront: Steam did not take an upload of achievements and stats");
}

// Steam's plugin's own header (architecture.md, Steam): Steam's library, loaded at run time, and what the plugin's
// files share of it. Valve's headers may not be in the repository, so what is called of Steam is declared here, in
// cog's own words: the C functions SDK 1.65's library exports, each under its exported name.

#ifndef COG_STEAM_H
#define COG_STEAM_H

#include "cog.h"

// Each function the plugin calls, X(result, name, parameters). All are required: a library lacking one counts as Steam
// missing. A method takes its interface first.
#define COG_STEAM_FUNCTIONS(X)                                                                                         \
    X(bool, SteamAPI_IsSteamRunning, (void))                                                                           \
    X(bool, SteamAPI_RestartAppIfNecessary, (uint32_t app_id))                                                         \
    X(int, SteamAPI_InitFlat, (char *message)) /* 0 once open, else why not in message, of cog_steam_message_size */   \
    X(void, SteamAPI_RunCallbacks, (void))                                                                             \
    X(const char *, SteamAPI_ISteamApps_GetCurrentGameLanguage, (void *apps))                                          \
    X(const char *, SteamAPI_ISteamFriends_GetPersonaName, (void *friends))                                            \
    X(bool, SteamAPI_ISteamUtils_ShowFloatingGamepadTextInput,                                                         \
      (void *utils, int mode, int x, int y, int w, int h)) /* the field, in window pixels */                           \
    X(bool, SteamAPI_ISteamUtils_DismissFloatingGamepadTextInput, (void *utils))                                       \
    X(bool, SteamAPI_ISteamUserStats_GetAchievement, (void *user_stats, const char *name, bool *is_unlocked))          \
    X(bool, SteamAPI_ISteamUserStats_GetStatInt32, (void *user_stats, const char *name, int32_t *value))               \
    X(bool, SteamAPI_ISteamUserStats_SetAchievement, (void *user_stats, const char *name))                             \
    X(bool, SteamAPI_ISteamUserStats_SetStatInt32, (void *user_stats, const char *name, int32_t value))                \
    X(bool, SteamAPI_ISteamUserStats_StoreStats, (void *user_stats))

// Each interface the plugin calls methods of, X(field, accessor), got as Steam opens. The accessor's name carries the
// interface's version, which each SDK's library exports one of.
#define COG_STEAM_INTERFACES(X)                                                                                        \
    X(apps, SteamAPI_SteamApps_v009)                                                                                   \
    X(friends, SteamAPI_SteamFriends_v018)                                                                             \
    X(utils, SteamAPI_SteamUtils_v011)                                                                                 \
    X(user_stats, SteamAPI_SteamUserStats_v013)

static constexpr size_t cog_steam_message_size = 1024;

// The process's Steam, written as the plugin registers. Its functions and interfaces are there only where is_open is
// set, and are called only between cog_steam_lock and cog_steam_unlock.
typedef struct cog_steam_client {
    bool is_open;   // false: Steam is missing
#define COG_STEAM_DECLARE_FUNCTION(result, name, parameters) result(*name) parameters;
#define COG_STEAM_DECLARE_INTERFACE(field, accessor)                                                                   \
    void *(*accessor)(void);                                                                                           \
    void *field;
    COG_STEAM_FUNCTIONS(COG_STEAM_DECLARE_FUNCTION)
    COG_STEAM_INTERFACES(COG_STEAM_DECLARE_INTERFACE)
#undef COG_STEAM_DECLARE_FUNCTION
#undef COG_STEAM_DECLARE_INTERFACE
} cog_steam_client;

extern cog_steam_client cog_steam;

// Held round every call into Steam, since Valve does not say that they may overlap.
void cog_steam_lock(void);
void cog_steam_unlock(void);

// Loads Steam's library and opens Steam, setting cog_steam.is_open, or logs the one warning why it is missing. Where
// Steam starts the game again through itself, logs so and ends the process.
void cog_steam_open(uint32_t app_id);

// Puts the language picked in Steam in the place of the system's, unless cog has no tag for it. Steam is open.
void cog_steam_register_locale(void);

// Wraps the text input registered, so that each request for it asks for Steam's keyboard too. Steam is open.
void cog_steam_register_text_input(void);

// Shows or dismisses Steam's keyboard, as the last request since the previous frame asked. Called each frame.
void cog_steam_update_keyboard(void);

// Uploads the unlocks and stats Steam has not had yet, if it is time to, or whatever the time where is_last. A failure
// is logged. Steam is open.
void cog_steam_upload_changes(bool is_last);

// The storefront api's functions, whether Steam is open or missing: stats.c's and store_page.c's.
void cog_steam_unlock_achievement(const char *name);
void cog_steam_set_stat(const char *name, int32_t value);
bool cog_steam_has_store_page(void);
void cog_steam_open_store_page(const char *id);

#endif

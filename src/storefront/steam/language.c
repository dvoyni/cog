// The language picked in Steam, in the place of the system's (architecture.md, Steam).

#include "storefront/steam/steam.h"
#include "cog.h"

#include <string.h>

// Steam's codes for its languages, and their tags.
static const struct { const char *code, *tag; } languages[] = {
    {"arabic", "ar"},         {"brazilian", "pt-BR"},   {"bulgarian", "bg"},      {"czech", "cs"},
    {"danish", "da"},         {"dutch", "nl"},          {"english", "en"},        {"finnish", "fi"},
    {"french", "fr"},         {"german", "de"},         {"greek", "el"},          {"hungarian", "hu"},
    {"indonesian", "id"},     {"italian", "it"},        {"japanese", "ja"},       {"koreana", "ko"},
    {"latam", "es-419"},      {"malay", "ms"},          {"norwegian", "no"},      {"polish", "pl"},
    {"portuguese", "pt"},     {"romanian", "ro"},       {"russian", "ru"},        {"schinese", "zh-Hans"},
    {"spanish", "es"},        {"swedish", "sv"},        {"tchinese", "zh-Hant"},  {"thai", "th"},
    {"turkish", "tr"},        {"ukrainian", "uk"},      {"vietnamese", "vi"},
};

static const char *language;

static const char *get_language(void) {
    return language;
}

static const cog_locale_api api = {
    .get_language = get_language,
};

static void *construct_api(void *, const void *, uint32_t *out_version) {
    *out_version = COG_LOCALE_API_VERSION;
    return (void *)&api;
}

void cog_steam_register_locale(void) {
    cog_steam_lock();
    const char *code = cog_steam.SteamAPI_ISteamApps_GetCurrentGameLanguage(cog_steam.apps);
    for (size_t i = 0; i < sizeof languages / sizeof *languages; i++)
        if (strcmp(languages[i].code, code) == 0) language = languages[i].tag;
    cog_steam_unlock();
    // With no tag, the api there stays, so the game has the system's language.
    if (language) cog_api_register(COG_LOCALE_API, construct_api, nullptr);
}

// String tables, the files they are loaded from, the chosen language, and a translation by its key (architecture.md,
// Localization).
//
// One lock guards it all. Each table is a hash map from a language and a string key to a text, and the tables are a
// list, the latest place first, which a get looks through until one has the key. A table's strings are in an arena of
// its own, freed with it alone, so a text a later insert replaced stays where it was for whoever holds it. Languages
// are kept once each, for good, so that two tags of one language are one pointer. Failures are logged, and core's
// resource calls made, with the lock given up, since they may call back in, all but the reads of an id's state, which
// call nothing.
//
// A file's place is taken as its load is asked for, and kept for good beside its id, since its table comes later. Its
// table is hidden until its id is READY, and whole from then on: what a reload inserts again is dropped. A second
// lock is held while an insert asks core whether res holds a table and makes it, so that of several first inserts at
// once one alone makes it. The list cannot tell that: core lets a table go before it destroys it, and the file may be
// loaded again meanwhile. core logs a make it refuses with that lock held, so a log sink may get translations but
// insert none.

#include "core/api.h"
#include "localization/builtin/localization.h"

#include <inttypes.h>
#include <string.h>

// The size of the blocks a table's strings are in.
constexpr size_t arena_block_size = 4096;

typedef struct language_tag {
    struct language_tag *next;
    char text[]; // as it was first written
} language_tag;

typedef struct translation {
    const language_tag *language;
    const char *key; // NULL for an empty slot
    const char *text;
} translation;

// A file load_translations was asked for.
typedef struct strings_file {
    struct strings_file *next;
    const char *id; // core's own copy, there for good
    uint64_t res;
    uint64_t place; // its latest load's
} strings_file;

typedef struct string_table {
    uint64_t res;
    const char *id;               // its file's, core's own copy; NULL for one made in code
    bool is_whole;                // its file was READY, so it shows and takes no more
    uint64_t place;               // the later wins
    struct string_table *earlier; // the table in the place before it
    cog_arena *arena;             // its keys and texts; NULL until the first
    translation *translations;    // open addressing, a power of 2 long
    uint32_t count, capacity;
} string_table;

static struct {
    cog_mutex making; // held around lock, never inside it
    cog_mutex lock;
    language_tag *languages;
    strings_file *files;
    uint64_t last_place;
    string_table *latest;
    string_table missing;         // the keys logged as missing, each with no text
    string_table wrong_texts;     // the texts format logged, as keys of no language, each with no text
    const language_tag *language; // the chosen one; NULL for none
    char *chosen_tag;             // as the game wrote it; NULL until it chose one
} state;

// ASCII's lower case, which tags are written in, whatever the C locale is.
static char lower_letter(char c) {
    return c >= 'A' && c <= 'Z' ? (char)(c + ('a' - 'A')) : c;
}

static bool is_same_tag(const char *a, const char *b) {
    while (*a && lower_letter(*a) == lower_letter(*b)) a++, b++;
    return lower_letter(*a) == lower_letter(*b);
}

// The one language_tag of tag's language, made on its first use. Under the lock.
static const language_tag *intern_language(const char *tag) {
    for (const language_tag *language = state.languages; language; language = language->next)
        if (is_same_tag(language->text, tag)) return language;
    size_t size = strlen(tag) + 1;
    language_tag *language = core_api->alloc(sizeof *language + size);
    language->next = state.languages;
    memcpy(language->text, tag, size);
    return state.languages = language;
}

// 32-bit FNV-1a.
static uint32_t hash_key(const char *key) {
    uint32_t hash = 0x811c9dc5;
    for (const unsigned char *byte = (const unsigned char *)key; *byte; byte++) hash = (hash ^ *byte) * 0x01000193;
    return hash;
}

// The slot of table where the key, whose hash is given, is for language, or where it would go. Under the lock, table
// having an empty slot.
static translation *find_slot(const string_table *table, const language_tag *language, const char *key, uint32_t hash) {
    // The languages of one key start apart; an allocation's lowest 4 bits tell nothing.
    uint32_t i = hash ^ (uint32_t)((uintptr_t)language >> 4);
    for (;; i++) {
        translation *slot = &table->translations[i & (table->capacity - 1)];
        if (!slot->key || (slot->language == language && strcmp(slot->key, key) == 0)) return slot;
    }
}

// The key's text in table, "" for an empty one, or NULL where it has none. Under the lock.
static const char *find_text(const string_table *table, const language_tag *language, const char *key, uint32_t hash) {
    return table->capacity ? find_slot(table, language, key, hash)->text : nullptr;
}

// Keeps table at most three quarters full with one more. Under the lock.
static void grow_table(string_table *table) {
    if ((table->count + 1) * 4 <= table->capacity * 3) return;
    string_table grown = *table;
    grown.capacity = table->capacity ? table->capacity * 2 : 16;
    grown.translations = core_api->alloc_zero(grown.capacity * sizeof *grown.translations);
    for (uint32_t i = 0; i < table->capacity; i++) {
        const translation *old = &table->translations[i];
        if (old->key) *find_slot(&grown, old->language, old->key, hash_key(old->key)) = *old;
    }
    core_api->free(table->translations);
    *table = grown;
}

// A copy of text in table's arena.
static const char *copy_text(string_table *table, const char *text) {
    if (!table->arena) table->arena = core_api->arena_create(arena_block_size);
    size_t size = strlen(text) + 1;
    return memcpy(core_api->arena_alloc(table->arena, size, 1), text, size);
}

// Puts the key's text into table, in place of what it had. Under the lock.
static void put_text(string_table *table, const language_tag *language, const char *key, uint32_t hash,
                     const char *text) {
    grow_table(table);
    translation *slot = find_slot(table, language, key, hash);
    if (!slot->key) {
        *slot = (translation){.language = language, .key = copy_text(table, key)};
        table->count++;
    }
    slot->text = copy_text(table, text);
}

// The table in the handle res, or NULL. Under the lock.
static string_table *find_table(uint64_t res) {
    string_table *table = state.latest;
    while (table && table->res != res) table = table->earlier;
    return table;
}

// Takes table out of the list, if it is there. Under the lock.
static void unlist_table(const string_table *table) {
    string_table **link = &state.latest;
    while (*link && *link != table) link = &(*link)->earlier;
    if (*link) *link = table->earlier;
}

// The file in the handle res, or NULL where load_translations never named it. Under the lock.
static strings_file *find_file(uint64_t res) {
    strings_file *file = state.files;
    while (file && file->res != res) file = file->next;
    return file;
}

// Whether table is a file's and all of it is there, as it is from the first time its id is READY. Under the lock.
static bool has_whole_file(string_table *table) {
    if (table->id && !table->is_whole) table->is_whole = core_api->get_resource_state(table->id) == COG_RESOURCE_READY;
    return table->is_whole;
}

// Whether a file load_translations was asked for is still loading. Under the lock.
static bool is_loading(void) {
    for (const strings_file *file = state.files; file; file = file->next)
        if (core_api->get_resource_state(file->id) == COG_RESOURCE_PENDING) return true;
    return false;
}

// What core calls for a table destroyed, refused by resource_put, or put for a load already dropped.
static void destroy_table(void *object) {
    string_table *table = object;
    core_api->mutex_lock(&state.lock);
    unlist_table(table);
    core_api->mutex_unlock(&state.lock);
    core_api->arena_destroy(table->arena);
    core_api->free(table->translations);
    core_api->free(table);
}

static const cog_resource_type table_type = {.name = "string table", .destroy = destroy_table};

void localization_load_translations(const char *file) {
    if (!file) {
        core_api->fail_at_call("localization_api->load_translations", "file is NULL");
        return;
    }
    uint64_t res = core_api->resource_id(file).id;
    core_api->mutex_lock(&state.lock);
    // One loading or loaded keeps its place.
    if (core_api->get_resource_state(file) == COG_RESOURCE_FAILED) {
        strings_file *found = find_file(res);
        if (!found) {
            found = core_api->alloc(sizeof *found);
            *found = (strings_file){.next = state.files, .id = core_api->resource_id_of(res), .res = res};
            state.files = found;
        }
        found->place = ++state.last_place;
    }
    core_api->mutex_unlock(&state.lock);
    core_api->resources_load(&file, 1);
}

// Makes the table in res, in the list before core has it, since core may destroy it at once. Under state.making.
static void make_table(cog_resource res, const char *call) {
    string_table *made = core_api->alloc_zero(sizeof *made);
    made->res = res.id;
    made->id = core_api->resource_id_of(res.id);
    core_api->mutex_lock(&state.lock);
    // One core let go of and has yet to destroy.
    string_table *stale = find_table(res.id);
    if (stale) unlist_table(stale);
    const strings_file *file = find_file(res.id);
    made->place = file ? file->place : ++state.last_place;
    string_table **link = &state.latest;
    while (*link && (*link)->place > made->place) link = &(*link)->earlier;
    made->earlier = *link;
    *link = made;
    core_api->mutex_unlock(&state.lock);
    core_api->resource_put(res, &table_type, made, COG_RESOURCE_READY, call);
}

void localization_table_insert(cog_resource res, const char *language, const cog_translation *entries, uint32_t count) {
    static const char call[] = "localization_api->table_insert";
    if (!language || (!entries && count)) {
        core_api->fail_at_call(call, "%s is NULL", language ? "entries" : "language");
        return;
    }
    for (uint32_t i = 0; i < count; i++) {
        if (entries[i].key && entries[i].text) continue;
        core_api->fail_at_call(call, "entries[%" PRIu32 "].%s is NULL", i, entries[i].key ? "text" : "key");
        return;
    }
    core_api->mutex_lock(&state.making);
    const void *held = core_api->resource_object(res.id, &table_type, nullptr, nullptr, nullptr);
    if (!held) make_table(res, call);
    // The first insert of a reload tells core that the table was created again.
    bool is_reload = held && core_api->resource_keep(res.id, held);
    core_api->mutex_unlock(&state.making);
    core_api->mutex_lock(&state.lock);
    // None where core refused or dropped it, its id unloaded or failed meanwhile.
    string_table *table = find_table(res.id);
    if (table && is_reload) table->is_whole = true;
    if (table && count && !has_whole_file(table)) {
        const language_tag *tag = intern_language(language);
        for (uint32_t i = 0; i < count; i++)
            put_text(table, tag, entries[i].key, hash_key(entries[i].key), entries[i].text);
    }
    core_api->mutex_unlock(&state.lock);
}

void localization_table_destroy(cog_resource res) {
    core_api->resource_destroy(res.id, &table_type, "localization_api->table_destroy");
}

void localization_set_language(const char *language) {
    if (!language) {
        core_api->fail_at_call("localization_api->set_language", "language is NULL");
        return;
    }
    size_t size = strlen(language) + 1;
    char *tag = memcpy(core_api->alloc(size), language, size);
    core_api->mutex_lock(&state.lock);
    char *previous = state.chosen_tag;
    state.chosen_tag = tag;
    state.language = *tag ? intern_language(tag) : nullptr;
    core_api->mutex_unlock(&state.lock);
    core_api->free(previous);
}

const char *localization_get_language(void) {
    core_api->mutex_lock(&state.lock);
    const char *tag = state.chosen_tag;
    core_api->mutex_unlock(&state.lock);
    return tag ? tag : "";
}

const char *localization_get_lasting_language(void) {
    core_api->mutex_lock(&state.lock);
    const language_tag *language = state.language;
    core_api->mutex_unlock(&state.lock);
    return language ? language->text : "";
}

bool localization_remember_wrong_text(const char *text) {
    uint32_t hash = hash_key(text);
    core_api->mutex_lock(&state.lock);
    bool is_new = !find_text(&state.wrong_texts, nullptr, text, hash);
    if (is_new) put_text(&state.wrong_texts, nullptr, text, hash, "");
    core_api->mutex_unlock(&state.lock);
    return is_new;
}

const char *localization_get(const char *key) {
    if (!key) {
        core_api->fail_at_call("localization_api->get", "key is NULL");
        return "";
    }
    uint32_t hash = hash_key(key);
    const char *text = nullptr;
    core_api->mutex_lock(&state.lock);
    const language_tag *language = state.language;
    if (language)
        for (string_table *table = state.latest; table && (!text || !*text); table = table->earlier)
            if (!table->id || has_whole_file(table)) text = find_text(table, language, key, hash);
    bool found = text && *text;
    bool logs = !found && !find_text(&state.missing, language, key, hash) && !is_loading();
    if (logs) put_text(&state.missing, language, key, hash, "");
    core_api->mutex_unlock(&state.lock);
    if (logs && language) core_api->fail_later("\"%s\": no translation in \"%s\"", key, language->text);
    if (logs && !language) core_api->fail_later("\"%s\": no translation, since no language is chosen", key);
    return found ? text : key;
}

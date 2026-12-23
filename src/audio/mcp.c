// audio's tool for agents, audio_voices: what plays and what ended lately (architecture.md, MCP: cog's tools). It
// reaches audio through its api alone, and is linked only into a game that calls cog_audio_mcp_register. audio keeps no
// list of voices that ended, so the tool keeps its own, looking at what plays once a frame.

#include "audio/api.h"
#include "mcp/api.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

constexpr uint32_t most_ended = 32;

// A voice from the look that first saw it play until it has ended.
typedef struct heard_voice {
    cog_voice voice;
    cog_voice_info info; // as last seen
    const char *file;    // NULL for a sound the game made from memory
    float length;        // in seconds, kept here since an ended voice's sound may be destroyed; 0 while it loads
    uint64_t began_update, ended_update;
    bool is_playing;       // seen so by the look under way
} heard_voice;

static struct {
    cog_voice *voices; // room for those audio gives
    uint32_t voice_capacity;
    heard_voice *playing_voices; // in the order they began
    uint32_t playing_count, playing_capacity;
    heard_voice ended_voices[most_ended]; // the latest last
    uint32_t ended_count;
} heard;

static void add_ended(const heard_voice *voice, uint64_t update) {
    if (heard.ended_count == most_ended)
        memmove(heard.ended_voices, heard.ended_voices + 1, --heard.ended_count * sizeof *heard.ended_voices);
    heard_voice *ended = &heard.ended_voices[heard.ended_count++];
    *ended = *voice;
    ended->ended_update = update;
}

// What is kept of voice, which plays as info says, made where it was not seen playing before.
static heard_voice *find_or_add_playing(cog_voice voice, const cog_voice_info *info, uint64_t update) {
    for (uint32_t i = 0; i < heard.playing_count; i++) {
        heard_voice *known = &heard.playing_voices[i];
        if (known->voice.id != voice.id) continue;
        // Back from where it was with no loop, it was played again.
        if (info->is_looping || info->place >= known->info.place) return known;
        break;
    }
    if (heard.playing_count == heard.playing_capacity) {
        heard.playing_capacity = heard.playing_capacity ? heard.playing_capacity * 2 : 16;
        heard.playing_voices =
            core_api->realloc(heard.playing_voices, heard.playing_capacity * sizeof *heard.playing_voices);
    }
    heard_voice *added = &heard.playing_voices[heard.playing_count++];
    *added = (heard_voice){.voice = voice, .file = core_api->resource_id_of(info->sound.id), .began_update = update};
    return added;
}

static uint32_t list_voices(void) {
    uint32_t count;
    // Another thread may play more between two calls.
    while ((count = audio_api->get_voices(heard.voices, heard.voice_capacity)) > heard.voice_capacity) {
        heard.voices = core_api->realloc(heard.voices, count * sizeof *heard.voices);
        heard.voice_capacity = count;
    }
    return count;
}

// Takes up what plays now, and moves what no longer does to the ended.
static void look(uint64_t update) {
    uint32_t count = list_voices();
    for (uint32_t i = 0; i < count; i++) {
        cog_voice_info info;
        if (!audio_api->voice_get_info(heard.voices[i], &info) || !info.is_playing) continue;
        heard_voice *voice = find_or_add_playing(heard.voices[i], &info, update);
        voice->info = info;
        voice->is_playing = true;
        if (!voice->length) voice->length = audio_api->sound_get_duration(info.sound);
    }
    uint32_t kept_count = 0;
    for (uint32_t i = 0; i < heard.playing_count; i++) {
        heard_voice *voice = &heard.playing_voices[i];
        if (!voice->is_playing) {
            add_ended(voice, update);
            continue;
        }
        voice->is_playing = false;
        heard.playing_voices[kept_count++] = *voice;
    }
    heard.playing_count = kept_count;
}

static void look_each_frame(void *, uint64_t updates) {
    look(updates);
}

static void forget(void *) {
    core_api->free(heard.voices);
    core_api->free(heard.playing_voices);
    memset(&heard, 0, sizeof heard);
}

// Writes an id as cog's log does.
static void write_id(cog_mcp_call call, const char *name, uint64_t id) {
    char text[24];
    snprintf(text, sizeof text, "0x%016" PRIx64, id);
    mcp_api->call_write_string(call, name, text);
}

// Writes value to a thousandth, since the digits a float has past that tell an agent nothing.
static void write_rounded(cog_mcp_call call, const char *name, float value) {
    mcp_api->call_write_number(call, name, round((double)value * 1000) / 1000);
}

// Begins voice's object with what one that plays and one that ended both have.
static void begin_voice(cog_mcp_call call, const heard_voice *voice) {
    mcp_api->call_begin_object(call, nullptr);
    write_id(call, "voice", voice->voice.id);
    if (voice->file) mcp_api->call_write_string(call, "file", voice->file);
    write_rounded(call, "length", voice->length);
    write_rounded(call, "volume", voice->info.volume);
    if (voice->info.bus.id) write_id(call, "bus", voice->info.bus.id);
    else mcp_api->call_write_string(call, "bus", "master");
    mcp_api->call_write_bool(call, "is_looping", voice->info.is_looping);
}

static bool answer_voices(void *, void *, cog_mcp_call call) {
    // The tool's look of this frame comes after MCP's calls.
    look(mcp_api->call_get_update(call));
    mcp_api->call_write_bool(call, "has_output", audio_api->has_output());
    mcp_api->call_begin_list(call, "playing");
    for (uint32_t i = 0; i < heard.playing_count; i++) {
        const heard_voice *voice = &heard.playing_voices[i];
        begin_voice(call, voice);
        write_rounded(call, "position", voice->info.place);
        mcp_api->call_write_bool(call, "is_paused", voice->info.is_paused);
        mcp_api->call_end_object(call);
    }
    mcp_api->call_end_list(call);
    mcp_api->call_begin_list(call, "ended");
    for (uint32_t i = heard.ended_count; i-- > 0;) {
        const heard_voice *voice = &heard.ended_voices[i];
        begin_voice(call, voice);
        mcp_api->call_write_number(call, "began_update", (double)voice->began_update);
        mcp_api->call_write_number(call, "ended_update", (double)voice->ended_update);
        mcp_api->call_end_object(call);
    }
    mcp_api->call_end_list(call);
    return true;
}

void cog_audio_mcp_register(void) {
    mcp_api->tool_register(&(cog_mcp_tool_desc){
        .name = "audio_voices",
        .description =
            "Tells what the player hears: the sounds playing now, and the last 32 that ended. playing, in the order "
            "they began, has for each: voice, its id; file, left out for a sound the game made itself; length and "
            "position in seconds, length being 0 while the file loads; volume, its own, before its bus's; bus, the "
            "group it is mixed in; is_looping; and is_paused, by itself or with its bus, so silent for now. ended, the "
            "latest first, has the updates it began and ended at, began_update and ended_update, in place of position "
            "and is_paused: compare them with the update of an earlier answer to tell what was heard since. A sound "
            "shorter than a frame may be missing from both. While the game is paused every sound holds its position, "
            "and one just played waits at 0 until the game steps or resumes. has_output is false where there is no "
            "device to play on, so nothing is heard though sounds are listed; until the first sound plays it is "
            "true, not yet known.",
        .call = answer_voices,
        .is_read_only = true,
    });
    static const cog_plugin_lifetime lifetime = {.between_updates = look_each_frame, .shutdown = forget};
    cog_plugin_register_lifetime(&lifetime, nullptr);
}

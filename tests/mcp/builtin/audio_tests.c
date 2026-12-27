// audio_voices, called by the tests' own client in a game on headless: what plays, where a step leaves it, and what
// ended and when (architecture.md, MCP: cog's tools, and Testing).

#define _DEFAULT_SOURCE // the sockets', under -std=c23

#include "cog.h"
#include "test.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#if !defined(__wasm__)

#include "audio/sounds.h"
#include "mcp/builtin/calls.h"
#include "mcp/game.h"

// ---- the game: a door that sounds for 6 updates, from a file, and music of 1 s, made in memory

constexpr uint32_t update_frames = rate / 60;

static cog_bytes make_silence(uint32_t updates) {
    static float samples[60 * update_frames];
    return wav_of(samples, updates * update_frames, 1);
}

static void load_door(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool) {
    audio_api->sound_create(res, make_silence(6), nullptr);
}

static void register_audio(void) {
    cog_audio_headless_register();
    cog_decoder_register_wav();
    test_get_apis();
    core_api->loader_register("door.wav", 0, load_door, nullptr);
    cog_audio_mcp_register();
}

static void update_nothing(void *) {}

// ---- its answers

static client agent;
static char answer[sizeof agent.body];
static cog_mcp_text playing, ended; // the lists of the last answer

static void ask_for_voices(void) {
    static const char body[] = CALL("\"name\":\"audio_voices\"");
    bool has_failed;
    CHECK_EQ_INT(200, post(&agent, HOST, body, sizeof body - 1));
    snprintf(answer, sizeof answer, "%s", read_result(&agent, &has_failed));
    CHECK(!has_failed);
    cog_mcp_text object = {};
    CHECK(!cog_mcp_json_read((cog_mcp_text){answer, strlen(answer)}, &object));
    playing = cog_mcp_json_get_field(object, "playing");
    ended = cog_mcp_json_get_field(object, "ended");
}

static double read_number(const char *text, const char *name) {
    char field[32];
    double number = -1;
    snprintf(field, sizeof field, "\"%s\":", name);
    const char *at = strstr(text, field);
    if (at) sscanf(at + strlen(field), "%lf", &number);
    return number;
}

static uint32_t count_items(cog_mcp_text list) {
    cog_mcp_text name, item;
    uint32_t count = 0;
    while (cog_mcp_json_take_next(&list, &name, &item)) count++;
    return count;
}

// Fails unless list begins with voice's object, what follows its id beginning as rest says.
static void check_first(cog_mcp_text list, cog_voice voice, const char *rest) {
    char expected[256];
    snprintf(expected, sizeof expected, "[{\"voice\":\"0x%016" PRIx64 "\",%s", voice.id, rest);
    CHECK(list.ptr && strncmp(list.ptr, expected, strlen(expected)) == 0);
}

static void step(uint32_t times) {
    for (uint32_t i = 0; i < times; i++) CHECK(platform_api->test_step());
}

TEST_WITH_TOOLS(audio_voices_tells_what_plays_where_a_step_left_it_and_what_ended_when, register_audio) {
    CHECK(open_client(&agent, port));
    platform_api->on_update(update_nothing, nullptr);
    ask_for_voices();
    CHECK(strstr(answer, "{\"has_output\":false,\"playing\":[],\"ended\":[],\"update\":"));
    cog_sound door = audio_api->sound_get("door.wav"), music = decoded_from(make_silence(60));
    settle(door);

    // Played while the game is paused, it waits at its start; a step moves it on by the step, where it stays.
    platform_api->loop_pause();
    step(1);
    cog_bus bus = audio_api->bus_create((cog_bus){});
    cog_voice song = audio_api->sound_play(music, &(cog_voice_desc){.loop = true, .volume = 0.5f, .bus = bus});
    char expected[128];
    snprintf(expected, sizeof expected,
             "\"length\":1,\"volume\":0.5,\"bus\":\"0x%016" PRIx64 "\",\"is_looping\":true,\"position\":0,"
             "\"is_paused\":false}],\"ended\":[]",
             bus.id);
    ask_for_voices();
    check_first(playing, song, expected);
    platform_api->loop_step(3);
    step(5);
    for (int i = 0; i < 2; i++) {
        ask_for_voices();
        CHECK(strstr(playing.ptr, "\"position\":0.05,"));
    }
    platform_api->loop_resume();

    // A sound begun and ended between two calls.
    double before = read_number(answer, "update");
    cog_voice opened = audio_api->sound_play(door, nullptr);
    step(20);
    ask_for_voices();
    CHECK_EQ_UINT(1, count_items(playing));
    check_first(ended, opened, "\"file\":\"door.wav\",\"length\":0.1,\"volume\":1,\"bus\":\"master\","
                               "\"is_looping\":false,\"began_update\":");
    double began = read_number(ended.ptr, "began_update");
    CHECK(began >= before && began <= before + 1);
    CHECK_EQ_FLOAT(began + 6, read_number(ended.ptr, "ended_update"), 1);

    // A voice of the game's own played again while it plays ends once for each play, and a voice whose sound is
    // destroyed ends with what was known of it.
    cog_voice kept = audio_api->voice_create(door, nullptr);
    for (int i = 0; i < 2; i++) {
        audio_api->voice_play(kept);
        step(3);
    }
    platform_api->loop_pause(); // so that it plays on whenever the call comes
    audio_api->sound_destroy(music);
    ask_for_voices();
    CHECK_EQ_UINT(1, count_items(playing));
    check_first(playing, kept, "\"file\":\"door.wav\"");
    CHECK_EQ_UINT(3, count_items(ended));
    check_first(ended, song, "\"length\":1,");
    platform_api->loop_resume();

    // The last 32, the latest first.
    cog_voice last = {};
    for (int i = 0; i < 40; i++) last = audio_api->sound_play(door, nullptr);
    step(20);
    ask_for_voices();
    CHECK_EQ_UINT(0, count_items(playing));
    CHECK_EQ_UINT(32, count_items(ended));
    check_first(ended, last, "\"file\":\"door.wav\"");
}

#endif

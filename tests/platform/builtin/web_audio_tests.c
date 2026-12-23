// The web's audio under the browser's autoplay rule, which audio's own program relaxes, so these run here, with it in
// force: the AudioContext opens suspended and starts at the first input giving user activation, a trusted click or a
// trusted key press but Escape, never a dispatched click; a voice started before then plays all of its second after
// it, and with the loop paused by then nothing plays until it resumes; a hidden page suspends the context with the app
// and showing it resumes it, while a blur changes nothing; and a page without WebAudio runs silent, warned once, its
// sounds still loading (architecture.md, Audio, Window events and lifecycle). Each test runs its body in a child, a
// page of its own whose activation starts unset, offscreen. The page's AudioContext is cog.js's own, so the body
// watches it through a stand-in constructor that keeps the one made; its state changes once the browser's promise
// settles, so each check waits for it with no time limit.

#include "audio/builtin/audio.h"
#include "audio/builtin/mix.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

#if defined(__wasm__)

constexpr double render_quantum = 128.0 / rate;

static float samples[rate];

// A decoded sound of the test waveform, mono at the mix's rate, seconds long, settled.
static cog_sound decoded_of(double seconds) {
    uint32_t frames = (uint32_t)(seconds * rate);
    for (uint32_t i = 0; i < frames; i++) samples[i] = waveform_at(i);
    return decoded_from(wav_of(samples, frames, 1));
}

// Keeps the page's AudioContext, once cog.js makes it, as window.cogAudioContext.
static void watch_the_context(void) {
    test_web_run_script("const Made = AudioContext;"
                        "window.AudioContext = class extends Made {"
                        "  constructor(options) { super(options); window.cogAudioContext = this; }"
                        "};");
}

static const char context_runs[] = "return cogAudioContext.state === 'running';";
static const char context_is_suspended[] = "return cogAudioContext.state === 'suspended';";

// Steps until the context runs, or until it is suspended, however long the browser takes.
static void step_until_running(void) {
    while (!test_web_run_script(context_runs)) platform_api->test_step();
}

static void step_until_suspended(void) {
    while (!test_web_run_script(context_is_suspended)) platform_api->test_step();
}

// Plays sound, which opens the context at the next step.
static cog_voice open_playing(cog_sound sound, bool loop) {
    cog_voice voice = audio_api->sound_play(sound, &(cog_voice_desc){.loop = loop});
    platform_api->test_step();
    platform_api->test_step();
    return voice;
}

// A click dispatched on the page by its script, untrusted: a mouse button's down, up and click.
static const char dispatch_click[] =
    "for (const type of ['pointerdown', 'mousedown', 'pointerup', 'mouseup', 'click'])"
    "  document.body.dispatchEvent(new (type.startsWith('pointer') ? PointerEvent : MouseEvent)(type,"
    "    {bubbles: true, clientX: 10, clientY: 10, pointerType: 'mouse'}));";

static void run_offscreen(void (*check)(void)) {
    checks = check;
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_checking, nullptr));
}

// The first click: the context reads suspended, its time standing still, through a dispatched click, and runs from a
// trusted one; the one-second voice started before plays a second from then.

static void check_starting_at_the_first_click(void) {
    watch_the_context();
    cog_sound sound = decoded_of(1);
    cog_voice voice = open_playing(sound, false);
    CHECK(test_web_run_script(context_is_suspended));
    test_web_run_script(dispatch_click);
    CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    CHECK(test_web_run_script(context_is_suspended));
    CHECK(audio_api->voice_is_playing(voice));
    CHECK_EQ_FLOAT(0, cog_audio_web_time(), 0);
    test_web_trusted_click(10, 10);
    step_until_running();
    while (audio_api->voice_is_playing(voice)) platform_api->test_step();
    CHECK(cog_audio_web_time() >= 1 - render_quantum);
}

TEST_CHILD(web_audio_starts_at_the_first_click) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(check_starting_at_the_first_click);
}

TEST(on_the_web_audio_starts_at_a_trusted_click_not_a_dispatched_one_and_a_voice_waiting_plays_from_its_start) {
    struct test_child child;
    SPAWN(web_audio_starts_at_the_first_click, &child);
    check_child(&child);
}

// The loop paused before the first click: a trusted click plays nothing, and the resume, after it and outside any input,
// starts the voice, which plays its whole second.

static void check_a_click_while_paused(void) {
    watch_the_context();
    cog_voice voice = open_playing(decoded_of(1), false);
    platform_api->loop_pause();
    CHECK(platform_api->test_step());
    test_web_trusted_click(10, 10);
    step_until_suspended();
    CHECK(platform_api->test_step());
    CHECK(audio_api->voice_is_playing(voice));
    platform_api->loop_resume();
    step_until_running();
    while (audio_api->voice_is_playing(voice)) platform_api->test_step();
    CHECK(cog_audio_web_time() >= 1 - render_quantum);
}

TEST_CHILD(web_audio_is_clicked_while_paused) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(check_a_click_while_paused);
}

TEST(on_the_web_a_click_while_the_loop_is_paused_plays_nothing_until_the_loop_resumes) {
    struct test_child child;
    SPAWN(web_audio_is_clicked_while_paused, &child);
    CHECK_EQ_INT(0, child.exit_code);
}

// The first key: a trusted Escape leaves the context suspended, and another trusted key starts it. The page is focused
// by its script first, which gives no activation, so the keys reach it.

static void check_starting_at_the_first_key(void) {
    watch_the_context();
    open_playing(decoded_of(0.1), true);
    test_web_run_script("window.focus();");
    CHECK(!test_web_run_script("return navigator.userActivation.hasBeenActive;"));
    test_web_trusted_key_press("Escape");
    CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    CHECK(test_web_run_script(context_is_suspended));
    test_web_trusted_key_press("KeyA");
    step_until_running();
}

TEST_CHILD(web_audio_starts_at_the_first_key) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(check_starting_at_the_first_key);
}

TEST(on_the_web_audio_starts_at_a_trusted_key_press_but_escapes) {
    struct test_child child;
    SPAWN(web_audio_starts_at_the_first_key, &child);
    check_child(&child);
}

// A hidden page: a blur leaves the running context running; hidden, the page suspends it with the app, and shown again
// resumes it, the looping voice playing on.

static const char *dispatch_visibility(const char *state) {
    static char script[256];
    snprintf(script, sizeof script,
             "Object.defineProperty(document, 'visibilityState', {get: () => '%s', configurable: true});"
             "document.dispatchEvent(new Event('visibilitychange'));",
             state);
    return script;
}

static void check_pausing_while_hidden(void) {
    watch_the_context();
    cog_voice voice = open_playing(decoded_of(0.1), true);
    test_web_trusted_click(10, 10);
    step_until_running();
    test_web_run_script("dispatchEvent(new FocusEvent('blur'));");
    CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
    CHECK(test_web_run_script(context_runs));
    test_web_run_script(dispatch_visibility("hidden"));
    step_until_suspended();
    test_web_run_script(dispatch_visibility("visible"));
    step_until_running();
    CHECK(audio_api->voice_is_playing(voice));
}

TEST_CHILD(web_audio_pauses_while_hidden) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(check_pausing_while_hidden);
}

TEST(on_the_web_a_hidden_page_suspends_the_audio_and_shown_resumes_it_while_a_blur_leaves_it_playing) {
    struct test_child child;
    SPAWN(web_audio_pauses_while_hidden, &child);
    check_child(&child);
}

// Without WebAudio, its AudioContext removed before cog.js opens it: one warning, the sound READY all the same, and its
// voices playing nothing, ending at once.

static void check_running_silent(void) {
    test_web_run_script("delete window.AudioContext;");
    cog_sound sound = decoded_of(0.1);
    CHECK_EQ_INT(COG_RESOURCE_READY, audio_api->sound_get_state(sound));
    cog_voice voice = open_playing(sound, true);
    CHECK(!audio_api->voice_is_playing(voice));
    voice = open_playing(sound, true);
    CHECK(!audio_api->voice_is_playing(voice));
}

TEST_CHILD(web_audio_runs_silent) {
    cog_plugin_register_builtins();
    test_get_apis();
    run_offscreen(check_running_silent);
}

TEST(on_the_web_without_webaudio_one_warning_is_logged_sounds_load_and_voices_play_nothing) {
    struct test_child child;
    SPAWN(web_audio_runs_silent, &child);
    CHECK_EQ_STR("WARN: audio: the browser has no WebAudio, so no sound\n", after_version(&child));
    CHECK_EQ_INT(0, child.exit_code);
}

#endif

// gfx_capture, called by the tests' own client: a real window's frame read back from its PNG, in the answer and in a
// file, while the game runs, is paused and is minimised; what refuses it; and a call given up (architecture.md, MCP:
// cog's tools, A picture, and Testing).

#define _DEFAULT_SOURCE // the sockets' and mkdtemp, under -std=c23

#include "cog.h"
#include "test.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#if !defined(__wasm__)

#include "core/builtin/core.h"
#include "gfx/builtin/base/base.h"
#include "gfx/mcp.h"
#include "mcp/builtin/mcp.h"
#include "mcp/game.h"
#include "run.h"

#if defined(_WIN32)
#include <direct.h>
#endif

// ---- the game, whose picture tells how many updates it had run

static uint64_t updates_run;

static void count_update(void *) {
    updates_run++;
}

// The linear value an sRGB target stores as byte.
static float make_linear(uint8_t byte) {
    double encoded = byte / 255.0;
    return (float)(encoded <= 0.04045 ? encoded / 12.92 : pow((encoded + 0.055) / 1.055, 2.4));
}

// Its alpha is 0, which the window's picture does not show.
static void render_count(void *, cog_gfx_texture target) {
    cog_vec4 clear = {make_linear((uint8_t)updates_run), make_linear(80), make_linear(200), 0};
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = clear}});
    gfx_api->pass_end();
}

// ---- calls

typedef struct result {
    bool has_failed;
    char text[512];
    int width, height, update; // -1 where the answer has none
    cog_mcp_text base64;       // the picture's, NULL for none; the client's body
} result;

static cog_mcp_text take_item(cog_mcp_text *rest) {
    cog_mcp_text name, item;
    return cog_mcp_json_take_next(rest, &name, &item) ? item : (cog_mcp_text){};
}

static int read_integer(cog_mcp_text object, const char *name) {
    cog_mcp_text value = cog_mcp_json_get_field(object, name);
    return value.ptr ? atoi(value.ptr) : -1;
}

static void send_capture(client *agent, const char *arguments) {
    char body[1024];
    int size = snprintf(body, sizeof body,
                        "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"gfx_capture\","
                        "\"arguments\":{%s}}}",
                        arguments);
    send_post(agent, "Host: 127.0.0.1\r\n", body, (size_t)size);
}

static result capture(client *agent, const char *arguments) {
    result got = {.width = -1, .height = -1, .update = -1};
    send_capture(agent, arguments);
    if (wait_for_answer(agent) != 200) return got;
    cog_mcp_text body = {agent->body, strlen(agent->body)}, answer;
    cog_mcp_json_read(body, &answer);
    answer = cog_mcp_json_get_field(answer, "result");
    got.has_failed = cog_mcp_json_get_field(answer, "isError").ptr;
    cog_mcp_text content = cog_mcp_json_get_field(answer, "content");
    cog_mcp_text text = take_item(&content), image = take_item(&content);
    cog_mcp_json_copy_string(cog_mcp_json_get_field(text, "text"), got.text, sizeof got.text);
    cog_mcp_text object = {got.text, strlen(got.text)};
    if (!got.has_failed) {
        got.width = read_integer(object, "width");
        got.height = read_integer(object, "height");
        got.update = read_integer(object, "update");
    }
    static const char image_start[] = "{\"type\":\"image\",\"mimeType\":\"image/png\",";
    if (image.ptr && strncmp(image.ptr, image_start, sizeof image_start - 1) == 0)
        got.base64 = cog_mcp_json_get_field(image, "data");
    return got;
}

static int find_digit(char digit) {
    if (digit >= 'A' && digit <= 'Z') return digit - 'A';
    if (digit >= 'a' && digit <= 'z') return digit - 'a' + 26;
    if (digit >= '0' && digit <= '9') return digit - '0' + 52;
    return digit == '+' ? 62 : digit == '/' ? 63 : -1;
}

// The PNG of a string of JSON in base64, whose padding says how many bytes its last four characters give.
static size_t read_base64(cog_mcp_text base64, uint8_t *bytes) {
    size_t size = 0;
    for (size_t at = 1; at + 4 < base64.size; at += 4) {
        const char *digits = base64.ptr + at;
        uint32_t bits = 0;
        int count = 3;
        for (int i = 0; i < 4; i++) {
            if (digits[i] == '=') count--;
            bits = bits << 6 | (digits[i] == '=' ? 0 : (uint32_t)find_digit(digits[i]));
        }
        for (int i = 0; i < count; i++) bytes[size++] = (uint8_t)(bits >> (16 - 8 * i));
    }
    return size;
}

static cog_size window_size; // in pixels

// Checks that the PNG is the whole window as it was drawn after the answer's updates.
static void check_picture(const result *got, cog_bytes png) {
    CHECK_EQ_STR("", got->has_failed ? got->text : "");
    CHECK_EQ_INT(window_size.w, got->width);
    CHECK_EQ_INT(window_size.h, got->height);
    char why[256] = "";
    cog_gfx_image image = {};
    CHECK_EQ_INT(COG_GFX_IMAGE_DECODED, cog_gfx_image_decode(png, &image, why, sizeof why));
    CHECK_EQ_INT(window_size.w, image.size.w);
    CHECK_EQ_INT(window_size.h, image.size.h);
    const uint8_t want[] = {(uint8_t)got->update, 80, 200, 255}, *pixels = image.pixels;
    for (size_t i = 0; i < (size_t)image.size.w * (size_t)image.size.h; i++)
        for (int channel = 0; channel < 4; channel++)
            if (pixels[i * 4 + (size_t)channel] != want[channel]) {
                printf("pixel %zu's channel %d is %d, not %d\n", i, channel, pixels[i * 4 + (size_t)channel],
                       want[channel]);
                cog_gfx_image_release(&image);
                return;
            }
    cog_gfx_image_release(&image);
}

static void check_answered_picture(const result *got) {
    static uint8_t png[sizeof((client *)nullptr)->body];
    CHECK(got->base64.ptr || got->has_failed);
    check_picture(got, (cog_bytes){png, read_base64(got->base64, png)});
}

// ---- files

static char folder[512]; // the test's own, with / between names

static void make_folder(void) {
#if defined(_WIN32)
    char temporary[400];
    DWORD length = GetTempPathA(sizeof temporary, temporary);
    CHECK(length > 0 && length < sizeof temporary);
    snprintf(folder, sizeof folder, "%scog-capture-%lu", temporary, (unsigned long)GetCurrentProcessId());
    for (char *at = folder; *at; at++)
        if (*at == '\\') *at = '/';
    CHECK_EQ_INT(0, _mkdir(folder));
#else
    const char *temporary = getenv("TMPDIR");
    snprintf(folder, sizeof folder, "%s/cog-capture-XXXXXX", temporary && *temporary ? temporary : "/tmp");
    CHECK(mkdtemp(folder));
#endif
}

static void remove_folder(void) {
#if defined(_WIN32)
    _rmdir(folder);
#else
    rmdir(folder);
#endif
}

static void check_file(client *agent) {
    char path[600], arguments[700];
    snprintf(path, sizeof path, "%s/picture.png", folder);
    snprintf(arguments, sizeof arguments, "\"path\":\"%s\"", path);
    static uint8_t bytes[65536];
    FILE *file = fopen(path, "wb"); // a longer one, to write over
    CHECK(file);
    fwrite(bytes, 1, sizeof bytes, file);
    fclose(file);
    result got = capture(agent, arguments);
    CHECK(!got.base64.ptr);
    file = fopen(path, "rb");
    size_t size = file ? fread(bytes, 1, sizeof bytes, file) : 0;
    if (file) fclose(file);
    remove(path);
    CHECK(size < sizeof bytes);
    check_picture(&got, (cog_bytes){bytes, size});
}

static void check_refused_paths(client *agent) {
    char missing[700], itself[700];
    snprintf(missing, sizeof missing, "\"path\":\"%s/none/picture.png\"", folder);
    snprintf(itself, sizeof itself, "\"path\":\"%s\"", folder);
    static const char relative[] = "path is not absolute", unwritten[] = "the file cannot be written: ";
    const struct {
        const char *arguments, *text;
    } paths[] = {
        {"\"path\":\"\"", relative},
        {"\"path\":\"picture.png\"", relative},
        {"\"path\":\"../picture.png\"", relative},
#if defined(_WIN32)
        {"\"path\":\"C:picture.png\"", relative},
        {"\"path\":\"/picture.png\"", relative},
        {"\"path\":\"\\\\picture.png\"", relative},
        {"\"path\":\"\\\\\\\\?\\\\C:\\\\none\\\\none\\\\picture.png\"", unwritten},
#else
        {"\"path\":\"C:/picture.png\"", relative},
#endif
        {missing, unwritten},
        {itself, unwritten},
    };
    for (size_t i = 0; i < sizeof paths / sizeof *paths; i++) {
        result got = capture(agent, paths[i].arguments);
        if (!got.has_failed || strncmp(got.text, paths[i].text, strlen(paths[i].text)) != 0)
            printf("%s: %s\n", paths[i].arguments, got.text);
    }
}

// ---- the scenario

static void compose_window(void) {
    reset_pipe_signal();
    port = find_free_port();
    cog_core_builtin_register();
    cog_platform_builtin_register();
    cog_gfx_builtin_register();
    cog_api_register(COG_CORE_API, test_allocations_core, nullptr);
    cog_mcp_builtin_register(port, "the tests' game", nullptr);
    cog_gfx_mcp_register();
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN);
    platform_api->on_update(count_update, nullptr);
    platform_api->on_render(render_count, nullptr);
}

// Gives up a call after each number of steps, so at each part of its work, until one has been answered.
static void give_up_calls(client *agent) {
    bool is_answered = false;
    for (int steps = 1; !is_answered; steps++) {
        client leaving;
        CHECK(open_client(&leaving, port));
        send_capture(&leaving, "");
        for (int step = 0; step < steps; step++) CHECK(platform_api->test_step());
        receive_some(&leaving);
        is_answered = leaving.received_size;
        close_socket(leaving.socket);
        result got = capture(agent, "");
        check_answered_picture(&got);
    }
    for (int step = 0; step < 5; step++) CHECK(platform_api->test_step()); // the last connection is closed
}

static uint32_t workers_met; // counted atomically

static bool meet_workers(void *, uint32_t) {
    __atomic_add_fetch(&workers_met, 1, __ATOMIC_ACQ_REL);
    while (__atomic_load_n(&workers_met, __ATOMIC_ACQUIRE) < core_api->job_get_worker_count()) {}
    return true;
}

// Has each worker run an item, all at once, since a worker makes its arena in its first.
static void make_worker_arenas(void) {
    cog_job job = core_api->job_run(meet_workers, nullptr, core_api->job_get_worker_count(), COG_JOB_HIGH);
    while (!core_api->job_is_done(job)) {} // a wait would run an item here
    core_api->job_release(job);
}

static void check_given_up(client *agent) {
    make_worker_arenas();
    give_up_calls(agent); // what gfx and MCP make once is made
    int64_t live = test_allocations_count_live();
    give_up_calls(agent);
    CHECK_EQ_INT(live, test_allocations_count_live());
    // With the jobs on workers, as in a game, so that a call may be given up while one encodes: that one frees what it
    // holds as it ends, which is waited for.
    cog_job_keep_background_on_main(false);
    give_up_calls(agent);
    while (test_allocations_count_live() != live) CHECK(platform_api->test_step());
}

static void play_window(void) {
    client agent;
    CHECK(platform_api->test_step());
    window_size = platform_api->get_window_size();
    CHECK(open_client(&agent, port));
    result first = capture(&agent, ""), second = capture(&agent, "");
    check_answered_picture(&second);
    CHECK(first.update > 0 && first.update < second.update);

    platform_api->loop_pause();
    first = capture(&agent, "");
    check_answered_picture(&first);
    CHECK_EQ_INT((int)updates_run, first.update);
    second = capture(&agent, "");
    CHECK_EQ_INT(first.update, second.update);
    platform_api->loop_resume();

    check_file(&agent);
    check_refused_paths(&agent);
    size_t most_answered = cog_gfx_most_answered_png_size;
    cog_gfx_most_answered_png_size = 100;
    second = capture(&agent, "");
    CHECK(second.has_failed && !second.base64.ptr);
    CHECK_EQ_STR("the PNG is 0.0 MB, too large for an answer: call again with a path to write it to", second.text);
    check_file(&agent);
    cog_gfx_most_answered_png_size = most_answered;

    platform_api->test_window_minimize(true);
    CHECK(platform_api->test_step());
    second = capture(&agent, "");
    check_answered_picture(&second);
    platform_api->test_window_minimize(false);
    check_given_up(&agent);
}

static int run_window(void *) {
    play_window();
    return 0;
}

TEST_CHILD(captures_a_window) {
    make_folder();
    compose_window();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.size = {320, 240}}, run_window, nullptr));
    remove_folder();
}

TEST(an_agent_gets_the_windows_picture_running_paused_minimised_and_in_a_file) {
    struct test_child child;
    SPAWN_DRAWN(captures_a_window, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

static void register_on_headless(void) {
    cog_gfx_headless_register();
    cog_gfx_mcp_register();
    core_api->set_log_level(COG_LOG_FATAL); // gfx says it as an error too
}

TEST_WITH_TOOLS(headless_gfx_has_no_picture_and_says_so, register_on_headless) {
    client agent;
    CHECK(open_client(&agent, port));
    result got = capture(&agent, "");
    CHECK(got.has_failed);
    CHECK_EQ_STR("gfx_api->read_frame: headless gfx draws nothing, so there is no frame to read", got.text);
}

#endif

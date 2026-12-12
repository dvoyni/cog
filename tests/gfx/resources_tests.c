// Buffers, textures and samplers: creates from any thread returning their handles at once, uploads at the next step
// or at once inside the render callback, a loader's creates into its id's handle and a sub-id's, creates refused for
// their handle or their desc, a texture the device refused, destroys and stale handles, and handle 0 (api.md, Buffers,
// Textures, Samplers; architecture.md, Graphics, Resources, Threading and Errors). Engine tests run in a child each.

#include "core/core.h"
#include "gfx/gfx.h"
#include "cog.h"
#include "cog_test.h"
#include "run.h"
#include "test.h"

#include <stdio.h>
#include <string.h>

static const unsigned char pixels[2 * 2 * 4] = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255};
static const float vertices[] = {0, 0, 1, 0, 0, 1};

static cog_gfx_texture_desc rgba8_2x2(void) {
    return (cog_gfx_texture_desc){.format = COG_GFX_FORMAT_RGBA8, .size = {2, 2}, .data = COG_BYTES(pixels)};
}

static cog_gfx_texture create_texture(void) {
    cog_gfx_texture_desc desc = rgba8_2x2();
    return cog_gfx_texture_create(cog_new_resource_id(), &desc);
}

// Desc checks: each create returns 0 with the reason in the last error.

static void check_texture_refused(cog_gfx_texture_desc desc, const char *error) {
    CHECK_EQ_UINT(0, cog_gfx_texture_create(cog_new_resource_id(), &desc).id);
    CHECK_EQ_STR(error, cog_get_last_error());
}

TEST(a_texture_with_format_none_a_side_of_0_or_data_of_the_wrong_length_is_refused_with_why) {
    EXPECT_ERROR("cog_gfx_texture_create: desc is NULL");
    EXPECT_ERROR("cog_gfx_texture_create: format is NONE");
    EXPECT_ERROR("cog_gfx_texture_create: {0, 2}: a side is 0 or less");
    EXPECT_ERROR("cog_gfx_texture_create: data is 16 bytes, not the 12 of {1, 3} pixels");
    EXPECT_ERROR("cog_gfx_texture_create: data.ptr is NULL with a size of 4");
    CHECK_EQ_UINT(0, cog_gfx_texture_create(cog_new_resource_id(), nullptr).id);
    CHECK_EQ_STR("cog_gfx_texture_create: desc is NULL", cog_get_last_error());
    cog_gfx_texture_desc desc = rgba8_2x2();
    desc.format = COG_GFX_FORMAT_NONE;
    check_texture_refused(desc, "cog_gfx_texture_create: format is NONE");
    desc = rgba8_2x2();
    desc.size.w = 0;
    check_texture_refused(desc, "cog_gfx_texture_create: {0, 2}: a side is 0 or less");
    desc = rgba8_2x2();
    desc.size = (cog_size){1, 3};
    check_texture_refused(desc, "cog_gfx_texture_create: data is 16 bytes, not the 12 of {1, 3} pixels");
    desc = rgba8_2x2();
    desc.data = (cog_bytes){nullptr, 4};
    check_texture_refused(desc, "cog_gfx_texture_create: data.ptr is NULL with a size of 4");
}

TEST(a_texture_asking_for_what_is_not_built_yet_is_refused_with_why) {
    EXPECT_ERROR("cog_gfx_texture_create: a texture type other than 2D is not supported yet");
    EXPECT_ERROR("cog_gfx_texture_create: mips is not supported yet");
    EXPECT_ERROR("cog_gfx_texture_create: a render target is not supported yet");
    EXPECT_ERROR("cog_gfx_texture_create: a depth or compressed format is not supported yet");
    cog_gfx_texture_desc desc = rgba8_2x2();
    desc.type = COG_GFX_TEXTURE_CUBE;
    check_texture_refused(desc, "cog_gfx_texture_create: a texture type other than 2D is not supported yet");
    desc = rgba8_2x2();
    desc.mips = COG_GFX_ALL_MIPS;
    check_texture_refused(desc, "cog_gfx_texture_create: mips is not supported yet");
    desc = rgba8_2x2();
    desc.render_target = true;
    check_texture_refused(desc, "cog_gfx_texture_create: a render target is not supported yet");
    desc = rgba8_2x2();
    desc.format = COG_GFX_FORMAT_BC7;
    check_texture_refused(desc, "cog_gfx_texture_create: a depth or compressed format is not supported yet");
}

TEST(a_buffer_of_0_bytes_or_with_unknown_usage_flags_is_refused_with_why) {
    EXPECT_ERROR("cog_gfx_buffer_create: data.size is 0");
    EXPECT_ERROR("cog_gfx_buffer_create: usage 0x20 has flags no cog_gfx_buffer_usage names");
    CHECK_EQ_UINT(0, cog_gfx_buffer_create(cog_new_resource_id(), COG_GFX_BUFFER_VERTEX, (cog_bytes){}).id);
    CHECK_EQ_STR("cog_gfx_buffer_create: data.size is 0", cog_get_last_error());
    CHECK_EQ_UINT(0, cog_gfx_buffer_create(cog_new_resource_id(), 32, COG_BYTES(vertices)).id);
    CHECK_EQ_STR("cog_gfx_buffer_create: usage 0x20 has flags no cog_gfx_buffer_usage names", cog_get_last_error());
}

static void check_sampler_refused(const cog_gfx_sampler_desc *desc, const char *error) {
    CHECK_EQ_UINT(0, cog_gfx_sampler_create(cog_new_resource_id(), desc).id);
    CHECK_EQ_STR(error, cog_get_last_error());
}

TEST(a_sampler_with_no_desc_an_unknown_filter_or_what_is_not_built_yet_is_refused_with_why) {
    EXPECT_ERROR("cog_gfx_sampler_create: desc is NULL");
    EXPECT_ERROR("cog_gfx_sampler_create: filter is no cog_gfx_filter");
    EXPECT_ERROR("cog_gfx_sampler_create: comparison is not supported yet");
    EXPECT_ERROR("cog_gfx_sampler_create: anisotropy is not supported yet");
    check_sampler_refused(nullptr, "cog_gfx_sampler_create: desc is NULL");
    check_sampler_refused(&(cog_gfx_sampler_desc){.filter = (cog_gfx_filter)2},
                          "cog_gfx_sampler_create: filter is no cog_gfx_filter");
    check_sampler_refused(&(cog_gfx_sampler_desc){.compare = COG_GFX_COMPARE_LESS},
                          "cog_gfx_sampler_create: comparison is not supported yet");
    check_sampler_refused(&(cog_gfx_sampler_desc){.anisotropy = 4},
                          "cog_gfx_sampler_create: anisotropy is not supported yet");
}

// Handles: one neither a loading id's nor from cog_new_resource_id, one holding a resource already, a destroyed one,
// and 0.

TEST(a_create_into_an_ids_handle_outside_its_loader_returns_0_names_the_call_and_is_logged) {
    EXPECT_ERROR("cog_gfx_buffer_create: \"gfx/not loading\" is an id's handle");
    EXPECT_ERROR("cog_gfx_texture_create: \"gfx/not loading\" is an id's handle");
    EXPECT_ERROR("cog_gfx_sampler_create: \"gfx/not loading\" is an id's handle");
    cog_resource res = cog_resource_id("gfx/not loading");
    cog_gfx_texture_desc desc = rgba8_2x2();
    const char *refused = ": \"gfx/not loading\" is an id's handle, which only its loader creates into";
    char error[128];
    CHECK_EQ_UINT(0, cog_gfx_buffer_create(res, COG_GFX_BUFFER_VERTEX, COG_BYTES(vertices)).id);
    snprintf(error, sizeof error, "cog_gfx_buffer_create%s", refused);
    CHECK_EQ_STR(error, cog_get_last_error());
    CHECK_EQ_UINT(0, cog_gfx_texture_create(res, &desc).id);
    snprintf(error, sizeof error, "cog_gfx_texture_create%s", refused);
    CHECK_EQ_STR(error, cog_get_last_error());
    CHECK_EQ_UINT(0, cog_gfx_sampler_create(res, &(cog_gfx_sampler_desc){}).id);
    snprintf(error, sizeof error, "cog_gfx_sampler_create%s", refused);
    CHECK_EQ_STR(error, cog_get_last_error());
}

TEST(a_create_into_a_handle_holding_a_resource_already_returns_0) {
    EXPECT_ERROR(" holds a texture already");
    cog_resource res = cog_new_resource_id();
    cog_gfx_texture_desc desc = rgba8_2x2();
    CHECK_EQ_UINT(res.id, cog_gfx_texture_create(res, &desc).id);
    CHECK_EQ_UINT(0, cog_gfx_sampler_create(res, &(cog_gfx_sampler_desc){}).id);
    CHECK(strstr(cog_get_last_error(), "cog_gfx_sampler_create: "));
}

TEST(a_texture_not_yet_uploaded_reads_pending_with_no_size) {
    cog_gfx_texture texture = create_texture();
    CHECK(texture.id != 0);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, cog_gfx_texture_get_state(texture));
    cog_size size = cog_gfx_texture_get_size(texture);
    CHECK_EQ_INT(0, size.w);
    CHECK_EQ_INT(0, size.h);
}

TEST(a_destroyed_unmanaged_texture_reads_failed_and_a_second_destroy_logs_the_stale_use) {
    EXPECT_ERROR("cog_gfx_texture_get_state: resource 0x");
    EXPECT_ERROR("cog_gfx_texture_destroy: resource 0x");
    cog_gfx_texture texture = create_texture();
    cog_gfx_texture_destroy(texture);
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_gfx_texture_get_state(texture));
    char stale[96];
    snprintf(stale, sizeof stale, "cog_gfx_texture_destroy: resource 0x%016llx is stale",
             (unsigned long long)texture.id);
    cog_gfx_texture_destroy(texture);
    CHECK_EQ_STR(stale, cog_get_last_error());
}

TEST(destroyed_unmanaged_buffers_and_samplers_go_stale) {
    EXPECT_ERROR("cog_gfx_buffer_destroy: resource 0x");
    EXPECT_ERROR("cog_gfx_sampler_destroy: resource 0x");
    cog_gfx_buffer buffer = cog_gfx_buffer_create(cog_new_resource_id(), 0, COG_BYTES(vertices));
    cog_gfx_sampler sampler = cog_gfx_sampler_create(cog_new_resource_id(), &(cog_gfx_sampler_desc){});
    CHECK(buffer.id && sampler.id);
    cog_gfx_buffer_destroy(buffer);
    cog_gfx_sampler_destroy(sampler);
    cog_gfx_buffer_destroy(buffer);
    cog_gfx_sampler_destroy(sampler);
}

TEST(every_call_ignores_handle_0_silently) {
    cog_gfx_texture_desc desc = rgba8_2x2();
    CHECK_EQ_UINT(0, cog_gfx_buffer_create((cog_resource){}, 0, COG_BYTES(vertices)).id);
    CHECK_EQ_UINT(0, cog_gfx_texture_create((cog_resource){}, &desc).id);
    CHECK_EQ_UINT(0, cog_gfx_sampler_create((cog_resource){}, &(cog_gfx_sampler_desc){}).id);
    cog_gfx_buffer_destroy((cog_gfx_buffer){});
    cog_gfx_texture_destroy((cog_gfx_texture){});
    cog_gfx_sampler_destroy((cog_gfx_sampler){});
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_gfx_texture_get_state((cog_gfx_texture){}));
    cog_size size = cog_gfx_texture_get_size((cog_gfx_texture){});
    CHECK(size.w == 0 && size.h == 0);
}

#if TARGET_OS_OSX

// The state of a buffer, texture or sampler's handle, read through its type.
static cog_resource_state state_of(uint64_t handle, const cog_resource_type *type) {
    cog_resource_state state;
    cog_resource_object(handle, type, "test", &state, nullptr);
    return state;
}

// Runs fn's count items as a background job to their end: on the workers, which the body waits for without stepping,
// so nothing they create is uploaded meanwhile, or where there are none, in steps, which run background items after
// applying the queue.
static void run_job(cog_job_fn fn, void *payload, uint32_t count) {
    cog_job job = cog_job_run(fn, payload, count, COG_JOB_BACKGROUND);
    while (!cog_job_is_done(job))
        if (!cog_job_get_worker_count()) cog_test_step();
    cog_job_release(job);
}

// What a job's item created, and whether it ran on a worker.
typedef struct created {
    cog_gfx_texture texture;
    cog_gfx_buffer buffer;
    cog_gfx_sampler sampler;
    bool on_a_worker;
} created;

static bool create_three(void *payload, uint32_t index) {
    created *c = (created *)payload + index;
    cog_gfx_texture_desc desc = rgba8_2x2();
    c->texture = cog_gfx_texture_create(cog_new_resource_id(), &desc);
    c->buffer = cog_gfx_buffer_create(cog_new_resource_id(), COG_GFX_BUFFER_VERTEX, COG_BYTES(vertices));
    c->sampler = cog_gfx_sampler_create(cog_new_resource_id(),
                                        &(cog_gfx_sampler_desc){.filter = COG_GFX_FILTER_NEAREST,
                                                                .address = COG_GFX_ADDRESS_CLAMP});
    c->on_a_worker = cog_job_get_thread_index() != 0;
    return true;
}

static bool all_ready(const created *c) {
    return cog_gfx_texture_get_state(c->texture) == COG_RESOURCE_READY &&
           state_of(c->buffer.id, &cog_gfx_buffer_resource) == COG_RESOURCE_READY &&
           state_of(c->sampler.id, &cog_gfx_sampler_resource) == COG_RESOURCE_READY;
}

// A job on a worker.

static void check_creating_from_a_job(void) {
    created c = {};
    run_job(create_three, &c, 1);
    CHECK(c.texture.id && c.buffer.id && c.sampler.id);
    CHECK(c.on_a_worker || !cog_job_get_worker_count());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, cog_gfx_texture_get_state(c.texture));
    CHECK(cog_test_step());
    CHECK(all_ready(&c));
    cog_size size = cog_gfx_texture_get_size(c.texture);
    CHECK_EQ_INT(2, size.w);
    CHECK_EQ_INT(2, size.h);
}

static int body_creating_from_a_job(void *) {
    check_creating_from_a_job();
    return 0;
}

TEST_CHILD(creates_from_a_job) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_creating_from_a_job, nullptr));
}

TEST(a_job_on_a_worker_creates_a_texture_a_buffer_and_a_sampler_at_once_all_ready_after_one_step) {
    struct test_child child;
    SPAWN(creates_from_a_job, &child);
    check_child(&child);
}

// Eight jobs at once.

constexpr uint32_t jobs = 8;

static void check_creating_from_eight_jobs(void) {
    created c[jobs] = {};
    run_job(create_three, c, jobs);
    uint64_t handles[3 * jobs];
    for (uint32_t i = 0; i < jobs; i++) {
        handles[3 * i] = c[i].texture.id;
        handles[3 * i + 1] = c[i].buffer.id;
        handles[3 * i + 2] = c[i].sampler.id;
    }
    for (uint32_t i = 0; i < 3 * jobs; i++) {
        CHECK(handles[i] != 0);
        for (uint32_t j = 0; j < i; j++) CHECK(handles[i] != handles[j]);
    }
    CHECK(cog_test_step());
    for (uint32_t i = 0; i < jobs; i++) CHECK(all_ready(&c[i]));
}

static int body_creating_from_eight_jobs(void *) {
    check_creating_from_eight_jobs();
    return 0;
}

TEST_CHILD(creates_from_eight_jobs) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_creating_from_eight_jobs, nullptr));
}

TEST(creates_from_eight_jobs_at_once_return_distinct_handles_all_ready_after_one_step) {
    struct test_child child;
    SPAWN(creates_from_eight_jobs, &child);
    check_child(&child);
}

// Inside the render callback.

static cog_resource_state created_in_render = COG_RESOURCE_PENDING;

static void render_creating(void *, cog_gfx_texture) {
    cog_gfx_texture texture = create_texture();
    created_in_render = cog_gfx_texture_get_state(texture);
    cog_gfx_texture_destroy(texture);
}

static void check_rendering_once(void) {
    CHECK(cog_test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, created_in_render);
}

static int body_rendering_once(void *) {
    check_rendering_once();
    return 0;
}

TEST_CHILD(creates_in_the_render_callback) {
    cog_on_render(render_creating, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_rendering_once, nullptr));
}

TEST(a_texture_created_inside_the_render_callback_reads_ready_before_it_returns) {
    struct test_child child;
    SPAWN(creates_in_the_render_callback, &child);
    check_child(&child);
}

// A loader's creates into its id's handle and a sub-id's.

static const char checker[] = "gen/checker";
static const char checker_sampler[] = "gen/checker#sampler";
static uint32_t loaded;

static void load_checker(void *, cog_resource res, const char *, cog_bytes, bool) {
    cog_gfx_texture_desc desc = rgba8_2x2();
    cog_gfx_texture_create(res, &desc);
    cog_gfx_sampler_create(cog_resource_id(checker_sampler), &(cog_gfx_sampler_desc){});
    __atomic_store_n(&loaded, 1, __ATOMIC_RELEASE);
}

static void check_loading(void) {
    cog_gfx_texture texture = cog_gfx_texture_get(checker);
    cog_gfx_sampler sampler = cog_gfx_sampler_get(checker_sampler);
    CHECK_EQ_UINT(cog_resource_id(checker).id, texture.id);
    CHECK_EQ_UINT(cog_resource_id(checker_sampler).id, sampler.id);
    // Until the loader has created both, uploading nothing: the workers run it, or steps' background items.
    while (!__atomic_load_n(&loaded, __ATOMIC_ACQUIRE))
        if (!cog_job_get_worker_count()) cog_test_step();
    CHECK_EQ_INT(COG_RESOURCE_PENDING, cog_get_resource_state(checker));
    CHECK_EQ_INT(COG_RESOURCE_PENDING, cog_gfx_texture_get_state(texture));
    // The uploads, at the next step; the loader's work ends on its own thread.
    while (cog_get_resource_state(checker) == COG_RESOURCE_PENDING) CHECK(cog_test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_get_resource_state(checker));
    CHECK_EQ_INT(COG_RESOURCE_READY, cog_gfx_texture_get_state(texture));
    CHECK_EQ_INT(COG_RESOURCE_READY, state_of(sampler.id, &cog_gfx_sampler_resource));
    CHECK_EQ_UINT(texture.id, cog_gfx_texture_get(checker).id);
    CHECK_EQ_UINT(sampler.id, cog_gfx_sampler_get(checker_sampler).id);
}

static int body_loading(void *) {
    check_loading();
    return 0;
}

TEST_CHILD(loads_a_texture_and_a_sampler) {
    cog_on_resource_request(checker, false, load_checker, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_loading, nullptr));
}

TEST(a_loader_creates_into_its_ids_handle_and_a_sub_ids_which_the_gets_give_and_the_id_is_ready_only_once_uploaded) {
    struct test_child child;
    SPAWN(loads_a_texture_and_a_sampler, &child);
    check_child(&child);
}

// A texture the device refused.

static void check_refused_by_the_device(void) {
    cog_gfx_texture texture =
        cog_gfx_texture_create(cog_new_resource_id(), &(cog_gfx_texture_desc){.format = COG_GFX_FORMAT_R8,
                                                                               .size = {1 << 20, 1}});
    CHECK(texture.id != 0);
    CHECK(cog_test_step());
    CHECK_EQ_INT(COG_RESOURCE_FAILED, cog_gfx_texture_get_state(texture));
    cog_size size = cog_gfx_texture_get_size(texture);
    CHECK_EQ_INT(0, size.w);
}

static int body_refused_by_the_device(void *) {
    check_refused_by_the_device();
    return 0;
}

TEST_CHILD(creates_a_texture_too_large) {
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_refused_by_the_device, nullptr));
}

TEST(a_texture_the_device_refuses_reads_failed_and_is_logged) {
    struct test_child child;
    SPAWN(creates_a_texture_too_large, &child);
    CHECK_EQ_INT(0, child.exit_code);
    const char *logs = after_version(&child);
    const char *failed = "ERROR: texture 0x";
    CHECK(strncmp(logs, failed, strlen(failed)) == 0);
    CHECK(strstr(logs, ": validation error: "));
}

// Created before the window: waiting for its device.

static cog_gfx_texture before_window;
static cog_resource_state while_windowless = COG_RESOURCE_READY, once_open = COG_RESOURCE_PENDING;

static void update_opening_the_window_late(void *) {
    if (!count_update()) return;
    if (updates == 1) before_window = create_texture();
    // Frames have applied the queue without a device since.
    if (updates == 3) {
        while_windowless = cog_gfx_texture_get_state(before_window);
        cog_set_window_title("cog");
    }
    if (updates > 3 && cog_is_window_created()) {
        once_open = cog_gfx_texture_get_state(before_window);
        cog_quit();
    }
}

TEST_CHILD(creates_before_the_window) {
    cog_on_update(update_opening_the_window_late, nullptr);
    cog_run();
    CHECK(!gave_up);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, while_windowless);
    CHECK_EQ_INT(COG_RESOURCE_READY, once_open);
}

TEST(a_texture_created_before_the_window_reads_pending_until_the_window_opens_and_ready_once_it_has) {
    SKIP_WITHOUT_WINDOW_SERVER();
    struct test_child child;
    SPAWN(creates_before_the_window, &child);
    check_child(&child);
}

#endif

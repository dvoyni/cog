// Device loss on the web, in Chromium (architecture.md, Resources, Device loss; Window events and lifecycle; api.md,
// Tests): platform_api->test_lose_device destroying the device at the next step, and the page's own script destroying it as the
// browser drops one, each recovered through a new adapter and a new device while updates run, the lost event once, at
// the start of an update; a managed texture made again in its handle by its id's reload, and an unmanaged buffer lost
// until the lost event creates it again into its handle. What the GPU draws or reads back waits for the web's passes
// and readbacks; the shared loss tests check it there. cog_test_run runs once per page, so each test runs its body in
// a child.

#include "gfx/builtin/gfx.h"
#include "cog.h"
#include "gfx/resources.h"
#include "run.h"
#include "test.h"

#if defined(__wasm__)

#include <string.h>

// Counts the page's adapter requests in adapterRequests and destroyed devices in destroys, and keeps every device the
// browser gives in devices, for checks to read.
static void watch_the_adapters_and_devices(void) {
    test_web_run_script("window.adapterRequests = 0;"
                        "window.devices = [];"
                        "window.destroys = 0;"
                        "const requestAdapter = GPU.prototype.requestAdapter;"
                        "GPU.prototype.requestAdapter = function (options) {"
                        "  adapterRequests++;"
                        "  return requestAdapter.call(this, options);"
                        "};"
                        "const requestDevice = GPUAdapter.prototype.requestDevice;"
                        "GPUAdapter.prototype.requestDevice = async function (descriptor) {"
                        "  const device = await requestDevice.call(this, descriptor);"
                        "  devices.push(device);"
                        "  return device;"
                        "};"
                        "const destroy = GPUDevice.prototype.destroy;"
                        "GPUDevice.prototype.destroy = function () {"
                        "  destroys++;"
                        "  return destroy.call(this);"
                        "};"
                        "return 0;");
}

// The calls made in order, a letter each: U for updates one after another, however many, L for the lost event.
static char web_loss_calls[64];

static void hear_web_loss_call(char letter) {
    size_t at = strlen(web_loss_calls);
    if (letter == 'U' && at && web_loss_calls[at - 1] == 'U') return;
    if (at + 1 < sizeof web_loss_calls) web_loss_calls[at] = letter;
}

// How many times letter was heard.
static uint32_t times_heard(char letter) {
    uint32_t count = 0;
    for (const char *c = web_loss_calls; *c; c++) count += *c == letter;
    return count;
}

static void web_loss_update(void *) {
    hear_web_loss_call('U');
}

// The lost event's calls, and what it then does.
static uint32_t web_losses;
static void (*web_on_lost)(void);

static void web_loss_lost(void *) {
    hear_web_loss_call('L');
    web_losses++;
    if (web_on_lost) web_on_lost();
}

// The managed texture: a 2 by 2 RGBA8 picture its loader makes, and the loader's calls.
static const uint8_t web_loss_texels[16] = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 0, 255};

static struct {
    cog_gfx_texture texture;
    uint32_t loads;
    bool reload;
} web_picture;

static void load_web_picture(void *, cog_resource res, const char *, cog_bytes, cog_bytes, bool reload) {
    web_picture.loads++;
    web_picture.reload = reload;
    gfx_api->texture_create(res, &(cog_gfx_texture_desc){
                                     .format = COG_GFX_FORMAT_RGBA8,
                                     .size = {2, 2},
                                     .data = COG_BYTES(web_loss_texels),
                                 });
}

// The unmanaged buffer, and its data.
static const uint32_t web_loss_numbers[4] = {1, 2, 3, 4};
static cog_resource web_numbers;

static void make_web_numbers(void) {
    gfx_api->buffer_create(web_numbers, COG_GFX_BUFFER_VERTEX, COG_BYTES(web_loss_numbers));
}

// The GPU object handle holds now, a webgpu.h handle that is never reused, NULL while it holds none.
static void *gpu_of(uint64_t handle, const cog_resource_type *type) {
    cog_gfx_object *object = core_api->resource_object(handle, type, "test", nullptr, nullptr);
    return object ? object->gpu : nullptr;
}

// Steps while handle reads PENDING.
static void settle_handle(uint64_t handle, const cog_resource_type *type) {
    while (state_of(handle, type) == COG_RESOURCE_PENDING) CHECK(platform_api->test_step());
}

// Loads the picture and makes the numbers, each settled READY, and gives the picture's GPU texture in texture.
static void load_and_make(void **texture) {
    core_api->loader_register("web_loss/picture", 0, load_web_picture, nullptr);
    web_picture.texture = gfx_api->texture_get("web_loss/picture");
    settle_handle(web_picture.texture.id, &cog_gfx_texture_resource);
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(web_picture.texture));
    CHECK_EQ_UINT(1, web_picture.loads);
    web_numbers = core_api->new_resource_id();
    make_web_numbers();
    settle_handle(web_numbers.id, &cog_gfx_buffer_resource);
    CHECK_EQ_INT(COG_RESOURCE_READY, state_of(web_numbers.id, &cog_gfx_buffer_resource));
    *texture = gpu_of(web_picture.texture.id, &cog_gfx_texture_resource);
    CHECK(*texture);
}

// Steps until the lost event has been called count times in all, then checks it came once more, at the start of an
// update, with updates run while the new device was made.
static void step_until_lost(uint32_t count) {
    memset(web_loss_calls, 0, sizeof web_loss_calls);
    while (web_losses < count) CHECK(platform_api->test_step());
    CHECK_EQ_UINT(1, times_heard('L'));
    const char *lost = strchr(web_loss_calls, 'L');
    CHECK(lost > web_loss_calls && lost[-1] == 'U');
    CHECK_EQ_INT('U', lost[1]);
}

// Steps until the picture's reload has made it again in its handle, READY, on a GPU texture other than before.
static void check_the_picture_made_again(void *before) {
    while (web_picture.loads < 2 || gfx_api->texture_get_state(web_picture.texture) == COG_RESOURCE_PENDING)
        CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_READY, gfx_api->texture_get_state(web_picture.texture));
    CHECK(web_picture.reload);
    CHECK_EQ_UINT(gfx_api->texture_get("web_loss/picture").id, web_picture.texture.id);
    void *after = gpu_of(web_picture.texture.id, &cog_gfx_texture_resource);
    CHECK(after && after != before);
}

static void run_web_loss(cog_test_fn body) {
    watch_the_adapters_and_devices();
    platform_api->on_update(web_loss_update, nullptr);
    gfx_api->on_lost(web_loss_lost, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .size = {20, 20}}, body, nullptr));
}

// platform_api->test_lose_device destroys the device at the next step, which then has none; a new adapter and device come some
// steps later, and the lost event once. The unmanaged buffer stays lost, an update to it doing nothing, until the
// second loss's event creates it again into its handle.

static void losing_as_asked(void) {
    void *texture = nullptr;
    load_and_make(&texture);
    CHECK(test_web_run_script("return adapterRequests === 1 && devices.length === 1 && destroys === 0;"));
    platform_api->test_lose_device();
    CHECK(platform_api->test_step());
    CHECK(test_web_run_script("return destroys === 1;"));
    CHECK(!cog_gfx_has_device());
    step_until_lost(1);
    CHECK(cog_gfx_has_device());
    CHECK(test_web_run_script("return adapterRequests === 2 && devices.length === 2 && destroys === 1;"));
    check_the_picture_made_again(texture);

    // Not made again, the buffer stays lost; updated, it does nothing, silently.
    CHECK_EQ_INT(COG_RESOURCE_PENDING, state_of(web_numbers.id, &cog_gfx_buffer_resource));
    gfx_api->buffer_update((cog_gfx_buffer){web_numbers.id}, 0, COG_BYTES(web_loss_numbers));
    for (int i = 0; i < 4; i++) CHECK(platform_api->test_step());
    CHECK_EQ_INT(COG_RESOURCE_PENDING, state_of(web_numbers.id, &cog_gfx_buffer_resource));
    CHECK(!gpu_of(web_numbers.id, &cog_gfx_buffer_resource));

    // Made again by the lost event, into the same handle, it is live again.
    web_on_lost = make_web_numbers;
    platform_api->test_lose_device();
    step_until_lost(2);
    settle_handle(web_numbers.id, &cog_gfx_buffer_resource);
    CHECK_EQ_INT(COG_RESOURCE_READY, state_of(web_numbers.id, &cog_gfx_buffer_resource));
    CHECK(gpu_of(web_numbers.id, &cog_gfx_buffer_resource));
    CHECK(test_web_run_script("return adapterRequests === 3 && devices.length === 3 && destroys === 2;"));
}

static int body_losing_as_asked(void *) {
    losing_as_asked();
    return 0;
}

TEST_CHILD(web_loss_as_asked) {
    test_register_builtins();
    test_get_apis();
    run_web_loss(body_losing_as_asked);
}

TEST(on_the_web_cog_test_lose_device_destroys_the_device_and_a_new_adapter_and_device_reload_its_resources) {
    struct test_child child;
    SPAWN(web_loss_as_asked, &child);
    check_child(&child);
}

// The page's own script destroying the device, as the browser drops one, is recovered the same way.

static void losing_to_the_page(void) {
    void *texture = nullptr;
    load_and_make(&texture);
    test_web_run_script("devices[0].destroy(); return 0;");
    step_until_lost(1);
    CHECK(cog_gfx_has_device());
    CHECK(test_web_run_script("return adapterRequests === 2 && devices.length === 2 && destroys === 1;"));
    check_the_picture_made_again(texture);
    CHECK_EQ_INT(COG_RESOURCE_PENDING, state_of(web_numbers.id, &cog_gfx_buffer_resource));
}

static int body_losing_to_the_page(void *) {
    losing_to_the_page();
    return 0;
}

TEST_CHILD(web_loss_to_the_page) {
    test_register_builtins();
    test_get_apis();
    run_web_loss(body_losing_to_the_page);
}

TEST(on_the_web_a_device_the_pages_script_destroys_is_made_again_and_its_resources_reloaded) {
    struct test_child child;
    SPAWN(web_loss_to_the_page, &child);
    check_child(&child);
}

#endif

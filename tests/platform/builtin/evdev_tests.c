// Gamepads on Linux through evdev (architecture.md, Input and Testing; platform.h): a stand-in device handed to the
// backend through platform's private header, and virtual devices the tests make through /dev/uinput, read from a
// folder of the test's own holding links to their nodes, so no test reads a real device. Each engine test runs its body
// in a child, since the input state and the loop are the process's.
//
// The uinput tests run on GitHub Actions' disposable runners alone, since the devices uinput makes are the machine's,
// seen by every program reading input, and need /dev/uinput, and the nodes it makes, read-write, which CI's Linux jobs
// grant; elsewhere they skip. No pad is connected to CI's runners: real pads are checked by hand through
// docs/checklist.md.

// mkdtemp, symlink and utimensat, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "platform/builtin/platform.h"
#include "cog.h"
#include "run.h"
#include "test.h"

#if defined(__linux__) && !defined(__ANDROID__)

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/netlink.h>
#include <linux/uinput.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include "platform/builtin/steam_info.h"

static void set_bit(uint8_t *bits, uint32_t bit) {
    bits[bit / 8] |= (uint8_t)(1 << bit % 8);
}

// An Xbox 360 pad as the xpad driver gives it, which the database's Linux line maps.
static const uint16_t xbox_360_keys[] = {BTN_A,      BTN_B,     BTN_X,    BTN_Y,      BTN_TL,    BTN_TR,
                                         BTN_SELECT, BTN_START, BTN_MODE, BTN_THUMBL, BTN_THUMBR};
static const struct {
    uint16_t code;
    int32_t minimum, maximum;
} xbox_360_axes[] = {
    {ABS_X, -32768, 32767},  {ABS_Y, -32768, 32767},  {ABS_Z, 0, 255},   {ABS_RX, -32768, 32767},
    {ABS_RY, -32768, 32767}, {ABS_RZ, 0, 255},        {ABS_HAT0X, -1, 1}, {ABS_HAT0Y, -1, 1},
};
static const char xbox_360_name[] = "Microsoft X-Box 360 pad";
static const struct input_id xbox_360_id = {BUS_USB, 0x045e, 0x028e, 0x0114};

static cog_linux_evdev_device make_stand_in_xbox_360(void) {
    cog_linux_evdev_device device = {.bus = xbox_360_id.bustype,
                                     .vendor = xbox_360_id.vendor,
                                     .product = xbox_360_id.product,
                                     .version = xbox_360_id.version};
    strcpy(device.name, xbox_360_name);
    for (size_t i = 0; i < sizeof xbox_360_keys / sizeof xbox_360_keys[0]; i++) set_bit(device.keys, xbox_360_keys[i]);
    for (size_t i = 0; i < sizeof xbox_360_axes / sizeof xbox_360_axes[0]; i++) {
        set_bit(device.axes, xbox_360_axes[i].code);
        device.ranges[xbox_360_axes[i].code].minimum = xbox_360_axes[i].minimum;
        device.ranges[xbox_360_axes[i].code].maximum = xbox_360_axes[i].maximum;
    }
    return device;
}

// The axis a stick's raw value 0 reads: the middle of -32768 to 32767 is half a step past it.
constexpr float stick_rest = 1.0f / 65535;

// A stand-in Xbox 360 pad through the backend interface, its snapshot taken by hand.

TEST_CHILD(evdev_maps_a_stand_in) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_linux_evdev_device device = make_stand_in_xbox_360();
    device.ranges[ABS_X].value = 32767; // held right as it connects
    device.ranges[ABS_Z].value = 0;
    set_bit(device.keys_down, BTN_START);
    CHECK_EQ_UINT(0, cog_linux_gamepad_connect(&device, -1));
    cog_input_snapshot();
    CHECK(platform_api->is_gamepad_connected(0));
    CHECK_EQ_STR(xbox_360_name, platform_api->gamepad_get_name(0));
    CHECK_EQ_INT(COG_GAMEPAD_FAMILY_XBOX, platform_api->gamepad_get_family(0));
    CHECK_EQ_FLOAT(1, platform_api->gamepad_get_axis(0, COG_GAMEPAD_LEFT_X), 0);
    CHECK_EQ_FLOAT(stick_rest, platform_api->gamepad_get_axis(0, COG_GAMEPAD_LEFT_Y), 1e-6);
    CHECK_EQ_FLOAT(0, platform_api->gamepad_get_axis(0, COG_GAMEPAD_LEFT_TRIGGER), 0);
    CHECK(platform_api->is_gamepad_button_down(0, COG_GAMEPAD_START));

    // Each change waits for the report that ends its packet.
    const struct input_event events[] = {
        {.type = EV_ABS, .code = ABS_Y, .value = 32767},  {.type = EV_ABS, .code = ABS_RY, .value = -32768},
        {.type = EV_ABS, .code = ABS_RX, .value = -32768}, {.type = EV_ABS, .code = ABS_Z, .value = 255},
        {.type = EV_KEY, .code = BTN_A, .value = 1},      {.type = EV_KEY, .code = BTN_MODE, .value = 1},
        {.type = EV_KEY, .code = BTN_THUMBR, .value = 1}, {.type = EV_KEY, .code = BTN_START, .value = 0},
        {.type = EV_ABS, .code = ABS_HAT0X, .value = 1},  {.type = EV_ABS, .code = ABS_HAT0Y, .value = -1},
    };
    for (size_t i = 0; i < sizeof events / sizeof events[0]; i++)
        cog_linux_gamepad_event(0, events[i].type, events[i].code, events[i].value);
    cog_input_snapshot();
    CHECK_EQ_FLOAT(stick_rest, platform_api->gamepad_get_axis(0, COG_GAMEPAD_LEFT_Y), 1e-6);
    CHECK(!platform_api->is_gamepad_button_down(0, COG_GAMEPAD_SOUTH));

    cog_linux_gamepad_event(0, EV_SYN, SYN_REPORT, 0);
    cog_input_snapshot();
    // The sticks keep evdev's direction, +Y down, scaled from their ranges; the triggers from 0 to 1.
    CHECK_EQ_FLOAT(1, platform_api->gamepad_get_axis(0, COG_GAMEPAD_LEFT_X), 0);
    CHECK_EQ_FLOAT(1, platform_api->gamepad_get_axis(0, COG_GAMEPAD_LEFT_Y), 0);
    CHECK_EQ_FLOAT(-1, platform_api->gamepad_get_axis(0, COG_GAMEPAD_RIGHT_X), 0);
    CHECK_EQ_FLOAT(-1, platform_api->gamepad_get_axis(0, COG_GAMEPAD_RIGHT_Y), 0);
    CHECK_EQ_FLOAT(1, platform_api->gamepad_get_axis(0, COG_GAMEPAD_LEFT_TRIGGER), 0);
    CHECK_EQ_FLOAT(0, platform_api->gamepad_get_axis(0, COG_GAMEPAD_RIGHT_TRIGGER), 0);
    // Buttons numbered by key code: A, Mode and the right stick are b0, b8 and b10; the hat is h0.
    CHECK(platform_api->is_gamepad_button_pressed(0, COG_GAMEPAD_SOUTH));
    CHECK(platform_api->is_gamepad_button_down(0, COG_GAMEPAD_GUIDE));
    CHECK(platform_api->is_gamepad_button_down(0, COG_GAMEPAD_RIGHT_STICK));
    CHECK(platform_api->is_gamepad_button_released(0, COG_GAMEPAD_START));
    CHECK(platform_api->is_gamepad_button_down(0, COG_GAMEPAD_DPAD_UP));
    CHECK(platform_api->is_gamepad_button_down(0, COG_GAMEPAD_DPAD_RIGHT));
    CHECK(!platform_api->is_gamepad_button_down(0, COG_GAMEPAD_DPAD_DOWN));
    CHECK(!platform_api->is_gamepad_button_down(0, COG_GAMEPAD_EAST));

    // After dropped events, the packet up to the next report is skipped.
    cog_linux_gamepad_event(0, EV_SYN, SYN_DROPPED, 0);
    cog_linux_gamepad_event(0, EV_KEY, BTN_B, 1);
    cog_linux_gamepad_event(0, EV_SYN, SYN_REPORT, 0);
    cog_input_snapshot();
    CHECK(!platform_api->is_gamepad_button_down(0, COG_GAMEPAD_EAST));

    cog_linux_gamepad_disconnect(0);
    cog_input_snapshot();
    CHECK(!platform_api->is_gamepad_connected(0));
}

TEST(an_evdev_stand_in_with_an_xbox_360_pads_identity_maps_to_the_standard_layout_its_sticks_scaled_and_y_down) {
    struct test_child child;
    SPAWN(evdev_maps_a_stand_in, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

TEST_CHILD(evdev_leaves_out_stand_ins) {
    cog_plugin_register_builtins();
    test_get_apis();
    // An Xbox 360 pad's identity, but a keyboard's keys alone.
    cog_linux_evdev_device keyboard = {.bus = BUS_USB, .vendor = 0x045e, .product = 0x028e, .version = 0x0114};
    strcpy(keyboard.name, xbox_360_name);
    for (uint32_t key = KEY_ESC; key <= KEY_SPACE; key++) set_bit(keyboard.keys, key);
    CHECK_EQ_UINT(COG_GAMEPAD_COUNT, cog_linux_gamepad_connect(&keyboard, -1));

    // A pad's keys and axes, but an identity no line maps.
    cog_linux_evdev_device unknown = make_stand_in_xbox_360();
    unknown.vendor = 0xc0c0;
    unknown.product = 0x0001;
    strcpy(unknown.name, "cog's unmapped pad");
    cog_gamepad_mapping mapping;
    CHECK(!cog_gamepad_find_mapping(
        cog_gamepad_make_guid(unknown.bus, unknown.vendor, unknown.product, unknown.version, unknown.name), &mapping));
    CHECK_EQ_UINT(COG_GAMEPAD_COUNT, cog_linux_gamepad_connect(&unknown, -1));

    cog_input_snapshot();
    for (uint32_t slot = 0; slot < COG_GAMEPAD_COUNT; slot++) CHECK(!platform_api->is_gamepad_connected(slot));
}

TEST(an_evdev_device_with_a_keyboards_keys_alone_or_one_no_line_maps_takes_no_slot) {
    struct test_child child;
    SPAWN(evdev_leaves_out_stand_ins, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

// ---- virtual devices through /dev/uinput

typedef struct virtual_device {
    int uinput;      // -1 once destroyed
    char node[64];   // its event node, under /dev/input
} virtual_device;

// What a virtual device has.
typedef struct virtual_kind {
    const char *name;
    struct input_id id;
    bool keyboard; // a keyboard's keys alone, else an Xbox 360 pad's keys, axes and rumble
} virtual_kind;

static const virtual_kind virtual_xbox_360 = {xbox_360_name, xbox_360_id, false};

// A socket hearing udev's events, each sent once udev has run its rules on a device, the mode of its node among them:
// -1 where none opens.
static int hear_udev(void) {
    int events = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_KOBJECT_UEVENT);
    // udev's group; the kernel's own, 1, hears a device before udev's rules have run.
    struct sockaddr_nl address = {.nl_family = AF_NETLINK, .nl_groups = 2};
    if (events >= 0 && bind(events, (const struct sockaddr *)&address, sizeof address)) {
        close(events);
        return -1;
    }
    return events;
}

// Waits on events, heard from before node was made, for udev's event adding node, the end of its rules for it: whether
// node then opens read-write. An event is libudev's: a header, "libudev" first, whose words at 16 and 20 bytes give
// where its properties lie and their length, each property a NUL-terminated KEY=value.
static bool wait_until_usable(int events, const char *node) {
    char named[96];
    snprintf(named, sizeof named, "DEVNAME=%s", node);
    static char event[8192 + 1];
    for (;;) {
        ssize_t size = recv(events, event, sizeof event - 1, 0);
        if (size < 0 && errno == EINTR) continue;
        if (size < 0) return false;
        event[size] = '\0';
        uint32_t at, length;
        if (size < 24 || memcmp(event, "libudev", 8) != 0) continue;
        memcpy(&at, event + 16, sizeof at);
        memcpy(&length, event + 20, sizeof length);
        if (at > (size_t)size || length > (size_t)size - at) continue;
        bool added = false, node_named = false;
        for (const char *property = event + at; property < event + at + length; property += strlen(property) + 1) {
            added = added || !strcmp(property, "ACTION=add");
            node_named = node_named || !strcmp(property, named);
        }
        if (added && node_named) return !access(node, R_OK | W_OK);
    }
}

// Makes a device of kind through /dev/uinput, its node found under /dev/input: "", or why it could not.
static const char *make_virtual(virtual_device *device, const virtual_kind *kind) {
    static char reason[128];
    *device = (virtual_device){.uinput = open("/dev/uinput", O_RDWR | O_CLOEXEC)};
    if (device->uinput < 0) {
        snprintf(reason, sizeof reason, "/dev/uinput does not open read-write: %s", strerror(errno));
        return reason;
    }
    int fd = device->uinput;
    struct uinput_setup setup = {.id = kind->id, .ff_effects_max = kind->keyboard ? 0 : 1};
    snprintf(setup.name, sizeof setup.name, "%s", kind->name);
    bool made = !ioctl(fd, UI_SET_EVBIT, EV_KEY) && !ioctl(fd, UI_SET_EVBIT, EV_SYN);
    if (kind->keyboard) {
        for (int key = KEY_ESC; key <= KEY_SPACE; key++) made = made && !ioctl(fd, UI_SET_KEYBIT, key);
    } else {
        made = made && !ioctl(fd, UI_SET_EVBIT, EV_ABS) && !ioctl(fd, UI_SET_EVBIT, EV_FF) &&
               !ioctl(fd, UI_SET_FFBIT, FF_RUMBLE);
        for (size_t i = 0; i < sizeof xbox_360_keys / sizeof xbox_360_keys[0]; i++)
            made = made && !ioctl(fd, UI_SET_KEYBIT, xbox_360_keys[i]);
        for (size_t i = 0; i < sizeof xbox_360_axes / sizeof xbox_360_axes[0]; i++) {
            struct uinput_abs_setup axis = {.code = xbox_360_axes[i].code,
                                            .absinfo = {.minimum = xbox_360_axes[i].minimum,
                                                        .maximum = xbox_360_axes[i].maximum}};
            made = made && !ioctl(fd, UI_SET_ABSBIT, axis.code) && !ioctl(fd, UI_ABS_SETUP, &axis);
        }
    }
    if (!made) return "uinput refused the device";
    // Heard from before the device is made, so its node's event is among those heard.
    int events = hear_udev();
    if (events < 0) {
        snprintf(reason, sizeof reason, "udev's events cannot be heard: %s", strerror(errno));
        return reason;
    }
    char input[64] = "";
    made = !ioctl(fd, UI_DEV_SETUP, &setup) && !ioctl(fd, UI_DEV_CREATE) &&
           ioctl(fd, UI_GET_SYSNAME(sizeof input), input) >= 0;
    if (!made) {
        close(events);
        return "uinput refused the device";
    }
    char sysfs_folder[128];
    snprintf(sysfs_folder, sizeof sysfs_folder, "/sys/devices/virtual/input/%s", input);
    DIR *entries = opendir(sysfs_folder);
    for (struct dirent *entry; entries && (entry = readdir(entries));)
        if (!strncmp(entry->d_name, "event", 5))
            snprintf(device->node, sizeof device->node, "/dev/input/%s", entry->d_name);
    if (entries) closedir(entries);
    bool usable = device->node[0] && wait_until_usable(events, device->node);
    close(events);
    if (!device->node[0]) return "the device's event node was not found in sysfs";
    if (!usable) return "the event nodes uinput makes do not open read-write";
    return "";
}

static void destroy_virtual(virtual_device *device) {
    if (device->uinput < 0) return;
    ioctl(device->uinput, UI_DEV_DESTROY);
    close(device->uinput);
    device->uinput = -1;
}

static void emit(virtual_device *device, uint16_t type, uint16_t code, int32_t value) {
    struct input_event event = {.type = type, .code = code, .value = value};
    test_check(write(device->uinput, &event, sizeof event) == sizeof event, __FILE__, __LINE__, "emit");
}

// Why virtual devices cannot be made and read here, or NULL when they can: off GitHub Actions, never, and there tried
// with a device made and destroyed.
static const char *why_no_virtual_devices(void) {
    const char *actions = getenv("GITHUB_ACTIONS");
    if (!actions || strcmp(actions, "true") != 0)
        return "the devices uinput makes are the machine's, seen by every program reading input, so it is left to CI";
    static char reason[192];
    virtual_device device;
    const char *problem = make_virtual(&device, &virtual_xbox_360);
    destroy_virtual(&device);
    if (!problem[0]) return nullptr;
    snprintf(reason, sizeof reason, "%s; CI's Linux jobs grant it", problem);
    return reason;
}

#define SKIP_WITHOUT_VIRTUAL_DEVICES()                                                                                 \
    do {                                                                                                               \
        const char *why_ = why_no_virtual_devices();                                                                   \
        if (why_) SKIP("%s", why_);                                                                                    \
    } while (0)

// The folder the backend watches, the test's own, and the links in it.

static char folder[] = "/tmp/cog-evdev-XXXXXX";

static void make_folder(void) {
    test_check(mkdtemp(folder) != nullptr, __FILE__, __LINE__, "mkdtemp");
}

// Links the folder's file to target.
static void link_node(const char *file, const char *target) {
    char path[160];
    snprintf(path, sizeof path, "%s/%s", folder, file);
    test_check(!symlink(target, path), __FILE__, __LINE__, path);
}

// The folder removed with its links, at the child's end.
static void remove_folder(void) {
    DIR *entries = opendir(folder);
    for (struct dirent *entry; entries && (entry = readdir(entries));) {
        char path[160];
        snprintf(path, sizeof path, "%s/%s", folder, entry->d_name);
        if (entry->d_name[0] != '.') unlink(path);
    }
    if (entries) closedir(entries);
    rmdir(folder);
}

// Frames through the loop with a fake clock, each reading the gamepads at its start as cog_run's do.

static double now;

static double fake_clock(void) {
    return now;
}

static void update_nothing(void *) {}

static char heard[256]; // the connections the updates heard

static void hear_connection(void *, uint32_t slot, bool connected) {
    size_t length = strlen(heard);
    snprintf(heard + length, sizeof heard - length, "%s %u;", connected ? "connect" : "disconnect", slot);
}

static void start_reading(void) {
    cog_hooks = (cog_loop_hooks){.clock = fake_clock, .begin_frame = cog_linux_gamepads_read};
    platform_api->on_update(update_nothing, nullptr);
    platform_api->on_gamepad_connect(hear_connection, nullptr);
    cog_loop_start();
    make_folder();
    test_at_end(remove_folder);
    cog_linux_gamepads_start(folder);
}

static void stop_reading(void) {
    cog_linux_gamepads_stop();
    cog_loop_stop();
}

// One step: a frame's worth of time, the gamepads read, then an update.
static void step(void) {
    now += 1.0 / 60;
    cog_loop_step();
}

// Steam Input's virtual pads, stand-ins read beside a folder with no node, their real ones in a file of the test's.

static cog_linux_evdev_device make_stand_in_steam_pad(const char *name) {
    cog_linux_evdev_device device = make_stand_in_xbox_360();
    device.vendor = 0x28de;
    device.product = 0x11ff;
    device.version = 1;
    snprintf(device.name, sizeof device.name, "%s", name);
    return device;
}

TEST_CHILD(evdev_follows_steams_file) {
    cog_plugin_register_builtins();
    test_get_apis();
    use_steam_info();
    set_steam_variable("SteamDeck", "1");
    write_steam_info("[slot 0]\nVID=0x054c\nPID=0x0ce6\n[slot 1]\nVID=0x057e\nPID=0x2009\n");
    start_reading();
    const cog_linux_evdev_device pads[] = {make_stand_in_steam_pad("Microsoft X-Box 360 pad 1"),
                                           make_stand_in_steam_pad("Microsoft X-Box 360 pad 0"),
                                           make_stand_in_steam_pad("Microsoft X-Box 360 pad"),
                                           make_stand_in_xbox_360()};
    for (uint32_t slot = 0; slot < COG_GAMEPAD_COUNT; slot++)
        CHECK_EQ_UINT(slot, cog_linux_gamepad_connect(&pads[slot], -1));
    step();
    CHECK_EQ_INT(COG_GAMEPAD_FAMILY_SWITCH, platform_api->gamepad_get_family(0));
    CHECK_EQ_INT(COG_GAMEPAD_FAMILY_PLAYSTATION, platform_api->gamepad_get_family(1));
    CHECK_EQ_INT(COG_GAMEPAD_FAMILY_STEAM, platform_api->gamepad_get_family(2)); // its slot not known, on a Deck
    CHECK_EQ_INT(COG_GAMEPAD_FAMILY_XBOX, platform_api->gamepad_get_family(3));  // a real Xbox pad, on a Deck

    // Steam puts another pad in slot 1: read once 3 seconds have passed since the last read, and no sooner.
    now += 3;
    step();
    write_steam_info("[slot 0]\nVID=0x054c\nPID=0x0ce6\n[slot 1]\nVID=0x045e\nPID=0x0b13\n");
    now += 2.5;
    step();
    CHECK_EQ_INT(COG_GAMEPAD_FAMILY_SWITCH, platform_api->gamepad_get_family(0));
    now += 0.5;
    step();
    CHECK_EQ_INT(COG_GAMEPAD_FAMILY_XBOX, platform_api->gamepad_get_family(0));
    CHECK_EQ_INT(COG_GAMEPAD_FAMILY_PLAYSTATION, platform_api->gamepad_get_family(1));
    CHECK_EQ_STR("connect 0;connect 1;connect 2;connect 3;", heard); // with no event of its own
    stop_reading();
}

TEST(an_evdev_steam_virtual_pads_family_is_the_real_pads_and_follows_steams_file_while_it_stays_connected) {
    struct test_child child;
    SPAWN(evdev_follows_steams_file, &child);
    check_child(&child);
}

// The rumble the virtual pad was asked to upload and play, heard by a thread of the test's: uinput holds the upload
// until its device answers it.
typedef struct rumble_heard {
    virtual_device *device;
    struct ff_effect effect; // the effect uploaded
    struct input_event play; // the event that played it
} rumble_heard;

static void *hear_rumble(void *data) {
    rumble_heard *heard_rumble = data;
    int fd = heard_rumble->device->uinput;
    for (struct input_event event; read(fd, &event, sizeof event) == sizeof event;) {
        if (event.type == EV_UINPUT && event.code == UI_FF_UPLOAD) {
            struct uinput_ff_upload upload = {.request_id = (uint32_t)event.value};
            if (ioctl(fd, UI_BEGIN_FF_UPLOAD, &upload)) return nullptr;
            heard_rumble->effect = upload.effect;
            upload.retval = 0;
            ioctl(fd, UI_END_FF_UPLOAD, &upload);
        } else if (event.type == EV_FF) {
            heard_rumble->play = event;
            return nullptr;
        }
    }
    return nullptr;
}

TEST_CHILD(evdev_reads_a_virtual_pad) {
    cog_plugin_register_builtins();
    test_get_apis();
    virtual_device pad;
    CHECK_EQ_STR("", make_virtual(&pad, &virtual_xbox_360));
    start_reading();
    step();
    CHECK(!platform_api->is_gamepad_connected(0));

    // Plugged: it connects at the next step, its state as it is.
    link_node("event0", pad.node);
    step();
    CHECK_EQ_STR("connect 0;", heard);
    CHECK(platform_api->is_gamepad_connected(0));
    CHECK_EQ_STR(xbox_360_name, platform_api->gamepad_get_name(0));

    emit(&pad, EV_KEY, BTN_A, 1);
    emit(&pad, EV_ABS, ABS_X, 32767);
    emit(&pad, EV_ABS, ABS_Y, -32768);
    emit(&pad, EV_ABS, ABS_RZ, 255);
    emit(&pad, EV_SYN, SYN_REPORT, 0);
    step();
    CHECK(platform_api->is_gamepad_button_pressed(0, COG_GAMEPAD_SOUTH));
    CHECK_EQ_FLOAT(1, platform_api->gamepad_get_axis(0, COG_GAMEPAD_LEFT_X), 0);
    CHECK_EQ_FLOAT(-1, platform_api->gamepad_get_axis(0, COG_GAMEPAD_LEFT_Y), 0);
    CHECK_EQ_FLOAT(1, platform_api->gamepad_get_axis(0, COG_GAMEPAD_RIGHT_TRIGGER), 0);
    emit(&pad, EV_KEY, BTN_A, 0);
    emit(&pad, EV_SYN, SYN_REPORT, 0);
    step();
    CHECK(platform_api->is_gamepad_button_released(0, COG_GAMEPAD_SOUTH));

    // Rumble: strong for the low-frequency motor, weak for the high, the duration its length, uploaded and played.
    rumble_heard rumble = {.device = &pad};
    pthread_t hearer;
    CHECK(!pthread_create(&hearer, nullptr, hear_rumble, &rumble));
    platform_api->gamepad_rumble(0, 1, 0.5f, 0.25f);
    step();
    pthread_join(hearer, nullptr);
    CHECK_EQ_UINT(FF_RUMBLE, rumble.effect.type);
    CHECK_EQ_UINT(0xFFFF, rumble.effect.u.rumble.strong_magnitude);
    CHECK_EQ_UINT(0xFFFF / 2, rumble.effect.u.rumble.weak_magnitude);
    CHECK_EQ_UINT(250, rumble.effect.replay.length);
    CHECK_EQ_UINT(EV_FF, rumble.play.type);
    CHECK_EQ_INT(rumble.effect.id, rumble.play.code);
    CHECK_EQ_INT(1, rumble.play.value);

    // Destroyed: its node's read fails with ENODEV, which disconnects it.
    destroy_virtual(&pad);
    step();
    CHECK_EQ_STR("connect 0;disconnect 0;", heard);
    CHECK(!platform_api->is_gamepad_connected(0));
    stop_reading();
}

TEST(a_virtual_evdev_xbox_360_pad_connects_named_its_events_read_its_rumble_played_and_its_destruction_disconnects_it) {
    SKIP_WITHOUT_VIRTUAL_DEVICES();
    struct test_child child;
    SPAWN(evdev_reads_a_virtual_pad, &child);
    check_child(&child);
}

TEST_CHILD(evdev_leaves_out_virtual_devices) {
    cog_plugin_register_builtins();
    test_get_apis();
    virtual_device unknown, keyboard, pad;
    CHECK_EQ_STR("", make_virtual(&unknown, &(virtual_kind){"cog's unmapped pad", {BUS_USB, 0xc0c0, 0x0001, 1}}));
    CHECK_EQ_STR("", make_virtual(&keyboard, &(virtual_kind){xbox_360_name, xbox_360_id, true}));
    CHECK_EQ_STR("", make_virtual(&pad, &virtual_xbox_360));
    start_reading();
    link_node("event0", unknown.node);
    link_node("event1", keyboard.node);
    step();
    for (uint32_t slot = 0; slot < COG_GAMEPAD_COUNT; slot++) CHECK(!platform_api->is_gamepad_connected(slot));

    // Where a mapped pad takes the first slot.
    link_node("event2", pad.node);
    step();
    CHECK_EQ_STR("connect 0;", heard);
    stop_reading();
}

TEST(a_virtual_evdev_device_no_line_maps_or_with_a_keyboards_keys_alone_takes_no_slot) {
    SKIP_WITHOUT_VIRTUAL_DEVICES();
    struct test_child child;
    SPAWN(evdev_leaves_out_virtual_devices, &child);
    check_child(&child);
}

TEST_CHILD(evdev_opens_a_node_once_it_changes) {
    cog_plugin_register_builtins();
    test_get_apis();
    virtual_device pad;
    CHECK_EQ_STR("", make_virtual(&pad, &virtual_xbox_360));
    start_reading();
    // A node that does not open when it appears, as before udev grants access to it.
    char later[160];
    snprintf(later, sizeof later, "%s/later", folder);
    link_node("event0", later);
    step();
    CHECK(!platform_api->is_gamepad_connected(0));
    // Openable now, but not tried again until its attributes change.
    link_node("later", pad.node);
    step();
    CHECK(!platform_api->is_gamepad_connected(0));
    char node[160];
    snprintf(node, sizeof node, "%s/event0", folder);
    CHECK(!utimensat(AT_FDCWD, node, nullptr, AT_SYMLINK_NOFOLLOW));
    step();
    CHECK_EQ_STR("connect 0;", heard);
    stop_reading();
}

TEST(an_evdev_node_that_does_not_open_when_it_appears_is_opened_once_its_attributes_change) {
    SKIP_WITHOUT_VIRTUAL_DEVICES();
    struct test_child child;
    SPAWN(evdev_opens_a_node_once_it_changes, &child);
    check_child(&child);
}

#endif

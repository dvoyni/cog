// Gamepads on Linux: evdev's event nodes with keys and absolute axes, mapped through SDL_GameControllerDB and handed
// to the shared slots through platform.h's backend interface, with no udev (architecture.md, Input; platform.h). The
// code follows GLFW's evdev joysticks, numbering the inputs as SDL does, since the database's indices refer to SDL's
// order.
//
// Plugging is heard through inotify on the nodes' folder: a node created or whose attributes changed is opened, unless
// it is open already, and a node deleted disconnects its pad. udev grants access to a node only after it is made, so a
// node that cannot be opened when it appears is tried again at its next attribute change. Each node opens without
// blocking, read-write where allowed so that it can rumble, and is read each frame on the main thread; a read failing
// with ENODEV disconnects that pad alone. A pad left out while all four slots were taken connects once one is freed.
//
// Rumble is an FF_RUMBLE effect, strong for the low-frequency motor and weak for the high, the duration its length,
// uploaded into the one effect the pad keeps and played.

// O_CLOEXEC and PATH_MAX, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "platform/builtin/platform.h"
#include "cog.h"
#include "core/api.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <unistd.h>

static_assert(cog_linux_key_count == KEY_CNT && cog_linux_axis_count == ABS_CNT);

constexpr uint32_t max_hat_count = (ABS_HAT3Y - ABS_HAT0X + 1) / 2;
constexpr size_t node_file_size = 32; // an event node's name in its folder, with its terminator, at most

// A connected pad: its inputs numbered as SDL numbers them, their state, and what the slot was handed last.
typedef struct evdev_pad {
    int node;                  // -1 for a stand-in
    char file[node_file_size]; // its node's name in the folder; "" for a stand-in
    uint32_t slot;
    cog_gamepad_mapping mapping;
    int16_t button_of_key[KEY_CNT]; // the button each key code is, -1 for none
    int8_t input_of_axis[ABS_CNT];  // the axis each axis code is, or for a hat's code its hat; -1 for none
    int32_t minimums[ABS_CNT], maximums[ABS_CNT];
    uint32_t button_count, axis_count, hat_count;
    bool buttons[KEY_CNT];
    float axes[ABS_CNT];
    int8_t hat_directions[max_hat_count][2]; // each hat's x and y: -1, 0 or 1
    uint8_t hats[max_hat_count];             // SDL's direction bits
    cog_gamepad_layout_state handed;
    bool dropped;   // the kernel dropped events: those up to the next report are skipped, and it reads the state anew
    bool is_steam_virtual; // Steam Input's, whose family Steam tells
    int32_t steam_slot;    // Steam's number for it, -1 where its name gives none
    int16_t effect; // the rumble's uploaded effect, -1 before the first
} evdev_pad;

static struct {
    evdev_pad *pads[COG_GAMEPAD_COUNT]; // by slot
    char *folder;                 // the nodes', while started
    int watch;                    // the inotify instance watching it, -1 for none
    bool left_out;                // a node was skipped while all four slots were taken
    double steam_checked_at;      // when the families of Steam's virtual pads were last read, in the engine's time
} gamepads = {.watch = -1};

static bool has_bit(const uint8_t *bits, uint32_t bit) {
    return bits[bit / 8] >> (bit % 8) & 1;
}

static bool has_any_bit(const uint8_t *bits, size_t size) {
    for (size_t i = 0; i < size; i++)
        if (bits[i]) return true;
    return false;
}

static bool is_hat_code(uint32_t code) {
    return code >= ABS_HAT0X && code <= ABS_HAT3Y;
}

// value scaled from its range to -1 to 1, as GLFW scales it; 0 for an axis without a range.
static float scale_axis(int32_t value, int32_t minimum, int32_t maximum) {
    if (maximum <= minimum) return 0;
    double scaled = ((double)value - minimum) / ((double)maximum - minimum) * 2 - 1;
    return (float)(scaled < -1 ? -1 : scaled > 1 ? 1 : scaled);
}

static void set_axis(evdev_pad *pad, uint32_t code, int32_t value) {
    int8_t input = pad->input_of_axis[code];
    if (!is_hat_code(code)) {
        pad->axes[input] = scale_axis(value, pad->minimums[code], pad->maximums[code]);
        return;
    }
    int8_t *direction = pad->hat_directions[input];
    direction[(code - ABS_HAT0X) % 2] = (int8_t)((value > 0) - (value < 0));
    pad->hats[input] = (uint8_t)((direction[1] < 0 ? 1 : 0) | (direction[0] > 0 ? 2 : 0) | (direction[1] > 0 ? 4 : 0) |
                               (direction[0] < 0 ? 8 : 0));
}

// Takes device's keys down and axes' values as the pad's state.
static void set_state(evdev_pad *pad, const cog_linux_evdev_device *device) {
    for (uint32_t code = 0; code < KEY_CNT; code++)
        if (pad->button_of_key[code] >= 0) pad->buttons[pad->button_of_key[code]] = has_bit(device->keys_down, code);
    for (uint32_t code = 0; code < ABS_CNT; code++)
        if (pad->input_of_axis[code] >= 0) set_axis(pad, code, device->ranges[code].value);
}

// Hands the slot what changed in the standard layout since it was last handed.
static void hand_changes(evdev_pad *pad) {
    cog_gamepad_raw_state raw = {
        pad->axes, pad->axis_count, pad->buttons, pad->button_count, pad->hats, pad->hat_count,
    };
    cog_gamepad_layout_state now = cog_gamepad_apply_mapping(&pad->mapping, &raw);
    for (uint32_t i = 0; i < COG_GAMEPAD_BUTTON_COUNT; i++)
        if (now.buttons[i] != pad->handed.buttons[i])
            cog_input_gamepad_button(pad->slot, (cog_gamepad_button)i, now.buttons[i]);
    for (uint32_t i = 0; i < COG_GAMEPAD_AXIS_COUNT; i++)
        if (now.axes[i] != pad->handed.axes[i]) cog_input_gamepad_axis(pad->slot, (cog_gamepad_axis)i, now.axes[i]);
    pad->handed = now;
}

// Reads node's device through its ioctls; false where it is no evdev node.
static bool read_device(int node, cog_linux_evdev_device *device) {
    *device = (cog_linux_evdev_device){};
    struct input_id id;
    if (ioctl(node, EVIOCGID, &id) < 0 || ioctl(node, EVIOCGBIT(EV_KEY, sizeof device->keys), device->keys) < 0 ||
        ioctl(node, EVIOCGBIT(EV_ABS, sizeof device->axes), device->axes) < 0 ||
        ioctl(node, EVIOCGKEY(sizeof device->keys_down), device->keys_down) < 0)
        return false;
    device->bus = id.bustype;
    device->vendor = id.vendor;
    device->product = id.product;
    device->version = id.version;
    if (ioctl(node, EVIOCGNAME(sizeof device->name - 1), device->name) < 0) device->name[0] = '\0';
    for (uint32_t code = 0; code < ABS_CNT; code++) {
        struct input_absinfo info;
        if (!has_bit(device->axes, code) || ioctl(node, EVIOCGABS(code), &info) < 0) continue;
        device->ranges[code].value = info.value;
        device->ranges[code].minimum = info.minimum;
        device->ranges[code].maximum = info.maximum;
    }
    return true;
}

// Plays the pad's effect with value 1, or stops it with 0.
static void play(evdev_pad *pad, int32_t value) {
    struct input_event event = {.type = EV_FF, .code = (uint16_t)pad->effect, .value = value};
    if (write(pad->node, &event, sizeof event) != sizeof event)
        core_api->fail_later("gamepad in slot %u: its rumble does not play: %s", pad->slot, strerror(errno));
}

// The slot's backend rumble, for a node opened read-write with FF_RUMBLE.
static void rumble(void *device, float low, float high, float seconds) {
    evdev_pad *pad = device;
    double milliseconds = (double)seconds * 1000 + 0.5;
    if ((low <= 0 && high <= 0) || milliseconds < 1) {
        if (pad->effect >= 0) play(pad, 0);
        return;
    }
    // A length of 0 would play for ever, and the longest an effect holds is 0xFFFF ms.
    struct ff_effect effect = {
        .type = FF_RUMBLE,
        .id = pad->effect,
        .replay.length = (uint16_t)(milliseconds > 0xFFFF ? 0xFFFF : milliseconds),
        .u.rumble = {.strong_magnitude = (uint16_t)(low * 0xFFFF), .weak_magnitude = (uint16_t)(high * 0xFFFF)},
    };
    if (ioctl(pad->node, EVIOCSFF, &effect) < 0) {
        core_api->fail_later("gamepad in slot %u: its rumble does not upload: %s", pad->slot, strerror(errno));
        return;
    }
    pad->effect = effect.id;
    play(pad, 1);
}

// Whether node was opened read-write and has FF_RUMBLE.
static bool can_rumble(int node) {
    uint8_t effects[FF_CNT / 8] = {};
    return node >= 0 && (fcntl(node, F_GETFL) & O_ACCMODE) == O_RDWR &&
           ioctl(node, EVIOCGBIT(EV_FF, sizeof effects), effects) >= 0 && has_bit(effects, FF_RUMBLE);
}

// Numbers device's inputs into pad as SDL numbers them: buttons by key code from BTN_JOYSTICK up, then those below it;
// absolute axes in code order, the hats' codes apart, then each hat with either of its codes.
static void number_inputs(evdev_pad *pad, const cog_linux_evdev_device *device) {
    memset(pad->button_of_key, -1, sizeof pad->button_of_key);
    memset(pad->input_of_axis, -1, sizeof pad->input_of_axis);
    for (uint32_t i = 0; i < KEY_MAX; i++) {
        uint32_t code = (BTN_JOYSTICK + i) % KEY_MAX;
        if (has_bit(device->keys, code)) pad->button_of_key[code] = (int16_t)pad->button_count++;
    }
    for (uint32_t code = 0; code < ABS_MAX; code++) {
        if (is_hat_code(code) || !has_bit(device->axes, code)) continue;
        pad->input_of_axis[code] = (int8_t)pad->axis_count++;
        pad->minimums[code] = device->ranges[code].minimum;
        pad->maximums[code] = device->ranges[code].maximum;
    }
    for (uint32_t code = ABS_HAT0X; code <= ABS_HAT3Y; code += 2) {
        if (!has_bit(device->axes, code) && !has_bit(device->axes, code + 1)) continue;
        pad->input_of_axis[code] = pad->input_of_axis[code + 1] = (int8_t)pad->hat_count++;
    }
}

// Steam's slot in its virtual pad's name, "Microsoft X-Box 360 pad 0", as SDL reads it: -1 without one.
static int32_t read_steam_slot(const char *name) {
    int slot;
    const char *numbered = strstr(name, "pad ");
    return numbered && sscanf(numbered, "pad %d", &slot) == 1 ? slot : -1;
}

uint32_t cog_linux_gamepad_connect(const cog_linux_evdev_device *device, int node) {
    if (!has_any_bit(device->keys, sizeof device->keys) || !has_any_bit(device->axes, sizeof device->axes))
        return COG_GAMEPAD_COUNT;
    cog_gamepad_mapping mapping;
    cog_gamepad_guid guid =
        cog_gamepad_make_guid(device->bus, device->vendor, device->product, device->version, device->name);
    if (!cog_gamepad_find_mapping(guid, &mapping)) return COG_GAMEPAD_COUNT;
    evdev_pad *pad = core_api->alloc_zero(sizeof *pad);
    pad->node = node;
    pad->mapping = mapping;
    pad->effect = -1;
    number_inputs(pad, device);
    pad->is_steam_virtual = cog_is_steam_virtual_gamepad(device->vendor, device->product);
    pad->steam_slot = read_steam_slot(device->name);
    cog_gamepad_family family =
        cog_gamepad_find_family_through_steam(device->vendor, device->product, device->name, pad->steam_slot);
    pad->slot = cog_input_gamepad_connect(device->name, family, can_rumble(node) ? rumble : nullptr, pad);
    if (pad->slot == COG_GAMEPAD_COUNT) {
        core_api->free(pad);
        return COG_GAMEPAD_COUNT;
    }
    gamepads.pads[pad->slot] = pad;
    set_state(pad, device);
    hand_changes(pad);
    return pad->slot;
}

void cog_linux_gamepad_event(uint32_t slot, uint16_t type, uint16_t code, int32_t value) {
    evdev_pad *pad = slot < COG_GAMEPAD_COUNT ? gamepads.pads[slot] : nullptr;
    if (!pad) return;
    if (type == EV_SYN && code == SYN_DROPPED) {
        pad->dropped = true;
    } else if (type == EV_SYN && code == SYN_REPORT) {
        cog_linux_evdev_device device;
        if (pad->dropped && pad->node >= 0 && read_device(pad->node, &device)) set_state(pad, &device);
        pad->dropped = false;
        hand_changes(pad);
    } else if (!pad->dropped && type == EV_KEY && code < KEY_CNT && pad->button_of_key[code] >= 0) {
        pad->buttons[pad->button_of_key[code]] = value != 0;
    } else if (!pad->dropped && type == EV_ABS && code < ABS_CNT && pad->input_of_axis[code] >= 0) {
        set_axis(pad, code, value);
    }
}

void cog_linux_gamepad_disconnect(uint32_t slot) {
    evdev_pad *pad = slot < COG_GAMEPAD_COUNT ? gamepads.pads[slot] : nullptr;
    if (!pad) return;
    gamepads.pads[slot] = nullptr;
    cog_input_gamepad_disconnect(slot);
    if (pad->node >= 0) close(pad->node); // which erases its effects, ending a rumble playing
    core_api->free(pad);
}

// ---- the nodes

// Whether file names an event node: "event" and digits.
static bool is_event_node(const char *file) {
    if (strncmp(file, "event", 5) || !file[5] || strlen(file) >= node_file_size) return false;
    for (const char *c = file + 5; *c; c++)
        if (*c < '0' || *c > '9') return false;
    return true;
}

// The slot of the pad whose node is file, or COG_GAMEPAD_COUNT for none.
static uint32_t slot_of_node(const char *file) {
    for (uint32_t i = 0; i < COG_GAMEPAD_COUNT; i++)
        if (gamepads.pads[i] && !strcmp(gamepads.pads[i]->file, file)) return i;
    return COG_GAMEPAD_COUNT;
}

static bool has_free_slot(void) {
    for (uint32_t i = 0; i < COG_GAMEPAD_COUNT; i++)
        if (!gamepads.pads[i]) return true;
    return false;
}

// Opens the folder's node file and connects it, unless it is open already; one that cannot be opened is left for its
// next attribute change.
static void open_node(const char *file) {
    if (!is_event_node(file) || slot_of_node(file) < COG_GAMEPAD_COUNT) return;
    if (!has_free_slot()) {
        gamepads.left_out = true;
        return;
    }
    char path[PATH_MAX];
    if (snprintf(path, sizeof path, "%s/%s", gamepads.folder, file) >= (int)sizeof path) return;
    int node = open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (node < 0) node = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (node < 0) return;
    cog_linux_evdev_device device;
    uint32_t slot = read_device(node, &device) ? cog_linux_gamepad_connect(&device, node) : COG_GAMEPAD_COUNT;
    if (slot == COG_GAMEPAD_COUNT) {
        close(node);
        return;
    }
    strcpy(gamepads.pads[slot]->file, file);
}

// Opens the folder's nodes not open yet.
static void open_present(void) {
    DIR *folder = opendir(gamepads.folder);
    if (!folder) return;
    for (struct dirent *entry; (entry = readdir(folder));) open_node(entry->d_name);
    closedir(folder);
}

// The nodes created, changed and deleted since the last read.
static void read_plugging(void) {
    alignas(struct inotify_event) char buffer[4096];
    ssize_t size;
    while (gamepads.watch >= 0 && (size = read(gamepads.watch, buffer, sizeof buffer)) > 0) {
        for (ssize_t at = 0; at < size;) {
            const struct inotify_event *event = (const struct inotify_event *)(buffer + at);
            at += (ssize_t)(sizeof *event + event->len);
            if (!event->len) continue;
            if (event->mask & (IN_CREATE | IN_ATTRIB))
                open_node(event->name);
            else if (event->mask & IN_DELETE)
                cog_linux_gamepad_disconnect(slot_of_node(event->name));
        }
    }
}

// The pad's events since the last read, until its node has none left; ENODEV, its device gone, disconnects it.
static void read_pad(uint32_t slot) {
    struct input_event events[64];
    for (;;) {
        ssize_t size = read(gamepads.pads[slot]->node, events, sizeof events);
        if (size < 0 && errno == ENODEV) cog_linux_gamepad_disconnect(slot);
        if (size <= 0) return;
        for (size_t i = 0; i < (size_t)size / sizeof events[0]; i++)
            cog_linux_gamepad_event(slot, events[i].type, events[i].code, events[i].value);
        if ((size_t)size < sizeof events) return;
    }
}

// Reads the families of Steam's virtual pads again, every few seconds.
static void check_steam_gamepads(void) {
    if (!cog_steam_gamepads_take_check(&gamepads.steam_checked_at)) return;
    for (uint32_t i = 0; i < COG_GAMEPAD_COUNT; i++)
        if (gamepads.pads[i] && gamepads.pads[i]->is_steam_virtual)
            cog_input_gamepad_set_family(i, cog_steam_gamepad_find_family(gamepads.pads[i]->steam_slot));
}

void cog_linux_gamepads_start(const char *folder) {
    size_t size = strlen(folder) + 1;
    gamepads.folder = core_api->alloc(size);
    memcpy(gamepads.folder, folder, size);
    gamepads.watch = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    // Without the folder, as on a machine with no input devices, nothing is plugged.
    if (gamepads.watch >= 0 && inotify_add_watch(gamepads.watch, folder, IN_CREATE | IN_ATTRIB | IN_DELETE) < 0) {
        close(gamepads.watch);
        gamepads.watch = -1;
    }
    open_present();
}

void cog_linux_gamepads_read(void) {
    if (!gamepads.folder) return;
    read_plugging();
    for (uint32_t i = 0; i < COG_GAMEPAD_COUNT; i++)
        if (gamepads.pads[i] && gamepads.pads[i]->node >= 0) read_pad(i);
    if (gamepads.left_out && has_free_slot()) {
        gamepads.left_out = false;
        open_present();
    }
    check_steam_gamepads();
}

void cog_linux_gamepads_stop(void) {
    for (uint32_t i = 0; i < COG_GAMEPAD_COUNT; i++) cog_linux_gamepad_disconnect(i);
    if (gamepads.watch >= 0) close(gamepads.watch);
    core_api->free(gamepads.folder);
    gamepads.folder = nullptr;
    gamepads.watch = -1;
    gamepads.left_out = false;
    gamepads.steam_checked_at = 0;
}

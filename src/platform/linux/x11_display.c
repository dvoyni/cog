// Linux's X11 display: the monitors RandR gives, through libXrandr.so.2, and the one the display getters describe, the
// monitor holding the window's centre, or the primary one with no window (api.md, Window; architecture.md, Window:
// Display).
//
// A monitor is an active CRTC: its rectangle on the root and its mode's refresh rate, the dot clock over the mode's
// total pixels as xrandr computes it, 0 for a mode that gives none, as Xvfb's. The primary one is the primary output's
// CRTC, else the first. The monitors are read as the window opens and again at each of RandR's events on the root, and
// the display is reported then and as the window moves. Without RandR, the display is the X screen, at a rate of 0.

// getenv, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "core/core.h"
#include "platform/linux/x11.h"
#include "platform/platform.h"
#include "cog.h"
#include "core/api.h"

#include <stdlib.h>

typedef struct monitor {
    int32_t x, y; // its top left corner on the root
    cog_display_state display;
} monitor;

static struct {
    monitor *monitors; // from core_api->realloc
    uint32_t count;
    uint32_t primary;
    bool randr;     // whether the window's connection has RandR, its library loaded and the server offering it
    int event_base; // RandR's first event on it
} displays;

// Whether connection's server offers RandR, its library loaded, and its first event's number.
static bool has_randr(Display *connection, int *event_base) {
    int error_base;
    return !cog_xrandr_load() && cog_xrandr.XRRQueryExtension(connection, event_base, &error_base);
}

// The rate of the mode of id among resources' modes, as xrandr computes it; 0 where it gives none.
static float mode_rate(const XRRScreenResources *resources, RRMode id) {
    for (int i = 0; i < resources->nmode; i++) {
        const XRRModeInfo *mode = &resources->modes[i];
        if (mode->id != id) continue;
        double lines = mode->vTotal;
        if (mode->modeFlags & RR_DoubleScan) lines *= 2;
        if (mode->modeFlags & RR_Interlace) lines /= 2;
        return mode->hTotal && lines > 0 ? (float)((double)mode->dotClock / ((double)mode->hTotal * lines)) : 0;
    }
    return 0;
}

static void add_monitor(monitor added) {
    displays.monitors = core_api->realloc(displays.monitors, (displays.count + 1) * sizeof *displays.monitors);
    displays.monitors[displays.count++] = added;
}

// The monitors of connection's root, through RandR where it has it, else the X screen.
static void read_monitors(Display *connection, bool randr) {
    displays.count = displays.primary = 0;
    Window root = DefaultRootWindow(connection);
    XRRScreenResources *resources = randr ? cog_xrandr.XRRGetScreenResourcesCurrent(connection, root) : nullptr;
    if (resources) {
        RRCrtc primary = None;
        RROutput output = cog_xrandr.XRRGetOutputPrimary(connection, root);
        XRROutputInfo *output_info = output ? cog_xrandr.XRRGetOutputInfo(connection, resources, output) : nullptr;
        if (output_info) {
            primary = output_info->crtc;
            cog_xrandr.XRRFreeOutputInfo(output_info);
        }
        for (int i = 0; i < resources->ncrtc; i++) {
            XRRCrtcInfo *crtc = cog_xrandr.XRRGetCrtcInfo(connection, resources, resources->crtcs[i]);
            if (!crtc) continue;
            if (crtc->mode != None) {
                if (resources->crtcs[i] == primary) displays.primary = displays.count;
                cog_size size = {(int32_t)crtc->width, (int32_t)crtc->height};
                add_monitor((monitor){crtc->x, crtc->y, {size, mode_rate(resources, crtc->mode)}});
            }
            cog_xrandr.XRRFreeCrtcInfo(crtc);
        }
        cog_xrandr.XRRFreeScreenResources(resources);
    }
    if (displays.count) return;
    int screen = DefaultScreen(connection);
    add_monitor((monitor){0, 0, {{DisplayWidth(connection, screen), DisplayHeight(connection, screen)}, 0}});
}

// The monitor holding the point x, y on the root, or the primary one where none does.
static const monitor *monitor_holding(int32_t x, int32_t y) {
    for (uint32_t i = 0; i < displays.count; i++) {
        const monitor *each = &displays.monitors[i];
        if (x >= each->x && y >= each->y && x < each->x + each->display.size.w && y < each->y + each->display.size.h)
            return each;
    }
    return &displays.monitors[displays.primary];
}

void cog_x11_report_display(void) {
    Display *connection = cog_x11_connection();
    cog_size size = cog_window_reported()->size;
    int x, y;
    Window child;
    cog_xlib.XTranslateCoordinates(connection, cog_x11_window(), DefaultRootWindow(connection), size.w / 2, size.h / 2,
                                   &x, &y, &child);
    cog_display_report(&monitor_holding(x, y)->display);
}

void cog_x11_follow_display(void) {
    Display *connection = cog_x11_connection();
    displays.randr = has_randr(connection, &displays.event_base);
    if (displays.randr)
        cog_xrandr.XRRSelectInput(connection, DefaultRootWindow(connection),
                                  RRScreenChangeNotifyMask | RRCrtcChangeNotifyMask | RROutputChangeNotifyMask);
    read_monitors(connection, displays.randr);
    cog_x11_report_display();
}

void cog_x11_read_display_event(XEvent *event) {
    if (!displays.randr) return;
    if (event->type == displays.event_base + RRScreenChangeNotify)
        cog_xrandr.XRRUpdateConfiguration(event);
    else if (event->type != displays.event_base + RRNotify)
        return;
    read_monitors(cog_x11_connection(), true);
    cog_x11_report_display();
}

void cog_x11_report_first_display(void) {
    const char *name = getenv("DISPLAY");
    if (!name || !*name || cog_xlib_load()) return;
    // The window's connection, opened later, needs Xlib's threads before any connection opens.
    cog_xlib.XInitThreads();
    Display *connection = cog_xlib.XOpenDisplay(nullptr);
    if (!connection) return;
    int event_base;
    read_monitors(connection, has_randr(connection, &event_base));
    cog_display_report(&displays.monitors[displays.primary].display);
    cog_xlib.XCloseDisplay(connection);
}

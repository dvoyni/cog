// The touch keyboard's area on Windows: the window's InputPane, through IInputPaneInterop, from combase.dll loaded at
// run time, its occluded rectangle read each frame (architecture.md, Window; win32.h).
//
// The rectangle is in the screen's DIPs, so it is turned into pixels at the window's scale and into the client area,
// and cut to it. COM is initialised on the main thread as a single-threaded apartment while the window is open, which
// WinRT's activation needs, unless the game initialised it there first; where Windows gives the window no input pane,
// as on a server, the area stays empty.

#include "platform/builtin/platform.h"
#include "platform/builtin/windows/win32.h"
#include "cog.h"

#include <winstring.h>

// WinRT's names, kept here rather than taken from its headers, which C cannot include.
static const GUID iid_input_pane_interop = {0x75cf2c57, 0x9195, 0x4931, {0x83, 0x32, 0xf0, 0xb4, 0x09, 0xe9, 0x16, 0xaf}};
static const GUID iid_input_pane = {0x640ada70, 0x06f3, 0x4c87, {0xa6, 0x78, 0x98, 0x29, 0xc9, 0x12, 0x7c, 0x28}};
static const wchar_t input_pane_class[] = L"Windows.UI.ViewManagement.InputPane";

typedef struct winrt_rect {
    float x, y, width, height;
} winrt_rect;

// IInputPaneInterop and IInputPane, as far as cog calls them: IUnknown's and IInspectable's methods, then theirs.
typedef struct input_pane_interop input_pane_interop;
typedef struct input_pane input_pane;

typedef struct input_pane_interop_calls {
    HRESULT(STDMETHODCALLTYPE *query_interface)(input_pane_interop *, REFIID, void **);
    ULONG(STDMETHODCALLTYPE *add_ref)(input_pane_interop *);
    ULONG(STDMETHODCALLTYPE *release)(input_pane_interop *);
    void *get_iids, *get_runtime_class_name, *get_trust_level;
    HRESULT(STDMETHODCALLTYPE *get_for_window)(input_pane_interop *, HWND, REFIID, void **);
} input_pane_interop_calls;

struct input_pane_interop {
    const input_pane_interop_calls *calls;
};

typedef struct input_pane_calls {
    HRESULT(STDMETHODCALLTYPE *query_interface)(input_pane *, REFIID, void **);
    ULONG(STDMETHODCALLTYPE *add_ref)(input_pane *);
    ULONG(STDMETHODCALLTYPE *release)(input_pane *);
    void *get_iids, *get_runtime_class_name, *get_trust_level;
    void *add_showing, *remove_showing, *add_hiding, *remove_hiding;
    HRESULT(STDMETHODCALLTYPE *get_occluded_rect)(input_pane *, winrt_rect *);
} input_pane_calls;

struct input_pane {
    const input_pane_calls *calls;
};

static struct {
    bool com;         // initialised here, and so uninitialised as the window closes
    input_pane *pane; // the window's; NULL where Windows gives none
} pane;

void cog_windows_input_pane_open(HWND hwnd) {
    pane.com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
    HMODULE combase = GetModuleHandleW(L"combase.dll");
    if (!combase) return;
    typedef HRESULT(WINAPI * create_reference_fn)(PCWSTR, UINT32, HSTRING_HEADER *, HSTRING *);
    typedef HRESULT(WINAPI * get_factory_fn)(HSTRING, REFIID, void **);
    create_reference_fn create_reference =
        (create_reference_fn)(void *)GetProcAddress(combase, "WindowsCreateStringReference");
    get_factory_fn get_factory = (get_factory_fn)(void *)GetProcAddress(combase, "RoGetActivationFactory");
    HSTRING_HEADER header;
    HSTRING name;
    input_pane_interop *interop = nullptr;
    if (!create_reference || !get_factory ||
        FAILED(create_reference(input_pane_class, sizeof input_pane_class / sizeof *input_pane_class - 1, &header,
                                &name)) ||
        FAILED(get_factory(name, &iid_input_pane_interop, (void **)&interop)))
        return;
    if (FAILED(interop->calls->get_for_window(interop, hwnd, &iid_input_pane, (void **)&pane.pane))) pane.pane = nullptr;
    interop->calls->release(interop);
}

void cog_windows_input_pane_close(void) {
    if (pane.pane) pane.pane->calls->release(pane.pane);
    if (pane.com) CoUninitialize();
    pane = (typeof(pane)){};
}

cog_rect cog_windows_input_pane_area(HWND hwnd, cog_size client, float scale) {
    winrt_rect occluded;
    if (!pane.pane || FAILED(pane.pane->calls->get_occluded_rect(pane.pane, &occluded))) return (cog_rect){};
    POINT origin = {};
    ClientToScreen(hwnd, &origin);
    return cog_window_cut_rect(client, (cog_rect){occluded.x * scale - (float)origin.x,
                                                  occluded.y * scale - (float)origin.y, occluded.width * scale,
                                                  occluded.height * scale});
}

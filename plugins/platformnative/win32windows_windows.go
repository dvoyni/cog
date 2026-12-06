//go:build amd64 || arm64

package platformnative

import (
	"fmt"
	"math"
	"slices"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/win32"
)

// defaultWidth and defaultHeight are the size Open gives a window whose entry
// has a zero width or height, in window space, sdl3's default.
const (
	defaultWidth  = 800
	defaultHeight = 600
)

// win32Windows is the plugin's platform.WindowsSocket on Windows: it opens and
// closes Win32 windows and pumps their messages, reporting each window
// opened, the user's close of it, its focus and its resizes, and keeps the
// monitor each is on. Changing a window and its cursor are its
// unbuiltWindows' still, until they are built. platform calls it on
// the main thread alone.
type win32Windows struct {
	unbuiltWindows
	// plugin holds what the window system shares with the input source.
	plugin *Plugin
}

// Open opens window as a Win32 window, starting Windows first unless it is
// started, titled entry's title, its client area at entry's size in window
// space times the scale of the monitor Windows places it on, at 800x600 for a
// zero width or height, resizable, and shows and raises it unless entry hides
// it, where Windows lets the process take the foreground. It reports the
// window open from the next Pump, at its size in window space, its
// framebuffer's in pixels, its scale, and its native handle, the HINSTANCE
// and the HWND, and reads the monitor it is on for MonitorMetrics. Later
// Pumps report the user's close of it, which keeps it open, its focus and its
// resizes. It answers why Windows made or sized no window.
func (w win32Windows) Open(window platform.Window, entry platform.WindowEntry) error {
	if err := startSystem(w.plugin); err != nil {
		return err
	}
	size := entry.Size
	if size.Width <= 0 || size.Height <= 0 {
		size = platform.Size{Width: defaultWidth, Height: defaultHeight}
	}
	handle, err := win32.CreateWindow(entry.Title)
	if err != nil {
		return fmt.Errorf("platformnative: opening a window: %w", err)
	}
	scale := float64(win32.DPI(handle)) / win32.DefaultDPI
	if err := win32.SetClientSize(handle, int32(math.Round(float64(size.Width)*scale)), int32(math.Round(float64(size.Height)*scale))); err != nil {
		_ = win32.DestroyWindow(handle)
		return fmt.Errorf("platformnative: sizing a window: %w", err)
	}
	opened := win32Window{window: window, handle: handle}
	opened.reported.sizes = readSizes(handle)
	opened.readMonitor(true)
	state := &w.plugin.native
	state.windows = append(state.windows, opened)
	if !entry.Hidden {
		win32.ShowWindow(handle)
		win32.SetForegroundWindow(handle)
	}
	state.changes = append(state.changes, platform.WindowChange{
		Kind:            platform.WindowChangeOpened,
		Window:          window,
		Size:            opened.reported.sizes.size,
		FramebufferSize: opened.reported.sizes.framebuffer,
		Scale:           opened.reported.sizes.scale,
		Native:          platform.NativeHandle{System: platform.WindowSystemWindows, Display: win32.Instance(), Window: uintptr(handle)},
	})
	return nil
}

// Close destroys window's Win32 window at once, and drops what the next Pump
// would have reported of it. It reports nothing, as platform.WindowsSocket
// says; a window not open is left alone. It answers why Windows could not
// destroy it, which is forgotten all the same.
func (w win32Windows) Close(window platform.Window) error {
	state := &w.plugin.native
	index := state.find(window)
	if index < 0 {
		return nil
	}
	handle := state.windows[index].handle
	state.windows = slices.Delete(state.windows, index, index+1)
	state.changes = slices.DeleteFunc(state.changes, func(change platform.WindowChange) bool { return change.Window == window })
	state.received = slices.DeleteFunc(state.received, func(received receivedMessage) bool { return received.window == window })
	if err := win32.DestroyWindow(handle); err != nil {
		return fmt.Errorf("platformnative: closing a window: %w", err)
	}
	return nil
}

// Pump appends to changes what Open reported since the last Pump, then
// dispatches every message pending in the main thread's queue, never
// waiting, and appends what the window procedure received of the windows
// open meanwhile, in the order Windows sent it: the user's close of a window,
// which keeps it open, its gains and losses of the keyboard's focus, and its
// sizes, when they differ from the sizes last reported, a minimized window
// 0x0 until it is restored. The keys, each gain and loss of the focus and the
// layout's changes are the input source's, which its next AppendChanges
// reports in that order, the keys whose release Windows lost released last;
// until its first AppendChanges, Pump drops what the Pump before it left
// uncollected there, so a kernel that never runs input's ProcessInput keeps
// nothing of it. Before Windows is started it dispatches nothing.
func (w win32Windows) Pump(changes []platform.WindowChange) []platform.WindowChange {
	state := &w.plugin.native
	if !state.inputCollected {
		state.inputChanges = state.inputChanges[:0]
	}
	changes = append(changes, state.changes...)
	state.changes = state.changes[:0]
	if !state.started {
		return changes
	}
	win32.DispatchMessages()
	for index, received := range state.received {
		switch {
		case received.message == win32.MessageClose:
			changes = append(changes, platform.WindowChange{Kind: platform.WindowChangeCloseRequested, Window: received.window})
		case isKeyMessage(received.message):
			state.reportKey(state.received[index:])
		case received.message == win32.MessageInputLanguageChange:
			state.reportLayoutChange()
		default:
			if received.message == win32.MessageSetFocus || received.message == win32.MessageKillFocus {
				state.reportFocus(received.window, received.message == win32.MessageSetFocus)
			}
			changes = state.windows[state.find(received.window)].reportWindowState(changes, received.message)
		}
	}
	state.received = state.received[:0]
	state.releaseLostKeys()
	return changes
}

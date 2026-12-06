//go:build amd64 || arm64

package platformnative

import (
	"fmt"
	"math"
	"slices"

	"github.com/dvoyni/cog/plugins/input"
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
// closes Win32 windows and pumps their messages, reporting each window opened
// and the user's close of it, and keeps each window's cursor
// (win32cursor_windows.go). Changing a window and its monitor are its
// unbuiltWindows' still, until they are built. platform calls it on the main
// thread alone.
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
// and the HWND. Later Pumps report the user's close of it, which keeps it
// open. It answers why Windows made or sized no window.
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
	state := &w.plugin.native
	state.windows = append(state.windows, win32Window{window: window, handle: handle})
	if !entry.Hidden {
		win32.ShowWindow(handle)
		win32.SetForegroundWindow(handle)
	}
	width, height := win32.ClientSize(handle)
	state.changes = append(state.changes, platform.WindowChange{
		Kind:            platform.WindowChangeOpened,
		Window:          window,
		Size:            platform.Size{Width: int(math.Round(float64(width) / scale)), Height: int(math.Round(float64(height) / scale))},
		FramebufferSize: platform.Size{Width: int(width), Height: int(height)},
		Scale:           float32(scale),
		Native:          platform.NativeHandle{System: platform.WindowSystemWindows, Display: win32.Instance(), Window: uintptr(handle)},
	})
	return nil
}

// Close destroys window's Win32 window at once, lets the cursor go if it is
// held to it, and drops what the next Pump and AppendChanges would have
// reported of it. It reports nothing, as platform.WindowsSocket says; a
// window not open is left alone. It answers why Windows could not destroy
// it, which is forgotten all the same.
func (w win32Windows) Close(window platform.Window) error {
	state := &w.plugin.native
	index := state.find(window)
	if index < 0 {
		return nil
	}
	handle := state.windows[index].handle
	state.forgetCursor(handle)
	state.windows = slices.Delete(state.windows, index, index+1)
	state.changes = slices.DeleteFunc(state.changes, func(change platform.WindowChange) bool { return change.Window == window })
	state.received = slices.DeleteFunc(state.received, func(received receivedMessage) bool { return received.window == window })
	state.inputChanges = slices.DeleteFunc(state.inputChanges, func(change input.Change) bool { return change.Window == window })
	if err := win32.DestroyWindow(handle); err != nil {
		return fmt.Errorf("platformnative: closing a window: %w", err)
	}
	return nil
}

// Pump appends to changes what Open reported since the last Pump, then
// dispatches every message pending in the main thread's queue, never
// waiting, and appends what the window procedure received of the windows
// open meanwhile, in the order Windows sent it: the user's close of a window,
// which keeps it open. It keeps a locked cursor's raw motion for the input
// source, and holds the cursor again, or lets it go, after an activation, a
// move or a resize. Before Windows is started it dispatches nothing.
func (w win32Windows) Pump(changes []platform.WindowChange) []platform.WindowChange {
	state := &w.plugin.native
	changes = append(changes, state.changes...)
	state.changes = state.changes[:0]
	if !state.started {
		return changes
	}
	win32.DispatchMessages()
	refocus := false
	for _, received := range state.received {
		if received.message == win32.MessageClose {
			changes = append(changes, platform.WindowChange{Kind: platform.WindowChangeCloseRequested, Window: received.window})
		}
		if state.pumpCursor(received) {
			refocus = true
		}
	}
	state.received = state.received[:0]
	if refocus {
		_ = state.holdCursor()
		state.showCursor()
	}
	return changes
}

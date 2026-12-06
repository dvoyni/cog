//go:build amd64 || arm64

package platformnative

import (
	"fmt"
	"slices"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/appkit"
)

// appKitWindows is the plugin's platform.WindowsSocket on macOS. It opens and
// closes windows, each hosting a CAMetalLayer it owns, and reports their
// opening and the user's close; the methods of the socket it has yet to
// implement are its unbuiltWindows'.
type appKitWindows struct {
	unbuiltWindows
	// plugin holds what the window system shares with the input source.
	plugin *Plugin
}

// appKitWindow is a window open: platform's, its tag, and AppKit's.
type appKitWindow struct {
	window platform.Window
	tag    uintptr
	native appkit.Window
	cursor appKitCursor
}

// Open opens window's NSWindow at entry's size, titled as it asks, shown and
// made key unless hidden, and reports it at the next pump, with the window's
// content size, its backing scale and its CAMetalLayer as its native handle.
// Fullscreen is not applied yet.
func (w appKitWindows) Open(window platform.Window, entry platform.WindowEntry) error {
	state := &w.plugin.native
	state.lastTag++
	native, err := appkit.OpenWindow(state.lastTag, entry.Title, float64(entry.Size.Width), float64(entry.Size.Height), entry.Hidden)
	if err != nil {
		return fmt.Errorf("platformnative: opening a window: %w", err)
	}
	state.windows = append(state.windows, appKitWindow{window: window, tag: state.lastTag, native: native})
	width, height := native.ContentSize()
	size := platform.Size{Width: int(width + 0.5), Height: int(height + 0.5)}
	scale := float32(native.BackingScaleFactor())
	state.opened = append(state.opened, platform.WindowChange{
		Kind:            platform.WindowChangeOpened,
		Window:          window,
		Size:            size,
		FramebufferSize: framebufferSize(size, scale),
		Scale:           scale,
		Native:          platform.NativeHandle{System: platform.WindowSystemMacOS, Window: native.Layer()},
	})
	return nil
}

// Close closes window's NSWindow, dropping what it had yet to report, and
// releases its layer at the pump after the next, once gfx has let go of it.
func (w appKitWindows) Close(window platform.Window) error {
	state := &w.plugin.native
	index := state.find(window)
	if index < 0 {
		return fmt.Errorf("platformnative: closing %v, which is not open", window)
	}
	state.windows[index].releaseCursor()
	closed := state.windows[index].native
	closed.Close()
	state.closedLayers = append(state.closedLayers, closed.Layer())
	state.windows = slices.Delete(state.windows, index, index+1)
	state.opened = slices.DeleteFunc(state.opened, func(change platform.WindowChange) bool { return change.Window == window })
	return nil
}

// Pump reports the windows opened since the last pump, then reads every
// event pending and hands it to the application, and reports what the
// windows' delegates told meanwhile, in order, waiting for nothing.
func (w appKitWindows) Pump(changes []platform.WindowChange) []platform.WindowChange {
	state := &w.plugin.native
	state.releaseLayers()
	changes = append(changes, state.opened...)
	state.opened = state.opened[:0]
	pool := appkit.PushPool()
	changes = state.takeNotices(changes)
	for event := appkit.NextEvent(); event != 0; event = appkit.NextEvent() {
		state.followPointer(event)
		appkit.SendEvent(event)
		changes = state.takeNotices(changes)
	}
	state.holdCursors()
	appkit.PopPool(pool)
	return changes
}

// find answers the index of window in the windows open, or -1 where it is
// not open.
func (state *nativeState) find(window platform.Window) int {
	return slices.IndexFunc(state.windows, func(open appKitWindow) bool { return open.window == window })
}

// takeNotices appends to changes what the windows' delegates told since the
// last call, but of windows closed meanwhile, clears it, and answers
// changes.
func (state *nativeState) takeNotices(changes []platform.WindowChange) []platform.WindowChange {
	if len(appkit.Notices()) == 0 {
		return changes
	}
	for _, notice := range appkit.Notices() {
		index := slices.IndexFunc(state.windows, func(open appKitWindow) bool { return open.tag == notice.Tag })
		if index < 0 {
			continue
		}
		switch notice.Kind {
		case appkit.NoticeCloseRequested:
			changes = append(changes, platform.WindowChange{Kind: platform.WindowChangeCloseRequested, Window: state.windows[index].window})
		}
	}
	appkit.ClearNotices()
	return changes
}

// framebufferSize answers size in window space times scale, rounded, the
// pixels of a window's framebuffer.
func framebufferSize(size platform.Size, scale float32) platform.Size {
	return platform.Size{Width: int(float32(size.Width)*scale + 0.5), Height: int(float32(size.Height)*scale + 0.5)}
}

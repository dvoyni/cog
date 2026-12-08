//go:build amd64 || arm64

package host

import (
	"fmt"
	"slices"

	"github.com/dvoyni/cog/plugins/host/internal/appkit"
	"github.com/dvoyni/cog/plugins/platform"
)

// appKitWindows is the plugin's platform.WindowsSocket on macOS. It opens,
// changes and closes windows, each hosting a CAMetalLayer it owns, and
// reports their opening, their resizes, focus and monitor, and the user's
// close; the methods of the socket it has yet to implement are its
// unbuiltWindows'.
type appKitWindows struct {
	unbuiltWindows
	// plugin holds what the window system shares with the input source.
	plugin *Plugin
}

// appKitWindow is a window open: platform's, its tag, AppKit's, its
// fullscreen as the plugin applies it, its state as last reported, its
// cursor, and the mouse's buttons pressed in it, by bit from AppKit's button
// number, whose releases it reports.
type appKitWindow struct {
	window     platform.Window
	tag        uintptr
	native     appkit.Window
	fullscreen appKitFullscreen
	reported   appKitWindowState
	cursor     appKitCursor
	buttons    uint8
}

// Open opens window's NSWindow at entry's size, titled as it asks, shown,
// brought forward and made key unless hidden, and taken into fullscreen as
// Change takes it if asked, and reports it at the next pump, with the
// window's content size, its backing scale and its CAMetalLayer as its
// native handle, its monitor read. It answers an error, the window open all
// the same, where AppKit began no animation into fullscreen.
func (w appKitWindows) Open(window platform.Window, entry platform.WindowEntry) error {
	state := &w.plugin.native
	state.lastTag++
	native, err := appkit.OpenWindow(state.lastTag, entry.Title, float64(entry.Size.Width), float64(entry.Size.Height), entry.Hidden)
	if err != nil {
		return fmt.Errorf("host: opening a window: %w", err)
	}
	state.windows = append(state.windows, appKitWindow{window: window, tag: state.lastTag, native: native, fullscreen: appKitFullscreen{asked: entry.Fullscreen}})
	if entry.Fullscreen && !state.windows[len(state.windows)-1].applyFullscreen() {
		err = fmt.Errorf("host: AppKit took %v, opened, into no fullscreen", window)
	}
	size := contentSize(native)
	scale := float32(native.BackingScaleFactor())
	opened := &state.windows[len(state.windows)-1]
	opened.reported.size, opened.reported.scale = size, scale
	opened.readMonitor()
	state.opened = append(state.opened, platform.WindowChange{
		Kind:            platform.WindowChangeOpened,
		Window:          window,
		Size:            size,
		FramebufferSize: framebufferSize(size, scale),
		Scale:           scale,
		Native:          platform.NativeHandle{System: platform.WindowSystemMacOS, Window: native.Layer()},
	})
	return err
}

// Change applies to window what differs between previous and next, in this
// order: shown first, then titled, taken out of fullscreen before a resize and
// into it after, and hidden last. Showing brings the application forward. A
// change of fullscreen asked during AppKit's animation waits for its end, and
// a size asked while the window is fullscreen waits for it to leave, as
// appKitFullscreen keeps them. It answers an error for a window not open, and
// where AppKit began no animation into fullscreen or out of it.
func (w appKitWindows) Change(window platform.Window, previous, next platform.WindowEntry) error {
	state := &w.plugin.native
	index := state.find(window)
	if index < 0 {
		return fmt.Errorf("host: changing %v, which is not open", window)
	}
	changed := &state.windows[index]
	changed.fullscreen.asked = next.Fullscreen
	shown := previous.Hidden && !next.Hidden
	began := true
	if shown {
		changed.native.Show()
	}
	if previous.Title != next.Title {
		changed.native.SetTitle(next.Title)
	}
	if previous.Fullscreen && !next.Fullscreen {
		began = changed.applyFullscreen()
	}
	if !next.Fullscreen && (previous.Fullscreen || previous.Size != next.Size) && next.Size.Width > 0 && next.Size.Height > 0 {
		changed.resize(next.Size)
	}
	if next.Fullscreen && (!previous.Fullscreen || shown) {
		began = changed.applyFullscreen()
	}
	if !previous.Hidden && next.Hidden {
		changed.native.Hide()
	}
	if !began {
		return fmt.Errorf("host: AppKit took %v neither into fullscreen nor out of it", window)
	}
	return nil
}

// Close closes window's NSWindow, dropping what it had yet to report, and
// releases its layer at the pump after the next, once gfx has let go of it.
func (w appKitWindows) Close(window platform.Window) error {
	state := &w.plugin.native
	index := state.find(window)
	if index < 0 {
		return fmt.Errorf("host: closing %v, which is not open", window)
	}
	state.windows[index].releaseCursor()
	closed := state.windows[index].native
	closed.Close()
	state.closedLayers = append(state.closedLayers, closed.Layer())
	state.windows = slices.Delete(state.windows, index, index+1)
	state.opened = slices.DeleteFunc(state.opened, func(change platform.WindowChange) bool { return change.Window == window })
	return nil
}

// ReleaseNativeHandle does nothing: a window's layer lasts until it closes,
// so macOS never empties a handle.
func (appKitWindows) ReleaseNativeHandle(platform.Window) {}

// MonitorMetrics answers what the screen window is on measures, as last read:
// its size in pixels, its frame in points times its backing scale, and that
// scale. It answers false where window is on no screen, and for a window not
// open.
func (w appKitWindows) MonitorMetrics(window platform.Window) (platform.MonitorMetrics, bool) {
	state := &w.plugin.native
	index := state.find(window)
	if index < 0 {
		return platform.MonitorMetrics{}, false
	}
	reported := &state.windows[index].reported
	return reported.monitor, reported.monitorKnown
}

// Pump reports the windows opened since the last pump, then reads every
// event pending, keeping the mouse's and the keys' for the input source, and
// hands it to the application, but a key readKey keeps from it, which goes
// to the text input client of its window instead while a field is edited
// there, and is no key where an input method takes it, and reports what the
// windows' delegates and the application's told meanwhile, in order, waiting
// for nothing. What the delegates tell, the text
// committed and the keyboard layout's notification, which arrive as an event
// is read, the run loop run, are taken after each read, in order with the
// keys, then a minimize or a restore they did not tell. A session end held
// proceeds at the pump that finds every window closed, or the timeout
// passed.
func (w appKitWindows) Pump(changes []platform.WindowChange) []platform.WindowChange {
	state := &w.plugin.native
	state.releaseLayers()
	changes = append(changes, state.opened...)
	state.opened = state.opened[:0]
	pool := appkit.PushPool()
	for {
		event := appkit.NextEvent()
		state.followLayout()
		changes = state.takeNotices(changes)
		state.takeTyped()
		if event == 0 {
			break
		}
		state.followPointer(event)
		state.readMouse(event)
		read := len(state.inputChanges)
		if state.readKey(event) {
			// A key the text input system took is no key: the Return
			// committing a composition is not taken for the field's submit
			// before the text, nor Escape closing press-and-hold's menu for
			// its cancel. Its release input drops, holding no such key, as it
			// drops one Windows' input method took.
			if state.interpret(event) {
				state.inputChanges = state.inputChanges[:read]
			}
		} else {
			appkit.SendEvent(event)
		}
		changes = state.takeNotices(changes)
		state.takeTyped()
	}
	changes = state.followMinimizes(changes)
	state.holdCursors()
	appkit.PopPool(pool)
	if state.sessionEnd.proceed(len(state.windows)) {
		appkit.EndSession()
	}
	return changes
}

// find answers the index of window in the windows open, or -1 where it is
// not open.
func (state *nativeState) find(window platform.Window) int {
	return slices.IndexFunc(state.windows, func(open appKitWindow) bool { return open.window == window })
}

// findNative answers the index of the window open whose NSWindow is window,
// as an event names it, or -1 where none is.
func (state *nativeState) findNative(window uintptr) int {
	return slices.IndexFunc(state.windows, func(open appKitWindow) bool { return open.native.Is(window) })
}

// takeNotices takes what the windows' delegates and the application's told
// since the last call, but of windows closed meanwhile, and what they tell
// as it takes it, as a toggle of fullscreen it makes at an animation's end
// tells: it appends the changes they report to changes, a window's state as
// takeStateNotice reports it and a quit as a close request of every window
// open, forced at a session's end and unforced at the user's ⌘Q or the
// Dock's Quit, clears them, and answers changes.
func (state *nativeState) takeNotices(changes []platform.WindowChange) []platform.WindowChange {
	for next := 0; next < len(appkit.Notices()); next++ {
		notice := appkit.Notices()[next]
		switch notice.Kind {
		case appkit.NoticeSessionEnding:
			state.sessionEnd.hold()
			changes = state.requestCloses(changes, true)
			continue
		case appkit.NoticeQuitRequested:
			changes = state.requestCloses(changes, false)
			continue
		}
		index := slices.IndexFunc(state.windows, func(open appKitWindow) bool { return open.tag == notice.Tag })
		if index < 0 {
			continue
		}
		told := &state.windows[index]
		switch notice.Kind {
		case appkit.NoticeCloseRequested:
			changes = append(changes, platform.WindowChange{Kind: platform.WindowChangeCloseRequested, Window: told.window})
		case appkit.NoticeFullscreenBegan:
			told.fullscreen.animating = true
		case appkit.NoticeFullscreenEnded:
			told.endFullscreenAnimation()
		case appkit.NoticeFocused, appkit.NoticeUnfocused:
			changes = state.reportFocus(told, changes, notice.Kind == appkit.NoticeFocused)
		default:
			changes = told.takeStateNotice(notice.Kind, changes)
		}
	}
	appkit.ClearNotices()
	return changes
}

// contentSize answers the size of native's content in window space, its
// points rounded.
func contentSize(native appkit.Window) platform.Size {
	width, height := native.ContentSize()
	return platform.Size{Width: int(width + 0.5), Height: int(height + 0.5)}
}

// framebufferSize answers size in window space times scale, rounded, the
// pixels of a window's framebuffer.
func framebufferSize(size platform.Size, scale float32) platform.Size {
	return platform.Size{Width: int(float32(size.Width)*scale + 0.5), Height: int(float32(size.Height)*scale + 0.5)}
}

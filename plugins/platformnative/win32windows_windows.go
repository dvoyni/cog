//go:build amd64 || arm64

package platformnative

import (
	"errors"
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

// win32Windows is the plugin's platform.WindowsSocket on Windows: it opens,
// changes and closes Win32 windows and pumps their messages, reporting each
// window opened, the user's close of it, its focus and its resizes, keeps
// the monitor each is on, and keeps each window's cursor
// (win32cursor_windows.go). platform calls it on the main thread alone.
type win32Windows struct {
	unbuiltWindows
	// plugin holds what the window system shares with the input source.
	plugin *Plugin
}

// Open opens window as a Win32 window, starting Windows first unless it is
// started, titled entry's title, its client area at entry's size in window
// space times the scale of the monitor Windows places it on, at 800x600 for a
// zero width or height, resizable, fullscreen over its monitor if entry asks
// it, with no input context, so that no input method takes its keys until a
// text field is edited there, and shows and raises it unless entry hides it,
// where Windows lets the process take the foreground. It reports the window
// open from the next Pump, at its size in window space, its framebuffer's in
// pixels, its scale, and its native handle, the HINSTANCE and the HWND, and
// reads the monitor it is on for MonitorMetrics. Later Pumps report the
// user's close of it, which keeps it open, its focus and its resizes. It
// answers why Windows made, sized or put fullscreen no window.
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
	win32.DisableInputMethod(handle)
	opened := win32Window{window: window, handle: handle}
	if entry.Fullscreen {
		if opened.floating, err = win32.EnterFullscreen(handle); err != nil {
			_ = win32.DestroyWindow(handle)
			return fmt.Errorf("platformnative: putting a window fullscreen: %w", err)
		}
	}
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

// Change applies to window what differs between previous and next, in
// sdl3's order: it shows the window first, titles it, takes it out of
// fullscreen before resizing it and puts it in after, and hides it last.
// Fullscreen is borderless, over the rect of the monitor holding the
// window's centre, the one MonitorMetrics answers,
// and leaving it puts the window back where it was. The size, in window space
// as Open takes it, is applied only to a window not fullscreen, and again
// each time it leaves fullscreen, so a size asked while it is fullscreen is
// applied as it leaves; a zero width or height leaves it as it is. It
// answers an error for a window not open, and one naming each step Windows
// refused, having tried the others.
func (w win32Windows) Change(window platform.Window, previous, next platform.WindowEntry) error {
	state := &w.plugin.native
	index := state.find(window)
	if index < 0 {
		return fmt.Errorf("platformnative: changing %v, which is not open", window)
	}
	changed := &state.windows[index]
	var refused []error
	if previous.Hidden && !next.Hidden {
		win32.ShowWindow(changed.handle)
	}
	if previous.Title != next.Title {
		if err := win32.SetTitle(changed.handle, next.Title); err != nil {
			refused = append(refused, fmt.Errorf("platformnative: titling a window: %w", err))
		}
	}
	if previous.Fullscreen && !next.Fullscreen {
		if err := win32.LeaveFullscreen(changed.handle, changed.floating); err != nil {
			refused = append(refused, fmt.Errorf("platformnative: taking a window out of fullscreen: %w", err))
		}
	}
	if !next.Fullscreen && (previous.Fullscreen || previous.Size != next.Size) && next.Size.Width > 0 && next.Size.Height > 0 {
		scale := float64(win32.DPI(changed.handle)) / win32.DefaultDPI
		if err := win32.SetClientSize(changed.handle, int32(math.Round(float64(next.Size.Width)*scale)), int32(math.Round(float64(next.Size.Height)*scale))); err != nil {
			refused = append(refused, fmt.Errorf("platformnative: resizing a window: %w", err))
		}
	}
	if !previous.Fullscreen && next.Fullscreen {
		var err error
		if changed.floating, err = win32.EnterFullscreen(changed.handle); err != nil {
			refused = append(refused, fmt.Errorf("platformnative: putting a window fullscreen: %w", err))
		}
	}
	if !previous.Hidden && next.Hidden {
		win32.HideWindow(changed.handle)
	}
	return errors.Join(refused...)
}

// Close destroys window's Win32 window at once, lets the cursor go if it is
// held to it, forgets the pointer in it and its capture of the mouse, and
// drops what the next Pump and AppendChanges would have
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
	state.forgetMouse(handle)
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
// dispatches every message pending in the main thread's queue, never waiting,
// and appends what the window procedure received of the windows open
// meanwhile, in the order Windows sent it: the user's close of a window,
// which keeps it open, its gains and losses of the keyboard's focus, and its
// sizes, when they differ from the sizes last reported, a minimized window
// 0x0 until it is restored. It keeps a locked cursor's raw motion for the
// input source, and holds the cursor again, or lets it go, after a change of
// the focus, a move or a resize. The keys, each gain and loss of the focus,
// the layout's changes, a locked cursor's motion and the mouse are the input
// source's, which its next AppendChanges reports in that order, the
// characters typed in a window while its text input is on among them, the
// keys whose release Windows lost released last. It places a window's input
// method again as the window gains the focus, since the input context is the
// thread's, shared by its windows, and as its DPI changes. Until its first
// AppendChanges, Pump drops what the Pump before it left uncollected there,
// so a kernel that never runs input's ProcessInput keeps nothing of it. A
// session end the window procedure held is reported as a close request of
// every window open, once while it is held, and proceeds at the pump that
// finds every window closed or SessionEndTimeout passed. Before Windows is
// started it dispatches nothing.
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
	refocus := false
	for index, received := range state.received {
		switch {
		case received.message == win32.MessageClose:
			changes = append(changes, platform.WindowChange{Kind: platform.WindowChangeCloseRequested, Window: received.window})
		case received.message == win32.MessageQueryEndSession:
			if state.sessionEnd.hold() {
				changes = state.requestCloses(changes)
			}
		case isKeyMessage(received.message):
			state.reportKey(state.received[index:])
		case received.message == win32.MessageCharacter || received.message == win32.MessageUnicodeCharacter:
			state.reportCharacter(received)
		case received.message == win32.MessageInputLanguageChange:
			state.reportLayoutChange()
		default:
			if received.message == win32.MessageSetFocus || received.message == win32.MessageKillFocus {
				state.reportFocus(received.window, received.message == win32.MessageSetFocus)
			}
			if state.pumpCursor(received) {
				refocus = true
			}
			state.pumpMouse(received)
			opened := &state.windows[state.find(received.window)]
			changes = opened.reportWindowState(changes, received.message)
			if received.message == win32.MessageSetFocus || received.message == win32.MessageDPIChanged {
				opened.textInput.place(opened.handle, opened.reported.sizes.scale)
			}
		}
	}
	state.received = state.received[:0]
	state.proceedSessionEnd()
	state.releaseLostKeys()
	if refocus {
		_ = state.holdCursor()
		state.showCursor()
	}
	return changes
}

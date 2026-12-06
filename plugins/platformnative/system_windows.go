//go:build amd64 || arm64

package platformnative

import (
	"fmt"
	"slices"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/win32"
)

// nativeState is what Windows's window system shares with its input source:
// whether the system is started for the plugin, its windows open, in the
// order they opened, what Open reported for the next Pump, the messages the
// window procedure received for those windows since the last Pump, in the
// order Windows sent them, for Pump to decode, what Pump decoded of them for
// the input source's next AppendChanges, and the cursor.
type nativeState struct {
	started      bool
	windows      []win32Window
	changes      []platform.WindowChange
	received     []receivedMessage
	inputChanges []input.Change
	cursor       cursorState
}

// find answers the index of window in state's windows, or -1 if it is not
// open.
func (state *nativeState) find(window platform.Window) int {
	for index := range state.windows {
		if state.windows[index].window == window {
			return index
		}
	}
	return -1
}

// findHandle answers the index of the window whose handle is handle in
// state's windows, or -1 if none is.
func (state *nativeState) findHandle(handle win32.Window) int {
	for index := range state.windows {
		if state.windows[index].handle == handle {
			return index
		}
	}
	return -1
}

// win32Window is one window open: platform's name for it, its handle, and
// the cursor asked of it.
type win32Window struct {
	window platform.Window
	handle win32.Window
	cursor platform.CursorRequest
}

// receivedMessage is one message the window procedure received for a window
// open: platform's name for the window, and the message as Windows sent it,
// but for WM_INPUT, whose wParam and lParam are the mouse's raw motion, X and
// Y, as int32s, read as it arrived, since its handle lasts no longer.
type receivedMessage struct {
	window  platform.Window
	message uint32
	wParam  uintptr
	lParam  uintptr
}

// startedPlugins is every plugin Windows is started for, whose windows the
// window procedure scans for the one a message is for: the window procedure
// is one per process, and every window of the process's class is one of
// theirs. It is used on the main thread alone.
var startedPlugins []*Plugin

// bindSystem binds Windows's window system to platform.WindowsSocket and its
// input source to input.KeyboardMouseSocket, both over p, which runs over
// platform.WindowSystemWindows. It ignores config's LinuxWindowSystem, and
// fails no spawn.
func bindSystem(configurator *kernel.Configurator, p *Plugin, _ *Config) error {
	p.system = platform.WindowSystemWindows
	configurator.BindSocket[platform.WindowsSocket](win32Windows{unbuiltWindows: newUnbuiltWindows("Windows"), plugin: p})
	configurator.BindSocket[input.KeyboardMouseSocket](win32Input{plugin: p})
	return nil
}

// startSystem starts Windows for p, on the main thread, unless it is
// started: it resolves the Win32 calls, and for the first plugin started
// makes the process aware of each monitor's DPI, per-monitor v2, and
// registers the window class, whose procedure is receiveMessage. It answers
// why it could not.
func startSystem(p *Plugin) error {
	if p.native.started {
		return nil
	}
	if err := win32.Load(); err != nil {
		return fmt.Errorf("platformnative: %w", err)
	}
	if len(startedPlugins) == 0 {
		win32.SetPerMonitorDPIAwareness()
		if err := win32.RegisterWindowClass(receiveMessage); err != nil {
			return fmt.Errorf("platformnative: registering the window class: %w", err)
		}
	}
	startedPlugins = append(startedPlugins, p)
	p.native.started = true
	return nil
}

// stopSystem stops Windows for p, on the main thread, unless it is stopped:
// it destroys every window p has open, forgetting them and what the next Pump
// would have reported, and for the last plugin started unregisters the
// window class.
func stopSystem(p *Plugin) {
	if !p.native.started {
		return
	}
	p.native.releaseCursor()
	for _, opened := range p.native.windows {
		_ = win32.DestroyWindow(opened.handle)
	}
	p.native = nativeState{}
	startedPlugins = slices.DeleteFunc(startedPlugins, func(started *Plugin) bool { return started == p })
	if len(startedPlugins) == 0 {
		_ = win32.UnregisterWindowClass()
	}
}

// receiveMessage is the procedure of every window of the class: for a window
// a started plugin has open, it writes what Pump decodes into that plugin's
// received messages, answers the user's close with 0, which keeps the window,
// and the cursor's messages as receiveCursor does. Every other message, and
// every message of a window none has open, as during CreateWindow, Windows
// answers by default.
func receiveMessage(handle win32.Window, message uint32, wParam, lParam uintptr) uintptr {
	for _, started := range startedPlugins {
		state := &started.native
		index := state.findHandle(handle)
		if index < 0 {
			continue
		}
		if message == win32.MessageClose {
			state.keep(index, message, wParam, lParam)
			return 0
		}
		if answer, answered := state.receiveCursor(index, message, wParam, lParam); answered {
			return answer
		}
		break
	}
	return win32.DefaultWindowProcedure(handle, message, wParam, lParam)
}

// keep writes message, with wParam and lParam, received for the window at
// index in state's windows, into state's received messages for Pump.
func (state *nativeState) keep(index int, message uint32, wParam, lParam uintptr) {
	state.received = append(state.received, receivedMessage{window: state.windows[index].window, message: message, wParam: wParam, lParam: lParam})
}

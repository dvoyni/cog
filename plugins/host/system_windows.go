//go:build amd64 || arm64

package host

import (
	"fmt"
	"slices"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/host/internal/win32"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// nativeState is what Windows's window system shares with its input source:
// whether the system is started for the plugin, its windows open, in the
// order they opened, what Open reported for the next Pump, the messages the
// window procedure received for those windows since the last Pump, in the
// order Windows sent them, for Pump to decode, what Pump decoded of them for
// the input source's next AppendChanges, in order, and whether
// AppendChanges was ever called, what the input source keeps of the
// keyboard, the cursor and the mouse, and how a session end is held.
type nativeState struct {
	started        bool
	windows        []win32Window
	changes        []platform.WindowChange
	received       []receivedMessage
	inputChanges   []input.Change
	inputCollected bool
	keyboard       win32Keyboard
	cursor         cursorState
	mouse          mouseState
	sessionEnd     sessionEnd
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

// win32Window is one window open: platform's name for it, its handle, what
// the plugin last reported of it, where it was as it last went fullscreen,
// the cursor asked of it, and its text input.
type win32Window struct {
	window    platform.Window
	handle    win32.Window
	reported  reportedState
	floating  win32.FloatingRectangle
	cursor    platform.CursorRequest
	textInput textInput
}

// receivedMessage is one message the window procedure received for a window
// open: platform's name for the window, and the message as Windows sent it,
// but for WM_INPUT, whose wParam and lParam are the mouse's raw motion, X and
// Y, as int32s, read as it arrived, since its handle lasts no longer; a key's
// and a mouse button's or wheel's also the modifiers in force but the left
// Control, whether the left Control was down, and the message's time, as
// bufferKey read them.
type receivedMessage struct {
	window      platform.Window
	message     uint32
	wParam      uintptr
	lParam      uintptr
	modifiers   input.Modifiers
	leftControl bool
	time        uint32
}

// startedPlugins is every plugin Windows is started for, whose windows the
// window procedure scans for the one a message is for: the window procedure
// is one per process, and every window of the process's class is one of
// theirs. It is used on the main thread alone.
var startedPlugins []*Plugin

// bindSystem binds Windows's window system to platform.WindowsSocket and its
// input source to input.KeyboardMouseSocket, both over p, which runs over
// platform.WindowSystemWindows, holding a session end for config's
// SessionEndTimeout. It ignores config's LinuxWindowSystem, and fails no
// spawn.
func bindSystem(configurator *kernel.Configurator, p *Plugin, config *Config) error {
	p.system = platform.WindowSystemWindows
	p.native.sessionEnd = sessionEnd{timeout: config.SessionEndTimeout}
	configurator.BindSocket(kernel.Fill[platform.WindowsSocket](win32Windows{unbuiltWindows: newUnbuiltWindows("Windows"), plugin: p}))
	configurator.BindSocket(kernel.Fill[input.KeyboardMouseSocket](win32Input{plugin: p}))
	configurator.BindSocket(kernel.Fill[platform.DeviceSleepSocket](win32DeviceSleep{plugin: p}))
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
		return fmt.Errorf("host: %w", err)
	}
	if len(startedPlugins) == 0 {
		win32.SetPerMonitorDPIAwareness()
		if err := win32.RegisterWindowClass(receiveMessage); err != nil {
			return fmt.Errorf("host: registering the window class: %w", err)
		}
	}
	startedPlugins = append(startedPlugins, p)
	p.native.started = true
	return nil
}

// stopSystem lets the display sleep unless another plugin keeps the device
// awake, and stops Windows for p, on the main thread, unless it is stopped:
// it destroys every window p has open, and their reasons for holding a
// session end with them, forgetting them, what the next Pump would have
// reported and a session end held, and for the last plugin started
// unregisters the window class.
func stopSystem(p *Plugin) {
	win32DeviceSleep{plugin: p}.SetDeviceSleepAllowed(true)
	if !p.native.started {
		return
	}
	p.native.releaseCursor()
	for _, opened := range p.native.windows {
		_ = win32.DestroyWindow(opened.handle)
	}
	p.native = nativeState{sessionEnd: sessionEnd{timeout: p.native.sessionEnd.timeout}}
	startedPlugins = slices.DeleteFunc(startedPlugins, func(started *Plugin) bool { return started == p })
	if len(startedPlugins) == 0 {
		_ = win32.UnregisterWindowClass()
	}
}

// receiveMessage is the procedure of every window of the class: for a window
// a started plugin has open, it writes what Pump decodes into that plugin's
// received messages, the user's close, the focus, what moves, resizes and
// rescales the window, the keys, the layout's change, and the mouse's
// buttons, wheels, leave and lost capture, and the characters typed, and
// answers the user's close with 0, which keeps the window, a character with
// 0, and WM_UNICHAR's question whether it takes UTF-32 with 1, as SDL does.
// It answers a session end's WM_QUERYENDSESSION FALSE, holding the session,
// as blockSessionEnd gives each of the plugin's windows a reason. It answers
// the cursor's messages as receiveCursor does. As a window's DPI changes it
// scales the window's client area with the DPI and takes the rect Windows
// suggests, as Windows asks a window aware of each monitor's DPI to. It
// answers the window menu's command from the keyboard, as Alt released alone
// makes, with 0, so that no key waits in the menu's modal loop, as SDL does.
// Every other message, and every message of a window none has open, as
// during CreateWindow, Windows answers by default, Alt+F4 a close among them.
func receiveMessage(handle win32.Window, message uint32, wParam, lParam uintptr) uintptr {
	switch message {
	case win32.MessageClose:
		if bufferMessage(handle, message, wParam, lParam) != nil {
			return 0
		}
	case win32.MessageQueryEndSession:
		if bufferMessage(handle, message, wParam, lParam) != nil {
			blockSessionEnd(handle)
			return 0
		}
	case win32.MessageKeyDown, win32.MessageKeyUp, win32.MessageSystemKeyDown, win32.MessageSystemKeyUp:
		bufferKey(handle, message, wParam, lParam)
	case win32.MessageCharacter, win32.MessageUnicodeCharacter:
		if message == win32.MessageUnicodeCharacter && wParam == win32.UnicodeNoCharacter {
			return 1
		}
		if bufferMessage(handle, message, wParam, lParam) != nil {
			return 0
		}
	case win32.MessageSystemCommand:
		if wParam&0xFFF0 == win32.SystemCommandKeyMenu {
			return 0
		}
	case win32.MessageSetFocus, win32.MessageKillFocus, win32.MessageWindowPositionChanged, win32.MessageDisplayChange, win32.MessageInputLanguageChange:
		bufferMessage(handle, message, wParam, lParam)
	case win32.MessageGetDPIScaledSize:
		return win32.AnswerDPIScaledSize(handle, wParam, lParam)
	case win32.MessageDPIChanged:
		bufferMessage(handle, message, wParam, lParam)
		win32.MoveToSuggestedRect(handle, lParam)
		return 0
	default:
		if isMouseMessage(message) {
			bufferKey(handle, message, wParam, lParam)
		}
	}
	for _, started := range startedPlugins {
		if index := started.native.findHandle(handle); index >= 0 {
			if answer, answered := started.native.receiveCursor(index, message, wParam, lParam); answered {
				return answer
			}
			break
		}
	}
	return win32.DefaultWindowProcedure(handle, message, wParam, lParam)
}

// bufferMessage writes message to handle, with wParam and lParam, into the
// received messages of the started plugin that has handle's window open, and
// answers where, until the next is written, or nil where none has.
func bufferMessage(handle win32.Window, message uint32, wParam, lParam uintptr) *receivedMessage {
	for _, started := range startedPlugins {
		if index := started.native.findHandle(handle); index >= 0 {
			received := &started.native.received
			*received = append(*received, receivedMessage{window: started.native.windows[index].window, message: message, wParam: wParam, lParam: lParam})
			return &(*received)[len(*received)-1]
		}
	}
	return nil
}

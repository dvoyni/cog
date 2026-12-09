//go:build amd64 || arm64

package wayland

import "unsafe"

// What the package's users read of a frame's events, as the index of its
// callback in libdecor_frame_interface numbers them.
const (
	// LibdecorFrameConfigure is a frame's configure, which carries its content
	// size, both 0 where the client chooses it, and its window state.
	LibdecorFrameConfigure = 0
	// LibdecorFrameClose is the user's close of a frame's window.
	LibdecorFrameClose = 1
)

// The bits of libdecor_window_state that the package's users read.
const (
	LibdecorWindowStateMaximized   = 1 << 1
	LibdecorWindowStateFullscreen  = 1 << 2
	LibdecorWindowStateTiledLeft   = 1 << 3
	LibdecorWindowStateTiledRight  = 1 << 4
	LibdecorWindowStateTiledTop    = 1 << 5
	LibdecorWindowStateTiledBottom = 1 << 6
)

// configurationOutputs holds what a libdecor_configuration getter writes
// through its pointers: a content size, or a window state in its first
// word.
var configurationOutputs [2]int32

// configurationOutputsAddress is configurationOutputs' address, which
// nothing moves.
var configurationOutputsAddress = uintptr(unsafe.Pointer(&configurationOutputs))

// LibdecorFrame is a struct libdecor_frame*: a surface's toplevel through
// libdecor, with the decorations libdecor's plugin draws around it.
type LibdecorFrame uintptr

// Unref destroys the frame, its toplevel and its decorations, leaving its
// surface.
func (f LibdecorFrame) Unref() {
	callArguments[0] = uintptr(f)
	call(libdecorFrameUnref, 1)
}

// SetTitle sets the frame's title.
func (f LibdecorFrame) SetTitle(title string) {
	callArguments[0] = uintptr(f)
	callArguments[1] = copyText(title)
	call(libdecorFrameSetTitle, 2)
}

// SetAppID sets the frame's app ID.
func (f LibdecorFrame) SetAppID(appID string) {
	callArguments[0] = uintptr(f)
	callArguments[1] = copyText(appID)
	call(libdecorFrameSetAppID, 2)
}

// SetFullscreen asks for the frame fullscreen, on the output the compositor
// picks.
func (f LibdecorFrame) SetFullscreen() {
	callArguments[0] = uintptr(f)
	callArguments[1] = 0
	call(libdecorFrameSetFullscreen, 2)
}

// UnsetFullscreen asks for the frame out of fullscreen.
func (f LibdecorFrame) UnsetFullscreen() {
	callArguments[0] = uintptr(f)
	call(libdecorFrameUnsetFullscreen, 1)
}

// Map commits the frame's surface with no buffer, as a toplevel's first
// commit, which the compositor answers with the frame's first configure.
func (f LibdecorFrame) Map() {
	callArguments[0] = uintptr(f)
	call(libdecorFrameMap, 1)
}

// Commit makes width by height the frame's content size, its window
// geometry and its decorations', from its surface's next commit.
func (f LibdecorFrame) Commit(width, height int32) { f.commit(width, height, 0) }

// XDGSurface answers the frame's xdg_surface.
func (f LibdecorFrame) XDGSurface() Proxy {
	callArguments[0] = uintptr(f)
	return Proxy(call(libdecorFrameGetXDGSurface, 1))
}

// XDGToplevel answers the frame's xdg_toplevel, which libdecor makes as
// the frame is mapped, 0 before.
func (f LibdecorFrame) XDGToplevel() Proxy {
	callArguments[0] = uintptr(f)
	return Proxy(call(libdecorFrameGetXDGToplevel, 1))
}

// commit commits the frame's content size of width by height, and where
// configuration is not 0, acknowledges that configuration, taking its
// window state.
func (f LibdecorFrame) commit(width, height int32, configuration uintptr) {
	callArguments[0] = uintptr(width)
	callArguments[1] = uintptr(height)
	state := call(libdecorStateNew, 2)
	callArguments[0] = uintptr(f)
	callArguments[1] = state
	callArguments[2] = configuration
	call(libdecorFrameCommit, 3)
	callArguments[0] = state
	call(libdecorStateFree, 1)
}

// BufferLibdecorFrameConfigure buffers a configure of frame, whose events carry tag,
// of a content size of width by height, both 0 where the client chooses it,
// in window state, a libdecor_window_state, as libdecor's configure
// callback buffers the configure it is given. A test feeds it configures
// shaped as libdecor's.
func BufferLibdecorFrameConfigure(tag uintptr, frame LibdecorFrame, width, height int32, state uint32) {
	event := Event{Tag: tag, Proxy: Proxy(frame), Opcode: LibdecorFrameConfigure}
	event.arguments[0] = uint64(uint32(width))
	event.arguments[1] = uint64(uint32(height))
	event.arguments[2] = uint64(state)
	eventBuffer.events = append(eventBuffer.events, event)
}

// BufferLibdecorFrameClose is the close callback libdecor calls as the user closes
// frame, whose events carry userData, its tag: it buffers the close, and
// answers 0. A test feeds it closes as libdecor calls it.
func BufferLibdecorFrameClose(frame, userData uintptr) uintptr {
	eventBuffer.events = append(eventBuffer.events, Event{Tag: userData, Proxy: Proxy(frame), Opcode: LibdecorFrameClose})
	return 0
}

// handleFrameConfigure is the configure callback libdecor calls as frame,
// whose events carry userData, its tag, is configured: it buffers the
// content size and the window state configuration gives, and acknowledges
// configuration at once, since libdecor frees it as the callback returns:
// at the content size it gives, or where it gives none, at the frame's own,
// which the window's next commit of its size replaces. It answers 0.
func handleFrameConfigure(frame, configuration, userData uintptr) uintptr {
	callArguments[0] = configuration
	callArguments[1] = frame
	callArguments[2] = configurationOutputsAddress
	callArguments[3] = configurationOutputsAddress + 4
	width, height := int32(0), int32(0)
	if uint8(call(libdecorConfigurationGetContentSize, 4)) != 0 {
		width, height = configurationOutputs[0], configurationOutputs[1]
	}
	callArguments[0] = configuration
	callArguments[1] = configurationOutputsAddress
	state := uint32(0)
	if uint8(call(libdecorConfigurationGetWindowState, 2)) != 0 {
		state = uint32(configurationOutputs[0])
	}
	BufferLibdecorFrameConfigure(userData, LibdecorFrame(frame), width, height, state)
	acknowledgedWidth, acknowledgedHeight := width, height
	if width <= 0 || height <= 0 {
		callArguments[0] = frame
		acknowledgedWidth = int32(call(libdecorFrameGetContentWidth, 1))
		callArguments[0] = frame
		acknowledgedHeight = int32(call(libdecorFrameGetContentHeight, 1))
	}
	LibdecorFrame(frame).commit(acknowledgedWidth, acknowledgedHeight, configuration)
	return 0
}

// handleFrameCommit is the commit callback libdecor calls as its plugin
// redraws frame's decorations, which need its surface committed: gfx's next
// present commits it, so it does nothing, and answers 0.
func handleFrameCommit(frame, userData uintptr) uintptr { return 0 }

// handleFramePopupDismissal is the dismiss_popup callback libdecor calls
// for the popups of frame grabbing a seat: the package makes none, so it
// does nothing, and answers 0.
func handleFramePopupDismissal(frame, seatName, userData uintptr) uintptr { return 0 }

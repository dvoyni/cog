//go:build amd64 || arm64

package platformnative

import "github.com/dvoyni/cog/plugins/platformnative/internal/win32"

// sessionEndReason is why a window holds the end of the user's session,
// which Windows shows beside the game's name while it waits.
const sessionEndReason = "Closing"

// blockSessionEnd gives every window of the started plugin that has handle's
// window open sessionEndReason, so the session waits until the last of them
// closes, as the window procedure answers WM_QUERYENDSESSION FALSE.
func blockSessionEnd(handle win32.Window) {
	for _, started := range startedPlugins {
		if started.native.findHandle(handle) >= 0 {
			for _, open := range started.native.windows {
				_ = win32.BlockSessionEnd(open.handle, sessionEndReason)
			}
			return
		}
	}
}

// proceedSessionEnd lets the session end state holds proceed where no window
// is open or its timeout has passed, taking sessionEndReason from every
// window still open.
func (state *nativeState) proceedSessionEnd() {
	if !state.sessionEnd.proceed(len(state.windows)) {
		return
	}
	for _, open := range state.windows {
		_ = win32.UnblockSessionEnd(open.handle)
	}
}

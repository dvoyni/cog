//go:build amd64 || arm64

package platformnative

import "github.com/dvoyni/cog/plugins/platform"

// appKitFullscreen is a window's fullscreen as the plugin applies it. AppKit
// animates a window into fullscreen and out of it, ignoring or failing a
// toggle asked meanwhile, and applies a size asked in fullscreen at once,
// losing it as the window leaves: so a change of fullscreen asked during the
// animation waits for its end, and a size asked in fullscreen for the window
// to leave it.
type appKitFullscreen struct {
	// asked is whether the window was last asked to be fullscreen.
	asked bool
	// animating is set while AppKit's animation into fullscreen or out of
	// it runs, the game's or the user's.
	animating bool
	// waiting is set while a change of fullscreen asked during the
	// animation waits for its end.
	waiting bool
	// size is the size asked in fullscreen, which the window takes once it
	// has left: zero for none.
	size platform.Size
}

// applyFullscreen takes the window into fullscreen or out of it as last
// asked, where it is shown and not already so, or, while an animation runs,
// keeps the change for its end. It then gives the window a size kept for it,
// once it is out of fullscreen. It answers false where AppKit began no
// animation it was asked for.
func (open *appKitWindow) applyFullscreen() bool {
	fullscreen := &open.fullscreen
	if fullscreen.animating {
		fullscreen.waiting = true
		return true
	}
	fullscreen.waiting = false
	began := true
	if was := open.native.Fullscreen(); was != fullscreen.asked && open.native.Visible() {
		open.native.ToggleFullscreen()
		fullscreen.animating = open.native.Fullscreen() != was
		began = fullscreen.animating
	}
	open.applyKeptSize()
	return began
}

// resize sizes the window's content to size, or keeps size for the window
// to take as it leaves fullscreen, while it is in fullscreen or animating.
func (open *appKitWindow) resize(size platform.Size) {
	open.fullscreen.size = size
	open.applyKeptSize()
}

// applyKeptSize gives the window the size kept for it, if any, once it is
// out of fullscreen with no animation running.
func (open *appKitWindow) applyKeptSize() {
	size := open.fullscreen.size
	if size == (platform.Size{}) || open.fullscreen.animating || open.native.Fullscreen() {
		return
	}
	open.fullscreen.size = platform.Size{}
	open.native.SetContentSize(float64(size.Width), float64(size.Height))
}

// endFullscreenAnimation takes the end of AppKit's animation: it applies the
// change of fullscreen kept for it, or else the size kept for the window.
func (open *appKitWindow) endFullscreenAnimation() {
	open.fullscreen.animating = false
	if open.fullscreen.waiting {
		open.applyFullscreen()
		return
	}
	open.applyKeptSize()
}

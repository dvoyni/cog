package platform

import "github.com/dvoyni/cog/kernel"

// boundOnScreenKeyboard is the OnScreenKeyboard resource, over the socket of
// the bound keyboard. It has the reads alone, so the resource cannot be
// asserted into writing; writableOnScreenKeyboard adds the writes.
type boundOnScreenKeyboard struct {
	// keyboard is the socket of the bound keyboard, which resolves before any
	// Start; it answers nil with none bound.
	keyboard kernel.ExclusiveSocket[OnScreenKeyboardSocket]
}

// CoveredArea answers the bound keyboard's covered area in window, and the
// empty Rect with none bound.
func (k *boundOnScreenKeyboard) CoveredArea(window Window) Rect {
	keyboard := k.keyboard.Get()
	if keyboard == nil {
		return Rect{}
	}
	return keyboard.CoveredArea(window)
}

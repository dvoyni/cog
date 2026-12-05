package platform

// writableOnScreenKeyboard is the OnScreenKeyboard resource as
// ElevateOnScreenKeyboard gives it, adding the writes to the reads of
// boundOnScreenKeyboard.
type writableOnScreenKeyboard struct{ *boundOnScreenKeyboard }

// Show answers whether the bound keyboard opened, and false with none bound.
func (w writableOnScreenKeyboard) Show(window Window, field Rect) bool {
	keyboard := w.keyboard.Get()
	return keyboard != nil && keyboard.Show(window, field)
}

// Hide tells the bound keyboard to close, if one is bound.
func (w writableOnScreenKeyboard) Hide(window Window) {
	if keyboard := w.keyboard.Get(); keyboard != nil {
		keyboard.Hide(window)
	}
}

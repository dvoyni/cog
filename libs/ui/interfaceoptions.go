package ui

import (
	"cmp"
	"time"
)

// What InterfaceOptions' zero durations stand for.
const (
	defaultFocusRepeatDelay    = 400 * time.Millisecond
	defaultFocusRepeatInterval = 100 * time.Millisecond
)

// InterfaceOptions are what an Interface's behaviour is tuned by.
type InterfaceOptions struct {
	// AlwaysShowFocus keeps the focused look showing, which otherwise hides while the
	// pointer is in use.
	AlwaysShowFocus bool
	// FocusRepeatDelay is how long a navigation action is held until it acts again, and
	// FocusRepeatInterval how long from then until each time after, zero meaning 400 ms
	// and 100 ms. It acts once an update at most.
	FocusRepeatDelay    time.Duration
	FocusRepeatInterval time.Duration
}

// focusRepeatDelay is FocusRepeatDelay, or what zero means.
func (options *InterfaceOptions) focusRepeatDelay() time.Duration {
	return cmp.Or(options.FocusRepeatDelay, defaultFocusRepeatDelay)
}

// focusRepeatInterval is FocusRepeatInterval, or what zero means.
func (options *InterfaceOptions) focusRepeatInterval() time.Duration {
	return cmp.Or(options.FocusRepeatInterval, defaultFocusRepeatInterval)
}

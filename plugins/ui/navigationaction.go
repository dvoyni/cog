package ui

import engine "github.com/dvoyni/cog/libs/ui"

// NavigationAction is what a player asks of focus with keys and gamepad buttons, which
// FocusKeys binds them to, as libs/ui's says.
type NavigationAction = engine.NavigationAction

// The navigation actions, as libs/ui documents them.
const (
	NavigationUp       = engine.NavigationUp
	NavigationDown     = engine.NavigationDown
	NavigationLeft     = engine.NavigationLeft
	NavigationRight    = engine.NavigationRight
	NavigationNext     = engine.NavigationNext
	NavigationPrevious = engine.NavigationPrevious
	NavigationPress    = engine.NavigationPress
	NavigationDismiss  = engine.NavigationDismiss
	NavigationPageUp   = engine.NavigationPageUp
	NavigationPageDown = engine.NavigationPageDown
)

package ui

import engine "github.com/dvoyni/cog/libs/ui"

// Layout is how an element places its children, which Element.Layout changes, as
// libs/ui's says.
type Layout = engine.Layout

// The layouts, as libs/ui documents each.
const (
	LayoutNone       = engine.LayoutNone
	LayoutHorizontal = engine.LayoutHorizontal
	LayoutVertical   = engine.LayoutVertical
	LayoutGrid       = engine.LayoutGrid
)

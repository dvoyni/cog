package ui

import (
	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/platform"
)

// CursorShape is what the pointer looks like over an element, which Element.Cursor sets, as
// libs/ui's says.
type CursorShape = engine.CursorShape

// The shapes, each platform's of the same name, as libs/ui documents them.
const (
	CursorShapeDefault                  = engine.CursorShapeDefault
	CursorShapePointer                  = engine.CursorShapePointer
	CursorShapeText                     = engine.CursorShapeText
	CursorShapeCrosshair                = engine.CursorShapeCrosshair
	CursorShapeMove                     = engine.CursorShapeMove
	CursorShapeResizeNorthSouth         = engine.CursorShapeResizeNorthSouth
	CursorShapeResizeEastWest           = engine.CursorShapeResizeEastWest
	CursorShapeResizeNorthwestSoutheast = engine.CursorShapeResizeNorthwestSoutheast
	CursorShapeResizeNortheastSouthwest = engine.CursorShapeResizeNortheastSouthwest
	CursorShapeNotAllowed               = engine.CursorShapeNotAllowed
	CursorShapeWait                     = engine.CursorShapeWait
)

// platformCursorShapes are platform's shapes, by ui's.
var platformCursorShapes = [...]platform.CursorShape{
	CursorShapeDefault:                  platform.CursorShapeDefault,
	CursorShapePointer:                  platform.CursorShapePointer,
	CursorShapeText:                     platform.CursorShapeText,
	CursorShapeCrosshair:                platform.CursorShapeCrosshair,
	CursorShapeMove:                     platform.CursorShapeMove,
	CursorShapeResizeNorthSouth:         platform.CursorShapeResizeNorthSouth,
	CursorShapeResizeEastWest:           platform.CursorShapeResizeEastWest,
	CursorShapeResizeNorthwestSoutheast: platform.CursorShapeResizeNorthwestSoutheast,
	CursorShapeResizeNortheastSouthwest: platform.CursorShapeResizeNortheastSouthwest,
	CursorShapeNotAllowed:               platform.CursorShapeNotAllowed,
	CursorShapeWait:                     platform.CursorShapeWait,
}

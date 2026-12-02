package ui

import (
	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/canvas"
)

// Visual gives an element its own look and the size that look asks for, with
// params of type P. It is stateless and needs no registration, so a game's own is
// as ui's are: libs/ui's Visual, which says what each method is told, and which
// optional methods one may have beside them.
//
// Draw's command list is narrowed to the element: what is drawn into it takes the
// element's layer and clip in place of its own layer and order, and lies in the
// order of the calls. A clip of an entry's own cuts it further, as what is drawn in the
// content box of an element that scrolls is to be, by DrawnElement's ContentClip. Draw
// is not called for an element out of sight, as a row scrolled away, its box wholly
// outside its clip: a glow it draws past the box goes with it.
type Visual[P any] = engine.Visual[Measurer, canvas.CommandList, canvas.Material, P]

// DrawnElement is what a Visual's Draw is told of the element it draws. Material is the
// one a visual gives its entries, and TextMaterial its text, the zero one of either being
// canvas's default, and Measurer what it measures with, such as an image's size.
type DrawnElement = engine.DrawnElement[Measurer, canvas.Material]

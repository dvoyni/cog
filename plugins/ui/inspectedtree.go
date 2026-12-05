package ui

import (
	"fmt"
	"strings"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
)

// InspectedTree is one tree of an Inspection, as it was last laid out.
type InspectedTree[ID comparable] struct {
	// Camera is the one it is seen through: what SetCamera gave, or ui's default one,
	// with the layers it takes.
	Camera canvas.Camera
	// IsVisible is whether the tree is drawn: not where its camera showed nothing as the
	// tree was laid out, into no window, one of no size or a texture render does not
	// hold, nor where the default camera has no layer to take.
	IsVisible bool
	// Window is the window the camera shows it in, the main one for a camera that names
	// none, and the zero one for a texture's and where it was not open.
	Window platform.Window
	// Update is the beat of the update it was laid out in.
	Update metronome.Beat
	// Screen is the screen it was laid out on, in the camera's units, cut to whole pixels
	// where it is on them, SafeArea the part of it the window's safe area shows, which the
	// roots but CoverScreen ones were laid out inside, cut inward to them, PixelsPerUnit its
	// pixels to a unit, and FloatingPointPosition whether nothing was rounded.
	Screen                m.Rect
	SafeArea              m.Rect
	PixelsPerUnit         float32
	FloatingPointPosition bool
	// Elements are the roots and everything inside them, in the tree's order: roots in
	// the order they were added, a parent before its children, children in their order.
	Elements []InspectedElement[ID]
}

// String writes the tree as text: its update, the camera and the window it is seen in, its
// screen, its safe area where that is less than the screen, and then its elements, each on
// lines of its own, indented under its parent's, as InspectedElement.String writes it.
func (t InspectedTree[ID]) String() string {
	var text strings.Builder
	fmt.Fprintf(&text, "laid out in update %d, ", t.Update.Tick)
	if t.IsVisible {
		target := fmt.Sprintf("window %v", t.Window)
		if t.Camera.Texture != (render.Texture{}) {
			target = "a texture"
		}
		fmt.Fprintf(&text, "seen in %s by a camera of order %d and %s", target, t.Camera.Order, describeLayers(t.Camera))
	} else {
		text.WriteString("not drawn")
	}
	fmt.Fprintf(&text, "\n  screen (%g, %g) %g×%g, %g px/unit", t.Screen.X, t.Screen.Y, t.Screen.Width, t.Screen.Height, t.PixelsPerUnit)
	if t.SafeArea != t.Screen {
		fmt.Fprintf(&text, ", safe area (%g, %g) %g×%g", t.SafeArea.X, t.SafeArea.Y, t.SafeArea.Width, t.SafeArea.Height)
	}
	if t.FloatingPointPosition {
		text.WriteString(", floating point positions")
	}
	text.WriteString("\n")
	for _, element := range t.Elements {
		indentation := strings.Repeat("  ", 1+element.Depth)
		text.WriteString(indentation)
		text.WriteString(strings.ReplaceAll(element.String(), "\n", "\n"+indentation))
		text.WriteString("\n")
	}
	return text.String()
}

// describeLayers answers the layers camera takes.
func describeLayers(camera canvas.Camera) string {
	var ranges []string
	for _, layerRange := range camera.Layers {
		if layerRange.From < layerRange.To {
			ranges = append(ranges, fmt.Sprintf("%d–%d", layerRange.From, layerRange.To-1))
		}
	}
	if len(ranges) == 0 {
		return "every layer not claimed"
	}
	return "layers " + strings.Join(ranges, ", ")
}

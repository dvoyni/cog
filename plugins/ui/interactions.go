package ui

import (
	"slices"

	"github.com/dvoyni/cog/libs/m"
	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/platform"
)

// interfaceState is ui's private state of what lasts from one update to the next: the
// jobs that apply input and lay out write it, and nothing else reads it.
type interfaceState[ID comparable] = engine.Interface[ID, platform.Window, Measurer, canvas.CommandList, canvas.Material]

// interactions is the Interactions ui installs, with the trees it reads.
type interactions[ID comparable] struct {
	// drawing is what is drawn, which ui's own draw task reads as any reader of
	// Interactions does.
	drawing drawingState[ID]
	// happened is what the last update's input did, and takenWindows the windows whose
	// pointer it left the interface with.
	happened     []Interaction[ID]
	takenWindows []platform.Window
	// mainWindow is the main window as the input was applied.
	mainWindow platform.Window
}

// All answers what the update's input did.
func (i *interactions[ID]) All() []Interaction[ID] { return i.happened }

// Has answers the latest interaction of kind on id by button, and whether there is one.
func (i *interactions[ID]) Has(id ID, kind InteractionKind, button PointerButton) (Interaction[ID], bool) {
	for _, interaction := range slices.Backward(i.happened) {
		if interaction.ID == id && interaction.Kind == kind && interaction.Button == button {
			return interaction, true
		}
	}
	return Interaction[ID]{}, false
}

// Clicked answers whether id was clicked by the left button.
func (i *interactions[ID]) Clicked(id ID) bool {
	_, clicked := i.Has(id, InteractionClick, ButtonLeft)
	return clicked
}

// IsPointerTaken answers whether the interface has window's pointer.
func (i *interactions[ID]) IsPointerTaken(window platform.Window) bool {
	if window == (platform.Window{}) {
		window = i.mainWindow
	}
	return slices.Contains(i.takenWindows, window)
}

// Rect answers the rectangle of the first element with id in the trees last laid
// out, and whether there is one.
func (i *interactions[ID]) Rect(id ID) (m.Rect, bool) {
	for index := range i.drawing.trees {
		if rect, ok := i.drawing.trees[index].elements.Rect(id); ok {
			return rect, true
		}
	}
	return m.Rect{}, false
}

// applyInput puts what input did to the trees drawn, which state knows the rest of, in
// place of what happened before. mainWindow is the main window now.
func (i *interactions[ID]) applyInput(state *interfaceState[ID], input engine.Input[platform.Window], mainWindow platform.Window) {
	i.happened = state.ApplyInput(i.drawing.placed, input, i.happened[:0])
	i.takenWindows = state.AppendTakenWindows(i.takenWindows[:0])
	i.mainWindow = mainWindow
}

// FindPointerPlace answers the window the first element with id is seen in, and the point
// of it, in the window's points, its middle lies at, and whether there is one that takes
// the pointer. It is for uitest, as FindTarget is, and no part of Interactions.
func (i *interactions[ID]) FindPointerPlace(id ID) (platform.Window, platform.Point, bool) {
	for index := range i.drawing.trees {
		rect, ok := i.drawing.trees[index].elements.Rect(id)
		if !ok {
			continue
		}
		for _, placed := range i.drawing.placed {
			unitsToPoints, isInvertible := placed.PointsToUnits.Inverse()
			if placed.Tree == i.drawing.trees[index].elements && placed.TakesPointer && isInvertible {
				return placed.Window, platform.Point(unitsToPoints.TransformPoint(rect.Center())), true
			}
		}
		break
	}
	return platform.Window{}, platform.Point{}, false
}

// FindTarget answers the pointer's target at point of window, as libs/ui's PlacedTrees
// does.
func (i *interactions[ID]) FindTarget(window platform.Window, point platform.Point) (engine.Target[ID], bool) {
	return i.drawing.placed.FindTarget(window, m.Vec2(point))
}

package ui

import (
	"slices"

	"github.com/dvoyni/cog/libs/m"
	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/platform"
)

// interfaceState is what lasts from one update to the next, as ui uses libs/ui's.
type interfaceState[ID comparable] = engine.Interface[ID, platform.Window, Measurer, canvas.CommandList, canvas.Material]

// interactions is the Interactions ui installs, with the trees it reads.
type interactions[ID comparable] struct {
	// drawing is what is drawn, which ui's own draw task reads as any reader of
	// Interactions does.
	drawing drawingState[ID]
	// state is what lasts between updates, which the job that applies input changes and
	// the one that lays out reads.
	state interfaceState[ID]
	// happened is what the last update's input did.
	happened []Interaction[ID]
	// mainWindow is the main window as the input was applied.
	mainWindow platform.Window
}

// All answers what the update's input did.
func (i *interactions[ID]) All() []Interaction[ID] { return i.happened }

// Has answers the latest interaction of kind on id, and none of its parts, by button, and whether
// there is one.
func (i *interactions[ID]) Has(id ID, kind InteractionKind, button PointerButton) (Interaction[ID], bool) {
	for _, interaction := range slices.Backward(i.happened) {
		isOnElement := interaction.ID == id && interaction.Part == PartNone
		if isOnElement && interaction.Kind == kind && interaction.Button == button {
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
	return i.state.IsPointerTaken(window)
}

// Focused answers the ID of the element that has window's focus, and whether one does.
func (i *interactions[ID]) Focused(window platform.Window) (ID, bool) {
	if window == (platform.Window{}) {
		window = i.mainWindow
	}
	return i.state.Focused(window)
}

// FocusInUse answers the ID of the element that has focus, where navigation was used last.
func (i *interactions[ID]) FocusInUse() (ID, bool) { return i.state.FocusInUse() }

// Editing answers the ID of the text field edited in window, and whether one is.
func (i *interactions[ID]) Editing(window platform.Window) (ID, bool) {
	if window == (platform.Window{}) {
		window = i.mainWindow
	}
	return i.state.Editing(window)
}

// Selection answers where in the text of the field with id what is selected reaches from and to,
// where the caret is, and whether the field is edited.
func (i *interactions[ID]) Selection(id ID) (from, to int, isEdited bool) {
	return i.state.Selection(id)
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

// ScrollPosition answers where the first scroll area with id in the trees last laid out is,
// and how far it can go, and whether there is one.
func (i *interactions[ID]) ScrollPosition(id ID) (position, furthest m.Vec2, isDeclared bool) {
	for index := range i.drawing.trees {
		if position, furthest, ok := i.drawing.trees[index].elements.ScrollPosition(id); ok {
			return position, furthest, true
		}
	}
	return m.Vec2{}, m.Vec2{}, false
}

// applyInput applies input to the trees drawn, text measured with measurer, and puts what it
// did in place of what happened before. mainWindow is the main window now.
func (i *interactions[ID]) applyInput(input engine.Input[platform.Window], measurer Measurer, mainWindow platform.Window) {
	i.happened = i.state.ApplyInput(i.drawing.placed, input, measurer, i.happened[:0])
	i.mainWindow = mainWindow
}

// FindPointerPlace answers the window the first element with id is seen in, and the point
// of it, in the window's points, its middle lies at, and whether there is one that takes
// the pointer. It is for uitest, as FindTarget is, and no part of Interactions.
func (i *interactions[ID]) FindPointerPlace(id ID) (platform.Window, platform.Point, bool) {
	for index := range i.drawing.trees {
		tree := &i.drawing.trees[index]
		if rect, ok := tree.elements.Rect(id); ok {
			view := &i.drawing.cameras[tree.cameraIndex].view
			unitsToPoints, _ := view.pointsToUnits.Inverse()
			return view.window, platform.Point(unitsToPoints.TransformPoint(rect.Center())), view.takesPointer()
		}
	}
	return platform.Window{}, platform.Point{}, false
}

// FindTarget answers the pointer's target at point of window, as libs/ui's PlacedTrees
// does.
func (i *interactions[ID]) FindTarget(window platform.Window, point platform.Point) (engine.Target[ID], bool) {
	return i.drawing.placed.FindTarget(window, m.Vec2(point))
}

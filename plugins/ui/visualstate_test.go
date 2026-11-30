package ui_test

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/ui"
)

// stateFlagSelected is a state of the game the tests stand for.
const stateFlagSelected = ui.VisualStateFlagUserDefinedBase

// declareStatePanel declares a red panel that is green while hovered or pressed and
// blue while selected.
func declareStatePanel(tree tree) element {
	return declarePanel(tree, red, 10, 10).
		StateParams(ui.VisualStateFlagHovered|ui.VisualStateFlagPressed, ui.ColorParams{Color: green}).
		StateParams(stateFlagSelected, ui.ColorParams{Color: blue})
}

func TestAPanelIsDrawnWithTheParamsOfTheHighestStateItIsIn(t *testing.T) {
	h := newHarness(t)
	h.Declare(func(tree tree) {
		tree.Add(0, tree.Horizontal(
			declareStatePanel(tree),
			declareStatePanel(tree).State(ui.VisualStateFlagDisabled, 0),
			declareStatePanel(tree).State(ui.VisualStateFlagPressed, 0),
			declareStatePanel(tree).State(ui.VisualStateFlagHovered|stateFlagSelected, 0),
		))
	})

	h.Step()

	if colors, want := colorsOf(lastFrame(t, h).Cameras[1]), []m.Color{red, red, green, blue}; !slices.Equal(colors, want) {
		t.Errorf("drew %v, want %v", colors, want)
	}
}

// stateBarsVisual is a game's own visual that shows each state it is told as a bar.
type stateBarsVisual struct{}

func (stateBarsVisual) DefaultSize(ui.Measurer, barParams) m.Vec2 { return m.Vec2{X: 40, Y: 10} }

func (stateBarsVisual) Draw(list canvas.CommandList, element ui.DrawnElement, params barParams) {
	if element.VisualStates&stateFlagSelected != 0 {
		list.DrawShape(canvas.Shape{Rect: element.Box, Tint: params.left, Material: element.Material})
	}
	if element.VisualStates&ui.VisualStateFlagHovered != 0 {
		list.DrawShape(canvas.Shape{Rect: element.Box, Tint: params.right, Material: element.Material})
	}
}

func TestAGamesOwnVisualIsToldItsStatesAndTakesStateParams(t *testing.T) {
	h := newHarness(t)
	h.Declare(func(tree tree) {
		tree.Add(0, tree.Horizontal(
			tree.Visual(stateBarsVisual{}, barParams{left: red, right: green}).State(stateFlagSelected|ui.VisualStateFlagHovered, 0),
			tree.Visual(stateBarsVisual{}, barParams{left: red, right: green}).State(ui.VisualStateFlagHovered, 0).
				StateParams(ui.VisualStateFlagHovered, barParams{right: blue}),
			tree.Visual(stateBarsVisual{}, barParams{left: red, right: green}).State(ui.VisualStateFlagDisabled, 0),
		))
	})

	h.Step()

	if colors, want := colorsOf(lastFrame(t, h).Cameras[1]), []m.Color{red, green, blue}; !slices.Equal(colors, want) {
		t.Errorf("drew %v, want %v", colors, want)
	}
}

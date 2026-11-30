package plugin

import (
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/ui"
)

// stateFlagSelected is a state of the demo's own.
const stateFlagSelected = ui.VisualStateFlagUserDefinedBase

// The states screen's colours, one for each state.
var (
	idleColor     = m.NewColorSrgb8(104, 114, 132, 255)
	disabledColor = m.NewColorSrgb8(64, 68, 76, 255)
	focusedColor  = m.NewColorSrgb8(150, 108, 212, 255)
	hoveredColor  = m.NewColorSrgb8(72, 186, 196, 255)
	editingColor  = m.NewColorSrgb8(236, 240, 244, 255)
	selectedColor = m.NewColorSrgb8(232, 130, 52, 255)
)

// coloredStates are the states the screen's cards have a colour for, the lowest first.
var coloredStates = []struct {
	state ui.VisualStateFlags
	color m.Color
}{
	{ui.VisualStateFlagDisabled, disabledColor},
	{ui.VisualStateFlagActive, greenColor},
	{ui.VisualStateFlagFocused, focusedColor},
	{ui.VisualStateFlagHovered, hoveredColor},
	{ui.VisualStateFlagPressed, blueColor},
	{ui.VisualStateFlagEditing, editingColor},
	{stateFlagSelected, selectedColor},
}

// frameParams are frameVisual's.
type frameParams struct {
	color     m.Color
	thickness float32
}

// A bar frameVisual draws is barWidth by barHeight, the places of two that follow each
// other are barPitch apart, and all of them barMargin from the frame's edges.
const (
	barWidth  = 5
	barHeight = 24
	barPitch  = 9
	barMargin = 12
)

// frameVisual is the demo's own visual: a frame around the content box, with a bar in
// it for each state it is told the element is in.
type frameVisual struct{}

var _ ui.Visual[frameParams] = frameVisual{}

// DefaultSize is the room the bars take.
func (frameVisual) DefaultSize(ui.Measurer, frameParams) m.Vec2 {
	return m.Vec2{X: 2*barMargin + barPitch*float32(len(coloredStates)), Y: 2*barMargin + barHeight}
}

// Draw draws the frame, and the bars from left to right, the lowest state first, each in
// its place whatever the others.
func (frameVisual) Draw(list canvas.CommandList, element ui.DrawnElement, params frameParams) {
	box := element.ContentBox
	list.DrawShape(canvas.Shape{Kind: canvas.Stroke, Rect: box, Width: params.thickness, Tint: params.color, Material: element.Material})
	for index, colored := range coloredStates {
		if element.VisualStates&colored.state == 0 {
			continue
		}
		bar := m.Rect{X: box.X + barMargin + barPitch*float32(index), Y: box.Y + barMargin, Width: barWidth, Height: barHeight}
		list.DrawShape(canvas.Shape{Kind: canvas.Fill, Rect: bar, Tint: params.color, Material: element.Material})
	}
}

// declareStates declares a row of cards each in one state but the first, a row of cards
// each in the states of the one before it and the next state too, and a row of cards in
// two states they inherit from it, changed by some of them.
func declareStates(tree ui.Tree[ElementID], _ *demoMaterials, _ *buttonsState) {
	single := declareStatesRow(tree).Children(declareCard(tree))
	rising := declareStatesRow(tree).Children(declareCard(tree))
	var states ui.VisualStateFlags
	for _, colored := range coloredStates {
		single.Children(declareCard(tree).State(colored.state, 0))
		states |= colored.state
		rising.Children(declareCard(tree).State(states, 0))
	}
	const inherited = ui.VisualStateFlagHovered | ui.VisualStateFlagActive
	inheriting := declareStatesRow(tree).State(inherited, 0).Children(
		declareCard(tree),
		declareCard(tree).State(0, ui.VisualStateFlagHovered),
		declareCard(tree).State(stateFlagSelected, inherited),
		ui.WithFloating(declareCard(tree), declareCard(tree).TopRel(1).LeftRel(0.5).Layer(1)),
	)
	tree.Add(0, tree.Vertical(single, rising, inheriting).Fill().Padding(12).GapY(12).
		ChildrenAlignmentX(ui.AlignStretch).Visual(ui.Color(ui.ColorParams{Color: backgroundColor})))
}

// declareStatesRow declares a row of cards.
func declareStatesRow(tree ui.Tree[ElementID]) ui.Element[ElementID] {
	return tree.Horizontal().Padding(12).GapX(8).Visual(ui.Color(ui.ColorParams{Color: frameColor}))
}

// declareCard declares a card coloured by its state, with a frame in it that is thicker
// while the card is pressed, being edited or selected.
func declareCard(tree ui.Tree[ElementID]) ui.Element[ElementID] {
	frame := tree.Visual(frameVisual{}, frameParams{color: backgroundColor, thickness: 1}).
		StateParams(ui.VisualStateFlagPressed|ui.VisualStateFlagEditing|stateFlagSelected, frameParams{color: backgroundColor, thickness: 4})
	card := tree.Vertical(frame).Padding(8).Visual(ui.Color(ui.ColorParams{Color: idleColor}))
	for _, colored := range coloredStates {
		card.StateParams(colored.state, ui.ColorParams{Color: colored.color})
	}
	return card
}

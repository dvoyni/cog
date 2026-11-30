package plugin

import (
	"time"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/ui"
)

// The IDs of the tooltips screen's elements.
const (
	pickToolID ElementID = iota + 1
	shovelToolID
	lampToolID
	ropeToolID
	anvilToolID
	tooltipsSceneID
)

// tool is one of the tooltips screen's tools.
type tool struct {
	name        string
	description string
}

// tools are the tooltips screen's tools.
var tools = map[ElementID]tool{
	pickToolID:   {name: "pick", description: "A pick, for breaking stone. Centred under it, this would start left of the window."},
	shovelToolID: {name: "shovel", description: "A shovel."},
	lampToolID:   {name: "lamp", description: "A lamp, which shows what lies around it for as long as there is oil in it."},
	ropeToolID:   {name: "rope", description: "A rope."},
	anvilToolID:  {name: "anvil", description: "An anvil, which is disabled and so never shows this."},
}

// tooltipDwell is how long the pointer rests on something until its tooltip shows.
const tooltipDwell = 600 * time.Millisecond

// tooltipColor is a tooltip's.
var tooltipColor = m.NewColorSrgb8(96, 64, 128, 255)

// sceneSprite is something in the tooltips screen's scene that is no element.
type sceneSprite struct {
	// rect is where it lies in the scene.
	rect        m.Rect
	color       m.Color
	description string
}

// sceneSprites are the sprites in the scene, the first two touching.
var sceneSprites = []sceneSprite{
	{rect: m.Rect{X: 60, Y: 60, Width: 80, Height: 80}, color: redColor, description: "A red house."},
	{rect: m.Rect{X: 140, Y: 60, Width: 80, Height: 80}, color: yellowColor, description: "A yellow house, next door."},
	{rect: m.Rect{X: 400, Y: 160, Width: 120, Height: 60}, color: greenColor, description: "A green, with nobody on it."},
}

// tooltipsState is what the pointer rests on on the tooltips screen.
type tooltipsState struct {
	tracker ui.HoverTracker[ElementID]
}

// makeTooltipsState answers the state of the screen before the pointer rests on anything.
func makeTooltipsState() tooltipsState {
	return tooltipsState{tracker: ui.HoverTracker[ElementID]{Dwell: tooltipDwell}}
}

// react notes what the pointer rests on, timePassed after it did last. The sprites are no
// elements, so it finds the one under the pointer by itself.
func (s *tooltipsState) react(interactions ui.Interactions[ElementID], timePassed time.Duration) {
	description := ""
	hover, _ := interactions.Has(tooltipsSceneID, ui.InteractionHover, ui.ButtonNone)
	for _, sprite := range sceneSprites {
		if sprite.rect.Contains(hover.Position.Sub(hover.Rect.Min())) {
			description = sprite.description
		}
	}
	s.tracker.SetFallbackTooltip(description, hover.Position)
	s.tracker.Update(interactions, timePassed)
}

// declareTooltips declares a screen of a row of tools, three that touch, one apart and a
// disabled one that touches it, and under it a scene with sprites in it. What the pointer
// rests on shows its tooltip.
func declareTooltips(tree ui.Tree[ElementID], demo *demoState) {
	tracker := &demo.tooltips.tracker
	row := tree.Horizontal(
		declareTool(tree, tracker, pickToolID),
		declareTool(tree, tracker, shovelToolID),
		declareTool(tree, tracker, lampToolID),
		tree.NewElement().Width(60),
		declareTool(tree, tracker, ropeToolID),
		declareTool(tree, tracker, anvilToolID).State(ui.VisualStateFlagDisabled, 0),
	)
	scene := tree.Overlay().ID(tooltipsSceneID).StretchY(1).Visual(ui.Color(ui.ColorParams{Color: frameColor}))
	for _, sprite := range sceneSprites {
		scene.Children(declarePanel(tree, sprite.color).IgnoreHitTest().
			Left(sprite.rect.X).Top(sprite.rect.Y).Width(sprite.rect.Width).Height(sprite.rect.Height))
	}
	tree.Add(0, tree.Vertical(row, scene).Fill().Padding(12).GapY(12).ChildrenAlignmentX(ui.AlignStretch).
		Visual(ui.Color(ui.ColorParams{Color: backgroundColor})))
	if text, position := tracker.FallbackTooltip(); text != "" {
		tree.Add(0, declareTooltip(tree, text).Left(position.X+16).Top(position.Y+16))
	}
}

// declareTool declares the tool with id, its tooltip under it while the pointer rests on it.
func declareTool(tree ui.Tree[ElementID], tracker *ui.HoverTracker[ElementID], id ElementID) ui.Element[ElementID] {
	button := tree.Button(id, tree.Label(ui.TextParams{Text: tools[id].name})).Width(100).Padding(12).
		Visual(ui.Color(ui.ColorParams{Color: blueColor})).
		StateParams(ui.VisualStateFlagHovered, ui.ColorParams{Color: hoveredColor}).
		StateParams(ui.VisualStateFlagDisabled, ui.ColorParams{Color: disabledColor})
	if tracker.Hovered(id) {
		ui.WithFloating(button, declareTooltip(tree, tools[id].description).TopRel(1).AlignX(ui.AlignCenter))
	}
	return button
}

// declareTooltip declares a tooltip that says text, as wide as that up to 260.
func declareTooltip(tree ui.Tree[ElementID], text string) ui.Element[ElementID] {
	return tree.Vertical(tree.Label(ui.TextParams{Text: text, WordWrapping: true})).MaxWidth(260).Padding(8).
		IgnoreHitTest().StayOnScreen().Layer(1).Visual(ui.Color(ui.ColorParams{Color: tooltipColor}))
}

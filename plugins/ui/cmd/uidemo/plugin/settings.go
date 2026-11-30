package plugin

import (
	"fmt"
	"time"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
)

// The IDs of the settings screen's elements. The settings come first, in their order.
const (
	firstSettingID ElementID = 1
	settingsListID ElementID = 100
	creditsID      ElementID = 101
)

// settingCount is how many settings the screen has, and settingEnd the value of one at its end.
const (
	settingCount = 8
	settingEnd   = 10
)

// settings are the screen's settings, from firstSettingID up.
var settings = [settingCount]struct{ name, description string }{
	{"music", "How loud the music is."},
	{"effects", "How loud everything but music and voices is."},
	{"voices", "How loud those who speak are."},
	{"brightness", "How bright the picture is. Leave it at 5 if you are not sure."},
	{"contrast", "How far apart dark and bright are."},
	{"speed", "How fast the pointer moves."},
	{"dead zone", "How far a stick is pushed until it counts."},
	{"rumble", "How hard a gamepad shakes, which is disabled and so is passed over."},
}

// disabledSettingIndex is where the setting that is disabled lies among them.
const disabledSettingIndex = settingCount - 1

// creditsText is a text taller than the box it is in.
const creditsText = "Nothing in this box can have focus, so while the box does, up and down scroll it. " +
	"At its end they move focus on.\n\nThe right stick and the triggers scroll it too, and the list of settings " +
	"while focus is in that.\n\nThis line is there to be scrolled to.\n\nSo is this one.\n\nThe end."

// settingsState is what the player did on the settings screen.
type settingsState struct {
	log      interactionLog
	tracker  ui.HoverTracker[ElementID]
	hasFocus bool
	// values are the settings', in their order.
	values [settingCount]int
}

// makeSettingsState answers the state of the screen before the player does anything.
func makeSettingsState() settingsState {
	return settingsState{
		tracker: ui.HoverTracker[ElementID]{Dwell: tooltipDwell},
		values:  [settingCount]int{8, 8, 10, 5, 5, 3, 2, 0},
	}
}

// react notes what the player did, timePassed after it did last, and adjusts the settings by it.
func (s *settingsState) react(interactions ui.Interactions[ElementID], timePassed time.Duration) {
	s.log.note(interactions, false)
	s.tracker.Update(interactions, timePassed)
	_, s.hasFocus = interactions.Focused(platform.Window{})
	for _, interaction := range interactions.All() {
		if interaction.Kind != ui.InteractionAdjust {
			continue
		}
		step := 1
		if interaction.Direction == ui.NavigationLeft {
			step = -1
		}
		value := &s.values[interaction.ID-firstSettingID]
		*value = min(max(*value+step, 0), settingEnd)
	}
}

// declareSettings declares a screen of a list of settings, more than it shows, that the player
// adjusts by left and right, and a text that up and down scroll. Focus is on the first from the
// start. What focus or the pointer rests on shows its tooltip, and at the right is what the game
// was told last.
func declareSettings(tree ui.Tree[ElementID], demo *demoState) {
	state := &demo.settings
	if !state.hasFocus {
		tree.Focus(firstSettingID)
	}
	list := tree.Vertical().ID(settingsListID).ScrollY().Width(260).Height(280).Padding(8).GapY(8).
		ChildrenAlignmentX(ui.AlignStretch).Visual(ui.Color(ui.ColorParams{Color: frameColor}))
	for index := range settings {
		list.Children(declareSetting(tree, state, index))
	}
	credits := tree.Label(ui.TextParams{Text: creditsText, WordWrapping: true})
	tree.Add(0, tree.Horizontal(
		tree.Vertical(
			list,
			tree.Vertical(credits).ID(creditsID).Focusable().ScrollY().Width(260).Height(120).Padding(8).
				ChildrenAlignmentX(ui.AlignStretch).Visual(ui.Color(ui.ColorParams{Color: frameColor})).
				StateParams(ui.VisualStateFlagFocused, ui.ColorParams{Color: focusedColor}),
		).GapY(24),
		tree.Spacer(),
		state.log.declare(tree, settingNames),
	).Fill().Padding(24).Visual(ui.Color(ui.ColorParams{Color: backgroundColor})))
}

// settingNames are the names of the settings screen's elements.
var settingNames = makeSettingNames()

// makeSettingNames answers settingNames.
func makeSettingNames() map[ElementID]string {
	names := map[ElementID]string{settingsListID: "list", creditsID: "credits"}
	for index := range settings {
		names[firstSettingID+ElementID(index)] = settings[index].name
	}
	return names
}

// declareSetting declares the setting at index: its name and value over a bar as full as it is,
// with its tooltip beside it while focus or the pointer rests on it.
func declareSetting(tree ui.Tree[ElementID], state *settingsState, index int) ui.Element[ElementID] {
	id := firstSettingID + ElementID(index)
	value := state.values[index]
	bar := tree.Overlay(declarePanel(tree, yellowColor).WidthRel(float32(value) / settingEnd).HeightRel(1)).
		Height(8).Visual(ui.Color(ui.ColorParams{Color: backgroundColor}))
	declared := tree.Vertical(
		tree.Label(ui.TextParams{Text: fmt.Sprintf("%s: %d", settings[index].name, value)}), bar,
	).ID(id).Focusable().AdjustableX().Padding(8).GapY(4).ChildrenAlignmentX(ui.AlignStretch).
		Visual(ui.Color(ui.ColorParams{Color: blueColor})).
		StateParams(ui.VisualStateFlagDisabled, ui.ColorParams{Color: disabledColor}).
		StateParams(ui.VisualStateFlagFocused, ui.ColorParams{Color: focusedColor})
	if index == disabledSettingIndex {
		declared.State(ui.VisualStateFlagDisabled, 0)
	}
	if state.tracker.Hovered(id) {
		ui.WithFloating(declared, declareTooltip(tree, settings[index].description).LeftRel(1).AlignY(ui.AlignCenter))
	}
	return declared
}

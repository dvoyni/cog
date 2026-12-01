package plugin

import (
	"time"

	"github.com/dvoyni/cog/plugins/ui"
)

// ElementID is the demo's type of element IDs.
type ElementID int

// screen is one screen of the demo. The one shown is a private resource.
type screen struct {
	name    string
	declare func(tree ui.Tree[ElementID], state *demoState)
	// react notes what the player did on the screen, nil where that is nothing to it.
	react func(state *demoState, interactions ui.Interactions[ElementID])
}

// demoState is what the screens are declared with, a private resource.
type demoState struct {
	materials demoMaterials
	buttons   buttonsState
	drags     dragsState
	hovers    hoversState
	tooltips  tooltipsState
	scrolling scrollingState
	coasting  coastingState
	// inspectedText is the inspection screen's tree, as its last inspection wrote it.
	inspectedText string
	focus         focusState
	dialogs       dialogsState
	textFields    textFieldsState
	passwords     passwordsState
	multiline     multilineState
	settings      settingsState
	scrollbars    scrollbarsState
	// timePassed is the time from the update before to this one.
	timePassed time.Duration
}

// screens are the demo's screens, one for each feature. The first is shown where none
// is named.
var screens = []screen{
	{name: "panels", declare: declarePanels},
	{name: "images", declare: declareImages},
	{name: "states", declare: declareStates},
	{name: "labels", declare: declareLabels},
	{name: "buttons", declare: declareButtons, react: func(state *demoState, interactions ui.Interactions[ElementID]) {
		state.buttons.react(interactions)
	}},
	{name: "drags", declare: declareDrags, react: func(state *demoState, interactions ui.Interactions[ElementID]) {
		state.drags.react(interactions)
	}},
	{name: "hovers", declare: declareHovers, react: func(state *demoState, interactions ui.Interactions[ElementID]) {
		state.hovers.react(interactions)
	}},
	{name: "tooltips", declare: declareTooltips, react: func(state *demoState, interactions ui.Interactions[ElementID]) {
		state.tooltips.react(interactions, state.timePassed)
	}},
	{name: "scrolling", declare: declareScrolling, react: func(state *demoState, interactions ui.Interactions[ElementID]) {
		state.scrolling.react(interactions)
	}},
	{name: "coasting", declare: declareCoasting, react: func(state *demoState, interactions ui.Interactions[ElementID]) {
		state.coasting.react(interactions)
	}},
	{name: "scrollbars", declare: declareScrollbars, react: func(state *demoState, interactions ui.Interactions[ElementID]) {
		state.scrollbars.react(interactions)
	}},
	{name: inspectionScreenName, declare: declareInspected},
	{name: "focus", declare: declareFocus, react: func(state *demoState, interactions ui.Interactions[ElementID]) {
		state.focus.react(interactions)
	}},
	{name: "dialogs", declare: declareDialogs, react: func(state *demoState, interactions ui.Interactions[ElementID]) {
		state.dialogs.react(interactions)
	}},
	{name: "textfields", declare: declareTextFields, react: func(state *demoState, interactions ui.Interactions[ElementID]) {
		state.textFields.react(interactions)
	}},
	{name: "passwords", declare: declarePasswords, react: func(state *demoState, interactions ui.Interactions[ElementID]) {
		state.passwords.react(interactions)
	}},
	{name: "multiline", declare: declareMultiline, react: func(state *demoState, interactions ui.Interactions[ElementID]) {
		state.multiline.react(interactions)
	}},
	{name: "settings", declare: declareSettings, react: func(state *demoState, interactions ui.Interactions[ElementID]) {
		state.settings.react(interactions, state.timePassed)
	}},
}

// findScreen answers the screen called name, the first for an empty name, and whether
// there is one.
func findScreen(name string) (screen, bool) {
	for _, screen := range screens {
		if name == "" || screen.name == name {
			return screen, true
		}
	}
	return screen{}, false
}

// listScreenNames answers the names of the screens.
func listScreenNames() []string {
	var names []string
	for _, screen := range screens {
		names = append(names, screen.name)
	}
	return names
}

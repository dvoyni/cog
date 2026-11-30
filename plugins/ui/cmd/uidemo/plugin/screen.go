package plugin

import "github.com/dvoyni/cog/plugins/ui"

// ElementID is the demo's type of element IDs.
type ElementID int

// screen is one screen of the demo. The one shown is a private resource.
type screen struct {
	name    string
	declare func(tree ui.Tree[ElementID], state *demoState)
}

// demoState is what the screens are declared with, a private resource.
type demoState struct {
	materials demoMaterials
	buttons   buttonsState
	scrolling scrollingState
	// inspectedText is the inspection screen's tree, as its last inspection wrote it.
	inspectedText string
}

// screens are the demo's screens, one for each feature. The first is shown where none
// is named.
var screens = []screen{
	{"panels", declarePanels},
	{"images", declareImages},
	{"states", declareStates},
	{"labels", declareLabels},
	{"buttons", declareButtons},
	{"scrolling", declareScrolling},
	{inspectionScreenName, declareInspected},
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

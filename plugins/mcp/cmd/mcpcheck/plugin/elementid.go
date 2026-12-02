package plugin

// ElementID is the type of the check's ui element IDs, which ui is made with:
// ui.NewPlugin[plugin.ElementID]().
type ElementID int

// SoundButtonID is the ID of the button that plays the sound and stops it.
const SoundButtonID ElementID = 1

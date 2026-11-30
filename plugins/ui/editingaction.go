package ui

import (
	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/input"
)

// findEditingAction answers what key does in a text field, beside what it types.
func findEditingAction(key input.Key) engine.EditingAction {
	switch key {
	case input.KeyBackspace:
		return engine.EditingActionDeleteBackward
	case input.KeyDelete:
		return engine.EditingActionDeleteForward
	case input.KeyEnter, input.KeyNumpadEnter:
		return engine.EditingActionEnter
	}
	return engine.EditingActionNone
}

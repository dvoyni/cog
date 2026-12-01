package ui

import (
	"fmt"

	"github.com/dvoyni/cog/libs/m"
)

// setterCallList is the calls that set what an element was declared as, as text.
type setterCallList struct {
	texts []string
}

// add adds the call of name with arguments.
func (calls *setterCallList) add(name, arguments string) {
	calls.texts = append(calls.texts, name+"("+arguments+")")
}

// addLength adds the call of name with an exact length, and that of its Rel form with a
// share, where each was set.
func (calls *setterCallList) addLength(name string, length InspectedLength) {
	calls.addValue(name, length.Exact)
	calls.addValue(name+"Rel", length.Share)
}

// addValue adds the call of name with a value, where it was set.
func (calls *setterCallList) addValue[V any](name string, set m.Maybe[V]) {
	if value, ok := set.Get(); ok {
		calls.add(name, fmt.Sprintf("%+v", value))
	}
}

// addID adds the call of name with an ID of the game's, where it was set.
func (calls *setterCallList) addID[I comparable](name string, set m.Maybe[I]) {
	if id, ok := set.Get(); ok {
		calls.add(name, describeID(id))
	}
}

// addDescribed adds the call of name with a constant by its name, where it was set.
func (calls *setterCallList) addDescribed[V interface{ describe() string }](name string, set m.Maybe[V]) {
	if value, ok := set.Get(); ok {
		calls.add(name, value.describe())
	}
}

// addVisual adds the call of name with a visual and its params by the names of their types, where
// it was made.
func (calls *setterCallList) addVisual(name, visualType, paramsType string) {
	if visualType != "" {
		calls.add(name, visualType+", "+paramsType)
	}
}

// addFlag adds the call of name, which takes nothing, where it was made.
func (calls *setterCallList) addFlag(name string, isSet bool) {
	if isSet {
		calls.add(name, "")
	}
}

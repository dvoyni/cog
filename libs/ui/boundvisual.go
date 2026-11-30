package ui

import (
	"reflect"
	"slices"

	"github.com/dvoyni/cog/libs/m"
)

// elementVisual is an element's visual with its params bound, which is how an
// element keeps one whatever the type of its params.
type elementVisual[M, D, T any] interface {
	defaultSize(measurer M) m.Vec2
	// minimumSize is zero for a visual that has no minimum.
	minimumSize(measurer M) m.Vec2
	// heightForWidth is false for a visual whose height needs no width.
	heightForWidth(measurer M, width float32) (float32, bool)
	// baseline is false for a visual that has none.
	baseline(measurer M, width, height float32) (float32, bool)
	// draw draws with the params of the states element is in.
	draw(drawing D, element DrawnElement[M, T])
	// findTypeNames answers the names of the types of the visual and of its params.
	findTypeNames() (visualType, paramsType string)
	// findParamsStates answers the states params were given for, in the order they were
	// given.
	findParamsStates() []VisualStateFlags
}

// stateParamsTaker is an elementVisual of params of type P, whatever it is of beside.
type stateParamsTaker[P any] interface {
	addStateParams(states VisualStateFlags, given *stateParams[P], params P)
}

// boundVisual is a Visual and the params of one element.
type boundVisual[M, D, T, P any] struct {
	visual Visual[M, D, T, P]
	params P
	// lastStateParams are those last given for states, which lead to the ones given
	// before, and nil where none were.
	lastStateParams *stateParams[P]
}

func (bound *boundVisual[M, D, T, P]) defaultSize(measurer M) m.Vec2 {
	return bound.visual.DefaultSize(measurer, bound.params)
}

func (bound *boundVisual[M, D, T, P]) minimumSize(measurer M) m.Vec2 {
	if visual, ok := bound.visual.(MinimumSizeVisual[M, P]); ok {
		return visual.MinimumSize(measurer, bound.params)
	}
	return m.Vec2{}
}

func (bound *boundVisual[M, D, T, P]) heightForWidth(measurer M, width float32) (float32, bool) {
	if visual, ok := bound.visual.(HeightForWidthVisual[M, P]); ok {
		return visual.HeightForWidth(measurer, bound.params, width), true
	}
	return 0, false
}

func (bound *boundVisual[M, D, T, P]) baseline(measurer M, width, height float32) (float32, bool) {
	if visual, ok := bound.visual.(BaselineVisual[M, P]); ok {
		return visual.Baseline(measurer, bound.params, width, height)
	}
	return 0, false
}

func (bound *boundVisual[M, D, T, P]) draw(drawing D, element DrawnElement[M, T]) {
	bound.visual.Draw(drawing, element, *bound.findParams(element.VisualStates))
}

func (bound *boundVisual[M, D, T, P]) findTypeNames() (visualType, paramsType string) {
	return reflect.TypeOf(bound.visual).String(), reflect.TypeFor[P]().String()
}

func (bound *boundVisual[M, D, T, P]) findParamsStates() []VisualStateFlags {
	var paramsStates []VisualStateFlags
	for given := bound.lastStateParams; given != nil; given = given.earlier {
		paramsStates = append(paramsStates, given.states)
	}
	slices.Reverse(paramsStates)
	return paramsStates
}

// addStateParams has the visual draw with params, kept in given, in states. No states panic.
func (bound *boundVisual[M, D, T, P]) addStateParams(states VisualStateFlags, given *stateParams[P], params P) {
	if states == 0 {
		panic("ui: params for a visual state were given with no state")
	}
	given.states = states
	given.params = params
	given.earlier = bound.lastStateParams
	bound.lastStateParams = given
}

// findParams answers the params the visual draws with in states: those given last for
// the highest of them that any were given for, and else the element's own.
func (bound *boundVisual[M, D, T, P]) findParams(states VisualStateFlags) *P {
	found := &bound.params
	highest := 0
	// None before what was given for the highest state there is can win over it.
	for candidate := bound.lastStateParams; candidate != nil && highest < states.findHighest(); candidate = candidate.earlier {
		if state := (candidate.states & states).findHighest(); state > highest {
			highest = state
			found = &candidate.params
		}
	}
	return found
}

// stateParams are the params an element's visual draws with in some states.
type stateParams[P any] struct {
	states VisualStateFlags
	params P
	// earlier are those given before, nil for the first.
	earlier *stateParams[P]
}

package ui_test

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// The states of the game the tests stand for.
const (
	stateFlagSelected ui.VisualStateFlags = ui.VisualStateFlagUserDefinedBase << iota
	stateFlagPoisoned
)

// allStates are every state there is.
const allStates = ^ui.VisualStateFlags(0)

// expectStates fails t unless the visuals drawn were told the states want, in their
// order.
func expectStates(t *testing.T, notes []drawingNote, want ...ui.VisualStateFlags) {
	t.Helper()
	var toldStates []ui.VisualStateFlags
	for _, note := range notes {
		toldStates = append(toldStates, note.element.VisualStates)
	}
	if !slices.Equal(toldStates, want) {
		t.Errorf("the visuals were told states %b, want %b", toldStates, want)
	}
}

// v1's TestVisualStateTransformsPropagateThroughSubtree.
func TestStateChangesThoseTheParentIsInForEverythingInside(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareNamed(tree, "parent").State(ui.VisualStateFlagActive|ui.VisualStateFlagHovered, 0).Children(
		declareNamed(tree, "as its parent"),
		declareNamed(tree, "changed").State(stateFlagSelected, ui.VisualStateFlagActive).Children(
			// With no visual of its own, an element hands its states on.
			tree.Vertical(declareNamed(tree, "deep inside")),
		),
		declareNamed(tree, "in none").State(0, allStates),
	))

	expectStates(t, layOutAndDraw(tree),
		ui.VisualStateFlagActive|ui.VisualStateFlagHovered,
		ui.VisualStateFlagActive|ui.VisualStateFlagHovered,
		ui.VisualStateFlagHovered|stateFlagSelected,
		ui.VisualStateFlagHovered|stateFlagSelected,
		0,
	)
}

// v1's TestVisualStateAdditionWinsOverRemoval.
func TestAStateAddedAndRemovedIsAdded(t *testing.T) {
	tree := newTree()
	tree.Add(0,
		declareNamed(tree, "in one call").State(ui.VisualStateFlagActive, ui.VisualStateFlagActive),
		declareNamed(tree, "in two").State(ui.VisualStateFlagActive, 0).State(0, ui.VisualStateFlagActive),
	)

	expectStates(t, layOutAndDraw(tree), ui.VisualStateFlagActive, ui.VisualStateFlagActive)
}

func TestStateCalledAgainAddsAndRemovesMore(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareNamed(tree, "parent").
		State(ui.VisualStateFlagActive|ui.VisualStateFlagHovered|ui.VisualStateFlagPressed, 0).
		Children(declareNamed(tree, "child").
			State(stateFlagSelected, ui.VisualStateFlagActive).
			State(stateFlagPoisoned, ui.VisualStateFlagHovered)))

	notes := layOutAndDraw(tree)

	expectStates(t, notes[1:], ui.VisualStateFlagPressed|stateFlagSelected|stateFlagPoisoned)
}

func TestARootOfAnotherAddInheritsNothing(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareNamed(tree, "first").State(allStates, 0), declareNamed(tree, "second"))
	tree.Add(0, declareNamed(tree, "third"))

	expectStates(t, layOutAndDraw(tree), allStates, 0, 0)
}

func TestLayingOutAgainFindsTheStatesAnew(t *testing.T) {
	tree := newTree()
	child := declareNamed(tree, "child")
	parent := declareNamed(tree, "parent").State(ui.VisualStateFlagActive, 0).Children(child)
	tree.Add(0, parent)
	expectStates(t, layOutAndDraw(tree), ui.VisualStateFlagActive, ui.VisualStateFlagActive)

	parent.State(ui.VisualStateFlagPressed, 0)
	child.State(0, ui.VisualStateFlagActive)

	expectStates(t, layOutAndDraw(tree), ui.VisualStateFlagActive|ui.VisualStateFlagPressed, ui.VisualStateFlagPressed)
}

// v1's TestWithFloatingDoesNotInheritTheAnchorsState, with the game's own states,
// which v1's floating element did take.
func TestAFloatingElementTakesNoneOfItsAnchorsStates(t *testing.T) {
	tree := newTree()
	const anchorStates = ui.VisualStateFlagDisabled | ui.VisualStateFlagHovered | stateFlagSelected
	tree.Add(0, ui.WithFloating(
		declareNamed(tree, "anchor").State(anchorStates, 0),
		declareNamed(tree, "floating").State(ui.VisualStateFlagActive, 0).Children(declareNamed(tree, "inside")),
	))

	expectStates(t, layOutAndDraw(tree), anchorStates, ui.VisualStateFlagActive, ui.VisualStateFlagActive)
}

func TestAChildOutOfLayoutAndClipsIsNotFloatingAndTakesItsParentsStates(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareNamed(tree, "parent").State(ui.VisualStateFlagHovered, 0).
		Children(declareNamed(tree, "child").IgnoreLayout().IgnoreClip()))

	expectStates(t, layOutAndDraw(tree), ui.VisualStateFlagHovered, ui.VisualStateFlagHovered)
}

// declareWithStateParams declares an element that shows a picture called "own", and
// one called for each state while it is in it, given from the highest down.
func declareWithStateParams(tree *tree) element {
	return declareNamed(tree, "own").
		StateParams(stateFlagPoisoned, pictureParams{name: "poisoned"}).
		StateParams(stateFlagSelected, pictureParams{name: "selected"}).
		StateParams(ui.VisualStateFlagEditing, pictureParams{name: "editing"}).
		StateParams(ui.VisualStateFlagPressed, pictureParams{name: "pressed"}).
		StateParams(ui.VisualStateFlagHovered, pictureParams{name: "hovered"}).
		StateParams(ui.VisualStateFlagFocused, pictureParams{name: "focused"}).
		StateParams(ui.VisualStateFlagActive, pictureParams{name: "active"}).
		StateParams(ui.VisualStateFlagDisabled, pictureParams{name: "disabled"})
}

func TestTheHighestStateWithParamsIsDrawn(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareWithStateParams(tree))
	var names []string
	var states ui.VisualStateFlags
	// In every state up to each, which is the highest, and so wins.
	for _, rising := range []struct {
		name  string
		state ui.VisualStateFlags
	}{
		{"disabled", ui.VisualStateFlagDisabled},
		{"active", ui.VisualStateFlagActive},
		{"focused", ui.VisualStateFlagFocused},
		{"hovered", ui.VisualStateFlagHovered},
		{"pressed", ui.VisualStateFlagPressed},
		{"editing", ui.VisualStateFlagEditing},
		{"selected", stateFlagSelected},
		{"poisoned", stateFlagPoisoned},
	} {
		states |= rising.state
		names = append(names, rising.name)
		tree.Add(0, declareWithStateParams(tree).State(states, 0))
	}

	expectPicturesDrawn(t, layOutAndDraw(tree), append([]string{"own"}, names...)...)
}

func TestAStateWithNoParamsIsPassedOver(t *testing.T) {
	tree := newTree()
	declare := func(states ui.VisualStateFlags) element {
		return declareNamed(tree, "own").StateParams(ui.VisualStateFlagHovered, pictureParams{name: "hovered"}).State(states, 0)
	}
	tree.Add(0,
		declare(ui.VisualStateFlagPressed),
		declare(ui.VisualStateFlagPressed|ui.VisualStateFlagHovered|ui.VisualStateFlagDisabled),
	)

	expectPicturesDrawn(t, layOutAndDraw(tree), "own", "hovered")
}

// v1's TestVisualStatesExpandMultibitKeysAndHighestBitWins.
func TestParamsGivenForSeveralStatesAreForEachOfThem(t *testing.T) {
	tree := newTree()
	declare := func(states ui.VisualStateFlags) element {
		return declareNamed(tree, "own").
			StateParams(stateFlagSelected, pictureParams{name: "selected"}).
			StateParams(ui.VisualStateFlagDisabled|ui.VisualStateFlagHovered, pictureParams{name: "shared"}).
			StateParams(ui.VisualStateFlagPressed, pictureParams{name: "pressed"}).
			State(states, 0)
	}
	tree.Add(0,
		declare(ui.VisualStateFlagDisabled),
		declare(ui.VisualStateFlagHovered),
		declare(ui.VisualStateFlagDisabled|ui.VisualStateFlagHovered|ui.VisualStateFlagPressed),
		declare(ui.VisualStateFlagPressed|stateFlagSelected),
		// Only a state it is in counts, not the highest the params were given for.
		declareNamed(tree, "own").
			StateParams(ui.VisualStateFlagDisabled|ui.VisualStateFlagEditing, pictureParams{name: "lower"}).
			StateParams(ui.VisualStateFlagActive, pictureParams{name: "higher"}).
			State(ui.VisualStateFlagDisabled|ui.VisualStateFlagActive, 0),
	)

	expectPicturesDrawn(t, layOutAndDraw(tree), "shared", "shared", "pressed", "selected", "higher")
}

func TestOfTheParamsGivenForOneStateTheLastAreDrawn(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareNamed(tree, "own").
		StateParams(ui.VisualStateFlagHovered, pictureParams{name: "first"}).
		StateParams(ui.VisualStateFlagHovered, pictureParams{name: "last"}).
		State(ui.VisualStateFlagHovered, 0))

	expectPicturesDrawn(t, layOutAndDraw(tree), "last")
}

// v1's TestInteractiveSpriteResolvesPathAndTintIndependently, where each param was
// chosen on its own. In v2 the highest state's whole set is drawn.
func TestAStatesParamsReplaceAllOfTheVisualsOwn(t *testing.T) {
	tree := newTree()
	highest := pictureParams{height: 7}
	tree.Add(0, declareNamed(tree, "own").
		StateParams(ui.VisualStateFlagActive, pictureParams{name: "active"}).
		StateParams(ui.VisualStateFlagHovered, highest).
		State(ui.VisualStateFlagActive|ui.VisualStateFlagHovered, 0))

	if notes := layOutAndDraw(tree); notes[0].params != highest {
		t.Errorf("drew %+v, want %+v", notes[0].params, highest)
	}
}

func TestAnInheritedStateChoosesAChildsParams(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Vertical(
		declareNamed(tree, "own").StateParams(ui.VisualStateFlagHovered, pictureParams{name: "hovered"}),
	).State(ui.VisualStateFlagHovered, 0))

	expectPicturesDrawn(t, layOutAndDraw(tree), "hovered")
}

func TestNoStateChangesASize(t *testing.T) {
	tree := newTree()
	largeText := textParams{name: "large", text: makeWords(80), wraps: true}
	row := tree.Horizontal(
		declareWrapped(tree, 1, "two words").StateParams(allStates, largeText),
		tree.Visual(nineSliceVisual{}, nineSliceParams{size: m.Vec2{X: 30, Y: 30}, minimum: m.Vec2{X: 10, Y: 10}}).ID(2).
			StateParams(allStates, nineSliceParams{size: m.Vec2{X: 300, Y: 300}, minimum: m.Vec2{X: 100, Y: 100}}),
		tree.Visual(glyphVisual{}, glyphParams{width: 10, height: 20, ascent: 15}).ID(3).
			StateParams(allStates, glyphParams{width: 10, height: 20, ascent: 2}),
	).ChildrenAlignmentY(ui.AlignBaseline).Width(100)
	tree.Add(0, row)
	tree.LayOut(screen, measurer{})
	var rects [3]m.Rect
	for index := range rects {
		rects[index], _ = tree.Rect(gameID(index + 1))
	}

	row.State(allStates, 0)
	callCounts := map[sizeCall]int{}
	tree.LayOut(screen, measurer{callCounts: callCounts})

	for index, rect := range rects {
		expectRect(t, tree, gameID(index+1), rect)
	}
	for call := range callCounts {
		if call.name == largeText.name {
			t.Errorf("a state's params were asked for %s", call.call)
		}
	}
	if notes := draw(tree); notes[0].params != largeText {
		t.Errorf("drew %+v, want the state's params", notes[0].params)
	}
}

func TestMeasureIsTheSameInEveryState(t *testing.T) {
	tree := newTree()
	measured := declareNamed(tree, "own").StateParams(ui.VisualStateFlagActive, pictureParams{width: 90, height: 90}).
		State(ui.VisualStateFlagActive, 0)

	expectMeasure(t, tree, measured, screen.Size(), m.Vec2{X: 10, Y: 10})
}

func TestParamsForAStateThatCannotBePanic(t *testing.T) {
	tree := newTree()
	expectPanic(t, "no visual", func() {
		tree.NewElement().StateParams(ui.VisualStateFlagHovered, pictureParams{})
	})
	expectPanic(t, "no state", func() {
		declareNamed(tree, "picture").StateParams(0, pictureParams{})
	})
	expectPanic(t, "textParams", func() {
		declareNamed(tree, "picture").StateParams(ui.VisualStateFlagHovered, textParams{})
	})
	// A type alike in everything but its name is another one.
	type likeParams pictureParams
	expectPanic(t, "likeParams", func() {
		declareNamed(tree, "picture").StateParams(ui.VisualStateFlagHovered, likeParams{})
	})
}

func TestAnotherVisualTakesNothingOfTheStateParamsBefore(t *testing.T) {
	tree := newTree()
	tree.Add(0, declareNamed(tree, "own").
		StateParams(ui.VisualStateFlagHovered, pictureParams{name: "before"}).
		Visual(pictureVisual{}, pictureParams{name: "another"}).
		State(ui.VisualStateFlagHovered, 0))

	expectPicturesDrawn(t, layOutAndDraw(tree), "another")
}

func TestAResetLeavesNoStateAndNoParamsForOne(t *testing.T) {
	tree := newTree()
	tree.Add(0, ui.WithFloating(declareWithStateParams(tree).State(allStates, 0), declareWithStateParams(tree).State(allStates, allStates)))
	layOutAndDraw(tree)

	tree.Reset()
	// The elements of before are handed out again, the visuals too.
	tree.Add(0, declareNamed(tree, "parent").State(ui.VisualStateFlagActive, 0).
		Children(declareNamed(tree, "child").State(ui.VisualStateFlagHovered, 0)))

	notes := layOutAndDraw(tree)
	expectStates(t, notes, ui.VisualStateFlagActive, ui.VisualStateFlagActive|ui.VisualStateFlagHovered)
	expectPicturesDrawn(t, notes, "parent", "child")
}

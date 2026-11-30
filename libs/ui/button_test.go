package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

func TestAButtonCentresItsChildrenTogetherAndStretchesThemAcross(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Button(1,
		tree.NewElement().ID(2).Height(10),
		tree.NewElement().ID(3).Width(20).Height(20),
	).Width(100).Height(50))
	tree.LayOut(screen, measurer{})

	expectRect(t, tree, 1, m.Rect{Width: 100, Height: 50})
	expectRect(t, tree, 2, m.Rect{Y: 10, Width: 100, Height: 10})
	expectRect(t, tree, 3, m.Rect{Y: 20, Width: 20, Height: 20})
}

// v1's TestOverlayButtonKeepsBackgroundAndBorderOutsideLabelPadding.
func TestAButtonsBackgroundAndBorderAreItsWholeBoxAndItsPaddedLabelIsInside(t *testing.T) {
	tree := newTree()
	fill := func(name string) element { return declareNamed(tree, name).Fill().IgnoreLayout() }
	tree.Add(0, tree.Button(1, fill("background"), fill("border"), fill("label").Padding(8, 16)).Width(100).Height(40))

	notes := layOutAndDraw(tree)

	expectPicturesDrawn(t, notes, "background", "border", "label")
	for _, note := range notes {
		if want := (m.Rect{Width: 100, Height: 40}); note.element.Box != want {
			t.Errorf("%v lies at %+v, want %+v", note.params, note.element.Box, want)
		}
	}
	if got, want := notes[2].element.ContentBox, (m.Rect{X: 16, Y: 8, Width: 68, Height: 24}); got != want {
		t.Errorf("the label's content box is %+v, want %+v", got, want)
	}
}

// v1's TestButtonOmitsIdentityWhenDisabledOrEmpty, whose button with no ID is a vertical
// now: a disabled one keeps its ID.
func TestADisabledButtonKeepsItsIDAndLooksDisabledWithWhatIsInsideIt(t *testing.T) {
	tree := newTree()
	tree.Add(0, tree.Button(1, declareNamed(tree, "label")).State(ui.VisualStateFlagDisabled, 0))

	expectStates(t, layOutAndDraw(tree), ui.VisualStateFlagDisabled)
	if _, found := tree.Rect(1); !found {
		t.Error("the button has no rectangle")
	}
}

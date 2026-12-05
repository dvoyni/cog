package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// newCoveredTypist answers a typist of the field with ID 1 that declare declares, with what lies
// below 400 in its window covered, as a keyboard does.
func newCoveredTypist(t *testing.T, declare func(tree *tree, texts map[gameID]string) []element) *typist {
	typist := newTypist(t, map[gameID]string{1: ""}, declare)
	typist.state.SetInstantScroll(true)
	typist.covered = m.Rect{Y: 400, Width: 800, Height: 200}
	return typist
}

// The field lies at 450 in a page 500 high, which shows 100 more of its content when scrolled.
func TestTheScrollAreasAroundAnEditedFieldScrollItAboveWhatCoversIt(t *testing.T) {
	typist := newCoveredTypist(t, func(tree *tree, texts map[gameID]string) []element {
		return []element{tree.Vertical(
			tree.NewElement().Height(450),
			declareField(tree, 1, texts[1]),
			tree.NewElement().Height(130),
		).ID(pageID).ScrollY().Height(500)}
	})
	typist.press(ui.ButtonLeft, 5, 455)
	typist.step()
	expectRect(t, typist.trees[0].Tree, 1, m.Rect{Y: 380, Width: 100, Height: 20})
	expectRect(t, typist.trees[0].Tree, pageID, m.Rect{Width: 100, Height: 500})
	if position, _, _ := typist.trees[0].Tree.ScrollPosition(pageID); position != (m.Vec2{Y: 70}) {
		t.Errorf("the page is scrolled to %v, want 70", position)
	}
}

// The page can scroll 30 alone, so the field still lies 70 into what is covered.
func TestTheRootOfAnEditedFieldIsMovedUpByWhatScrollingLeavesCovered(t *testing.T) {
	typist := newCoveredTypist(t, func(tree *tree, texts map[gameID]string) []element {
		return []element{tree.Vertical(
			tree.NewElement().Height(450),
			declareField(tree, 1, texts[1]),
			tree.NewElement().Height(30),
		).ID(pageID).ScrollY().Height(470).Top(30)}
	})
	typist.press(ui.ButtonLeft, 5, 485)
	typist.step()
	expectRect(t, typist.trees[0].Tree, 1, m.Rect{Y: 380, Width: 100, Height: 20})
	expectRect(t, typist.trees[0].Tree, pageID, m.Rect{Y: -40, Width: 100, Height: 470})
	if position, _, _ := typist.trees[0].Tree.ScrollPosition(pageID); position != (m.Vec2{Y: 30}) {
		t.Errorf("the page is scrolled to %v, want 30", position)
	}
}

// The field lies at 500 in a column that does not scroll, below a button.
func TestARootMovedUpForAnEditedFieldIsBackOnceTheEditingEnds(t *testing.T) {
	typist := newCoveredTypist(t, func(tree *tree, texts map[gameID]string) []element {
		return []element{tree.Vertical(tree.Button(2).Width(100).Height(20), declareField(tree, 1, texts[1])).Top(480)}
	})
	typist.press(ui.ButtonLeft, 5, 505)
	typist.step()
	expectRect(t, typist.trees[0].Tree, 2, m.Rect{Y: 360, Width: 100, Height: 20})
	expectRect(t, typist.trees[0].Tree, 1, m.Rect{Y: 380, Width: 100, Height: 20})
	typist.tapKey(keyEscape)
	typist.step()
	typist.expectEditing(0)
	expectRect(t, typist.trees[0].Tree, 2, m.Rect{Y: 480, Width: 100, Height: 20})
	expectRect(t, typist.trees[0].Tree, 1, m.Rect{Y: 500, Width: 100, Height: 20})
}

func TestAFieldClearOfWhatIsCoveredMovesNothing(t *testing.T) {
	typist := newCoveredTypist(t, func(tree *tree, texts map[gameID]string) []element {
		return []element{tree.Vertical(
			tree.NewElement().Height(370),
			declareField(tree, 1, texts[1]),
			tree.NewElement().Height(200),
		).ID(pageID).ScrollY().Height(500).Top(10)}
	})
	typist.press(ui.ButtonLeft, 5, 385)
	typist.step()
	typist.expectEditing(1)
	expectRect(t, typist.trees[0].Tree, 1, m.Rect{Y: 380, Width: 100, Height: 20})
	if position, _, _ := typist.trees[0].Tree.ScrollPosition(pageID); position != (m.Vec2{}) {
		t.Errorf("the page is scrolled to %v, want 0", position)
	}
}

// What is covered lies to the right of the field.
func TestAFieldBesideWhatIsCoveredMovesNothing(t *testing.T) {
	typist := newCoveredTypist(t, func(tree *tree, texts map[gameID]string) []element {
		return []element{declareField(tree, 1, texts[1]).Top(500)}
	})
	typist.covered = m.Rect{X: 100, Y: 400, Width: 700, Height: 200}
	typist.press(ui.ButtonLeft, 5, 505)
	typist.step()
	typist.expectEditing(1)
	expectRect(t, typist.trees[0].Tree, 1, m.Rect{Y: 500, Width: 100, Height: 20})
}

// The page scrolls as far as it can, and the root covering the screen stays where it is laid out.
func TestARootThatCoversTheScreenIsNotMovedForAnEditedField(t *testing.T) {
	typist := newCoveredTypist(t, func(tree *tree, texts map[gameID]string) []element {
		return []element{tree.Vertical(
			tree.NewElement().Height(450),
			declareField(tree, 1, texts[1]),
			tree.NewElement().Height(30),
		).ID(pageID).ScrollY().Height(470).Top(30).CoverScreen()}
	})
	typist.press(ui.ButtonLeft, 5, 485)
	typist.step()
	expectRect(t, typist.trees[0].Tree, pageID, m.Rect{Y: 30, Width: 100, Height: 470})
	expectRect(t, typist.trees[0].Tree, 1, m.Rect{Y: 450, Width: 100, Height: 20})
}

// While the page glides to show the field, its root stays where it is laid out.
func TestARootStaysPutWhileAScrollAreaGlidesToShowTheEditedField(t *testing.T) {
	typist := newCoveredTypist(t, func(tree *tree, texts map[gameID]string) []element {
		return []element{tree.Vertical(
			tree.NewElement().Height(450),
			declareField(tree, 1, texts[1]),
			tree.NewElement().Height(130),
		).ID(pageID).ScrollY().Height(500)}
	})
	typist.state.SetInstantScroll(false)
	typist.press(ui.ButtonLeft, 5, 455)
	typist.step()
	expectRect(t, typist.trees[0].Tree, pageID, m.Rect{Width: 100, Height: 500})
	expectRect(t, typist.trees[0].Tree, 1, m.Rect{Y: 450, Width: 100, Height: 20})
}

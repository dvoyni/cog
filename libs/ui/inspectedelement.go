package ui

import (
	"fmt"
	"reflect"
	"slices"
	"strconv"
	"strings"

	"github.com/dvoyni/cog/libs/m"
)

// InspectedElement is one element of an InspectedTree.
type InspectedElement[I comparable, T any] struct {
	// ParentIndex is where its parent lies among the tree's Elements, -1 for a root,
	// and Depth how many elements it lies inside.
	ParentIndex int
	Depth       int
	// ID is the game's, where it has one, and Part the part of the scroll area it lies in that it
	// is, which goes by that one's ID.
	ID   m.Maybe[I]
	Part Part
	// Declaration is what it was declared as.
	Declaration InspectedDeclaration[I, T]
	// Active is whether the last LayOut reached it. One that did not, as a child its
	// grid has no cell for and what is inside that child, has nothing of what follows,
	// even where an earlier LayOut did: all of it is zero.
	Active bool
	// Box is its rectangle, ContentBox that inside its padding, a scroll area's content
	// showing through it, and Clip what it is cut to, where it is.
	Box        m.Rect
	ContentBox m.Rect
	Clip       m.Maybe[m.Rect]
	// IsOutOfSight is whether it is not drawn for where it lies: cut to nothing, or with its
	// box wholly outside its clip, as a row scrolled away is.
	IsOutOfSight bool
	// Layer is the layer it is on, and DrawOrder where it comes among all those the
	// last LayOut reached in the order they are drawn, counted from 0.
	Layer     int32
	DrawOrder int
	// VisualStates are those it is in.
	VisualStates VisualStateFlags
	// Sizes are those layout found on the way to Box.
	Sizes InspectedSizes
	// ScrollArea is how it is scrolled, where it is a scroll area.
	ScrollArea m.Maybe[InspectedScrollArea]
	// Edit is how it is edited, where it is a text field that was settled as edited.
	Edit m.Maybe[InspectedEdit]
}

// InspectedScrollArea is how a scroll area of an InspectedTree is scrolled.
type InspectedScrollArea struct {
	// Position is how far it has moved its content along each axis, as it is kept, and
	// ContentSize how large that content is, ContentBox's size at least.
	Position    m.Vec2
	ContentSize m.Vec2
}

// InspectedEdit is how a text field of an InspectedTree is edited.
type InspectedEdit struct {
	// CaretOffset is where in the text the caret is, in bytes, CaretBox where it lies, less
	// what sticks out of the field, and IsCaretShown whether it shows, as it does not at
	// every moment while it blinks.
	CaretOffset  int
	CaretBox     m.Rect
	IsCaretShown bool
	// SelectionFrom and SelectionTo are where in the text what is selected starts and ends, in
	// bytes, both CaretOffset where nothing is, and SelectionBoxes where it lies, less what sticks
	// out of the field, each a stretch of a line.
	SelectionFrom  int
	SelectionTo    int
	SelectionBoxes []m.Rect
	// Scroll is how far the text is moved to the left, to show the caret. One that is Multiline is
	// moved up as its ScrollArea says.
	Scroll float32
}

// String writes the element as text. Its first line says how it places its children,
// its ID, which part it is, and where it lies and how it is drawn, or that it was not laid out. After it
// come, each on a line after a ·, what was set on it, as the calls that set it, the
// sizes layout found, how it is scrolled and how it is edited, without those it has none of.
func (element InspectedElement[I, T]) String() string {
	var text strings.Builder
	text.WriteString(element.Declaration.Layout.describe())
	if id, ok := element.ID.Get(); ok {
		fmt.Fprintf(&text, " id %s", describeID(id))
	}
	if element.Part != PartNone {
		fmt.Fprintf(&text, " part %s", element.Part.describe())
	}
	if element.Active {
		fmt.Fprintf(&text, " at %s", describeRect(element.Box))
		if element.ContentBox != element.Box {
			fmt.Fprintf(&text, ", content box %s", describeRect(element.ContentBox))
		}
		if clip, ok := element.Clip.Get(); ok {
			fmt.Fprintf(&text, ", cut to %s", describeRect(clip))
		}
		if element.IsOutOfSight {
			text.WriteString(", out of sight")
		}
		fmt.Fprintf(&text, ", layer %d, drawn %d", element.Layer, element.DrawOrder)
		if element.VisualStates != 0 {
			fmt.Fprintf(&text, ", %s", element.VisualStates.describe())
		}
	} else {
		text.WriteString(", not laid out")
	}
	if declaration := element.Declaration.String(); declaration != "" {
		fmt.Fprintf(&text, "\n    · %s", declaration)
	}
	if element.Active {
		fmt.Fprintf(&text, "\n    · %s", element.Sizes)
	}
	if scrollArea, ok := element.ScrollArea.Get(); ok {
		fmt.Fprintf(&text, "\n    · scrolled by (%g, %g) of %s", scrollArea.Position.X, scrollArea.Position.Y, describeSize(scrollArea.ContentSize))
	}
	if edit, ok := element.Edit.Get(); ok {
		fmt.Fprintf(&text, "\n    · edited, the caret before byte %d, at %s", edit.CaretOffset, describeRect(edit.CaretBox))
		if !edit.IsCaretShown {
			text.WriteString(" and not shown")
		}
		if edit.SelectionFrom != edit.SelectionTo {
			fmt.Fprintf(&text, ", bytes %d to %d selected", edit.SelectionFrom, edit.SelectionTo)
			separator := " at "
			for _, box := range edit.SelectionBoxes {
				text.WriteString(separator + describeRect(box))
				separator = " and "
			}
		}
		if edit.Scroll != 0 {
			fmt.Fprintf(&text, ", the text moved by %g", edit.Scroll)
		}
	}
	return text.String()
}

// fillLaidOut fills in what the last layout, which reached declared, made of it.
func (element *InspectedElement[I, T]) fillLaidOut[M, D any](declared *declaredElement[I, M, D, T], drawOrder int) {
	tree := declared.tree
	element.Active = true
	element.Box = tree.scaleToUnits(declared.box())
	element.ContentBox = tree.scaleToUnits(declared.contentBox())
	if clip, ok := declared.clip.Get(); ok {
		element.Clip = m.Some(tree.scaleToUnits(clip))
	}
	element.IsOutOfSight = declared.isOutOfSight()
	element.Layer = declared.layer
	element.DrawOrder = drawOrder
	element.VisualStates = declared.visualStates
	element.Sizes = inspectedSizesFromDeclaredElement(declared)
	if declared.isScrollArea() {
		element.ScrollArea = m.Some(InspectedScrollArea{
			Position:    declared.scrollArea().describePosition(),
			ContentSize: tree.scaleToUnits(declared.scrolledContentBox()).Size(),
		})
	}
	if declared.textField != nil {
		element.Edit = declared.textField.edit
		if edit, ok := element.Edit.Get(); ok {
			edit.SelectionBoxes = slices.Clone(edit.SelectionBoxes)
			element.Edit = m.Some(edit)
		}
	}
}

// describeID answers an ID of the game's, quoted where it is a string.
func describeID[I comparable](id I) string {
	description := fmt.Sprintf("%+v", id)
	if reflect.ValueOf(id).Kind() == reflect.String {
		return strconv.Quote(description)
	}
	return description
}

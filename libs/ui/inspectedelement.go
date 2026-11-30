package ui

import (
	"fmt"
	"reflect"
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
	// ID is the game's, where it has one.
	ID m.Maybe[I]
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
}

// InspectedScrollArea is how a scroll area of an InspectedTree is scrolled.
type InspectedScrollArea struct {
	// Position is how far it has moved its content along each axis, as it is kept, and
	// ContentSize how large that content is, ContentBox's size at least.
	Position    m.Vec2
	ContentSize m.Vec2
}

// String writes the element as text. Its first line says how it places its children,
// its ID, and where it lies and how it is drawn, or that it was not laid out. After it
// come, each on a line after a ·, what was set on it, as the calls that set it, the
// sizes layout found and how it is scrolled, without those it has none of.
func (element InspectedElement[I, T]) String() string {
	var text strings.Builder
	text.WriteString(element.Declaration.Layout.describe())
	if id, ok := element.ID.Get(); ok {
		fmt.Fprintf(&text, " id %s", describeID(id))
	}
	if element.Active {
		fmt.Fprintf(&text, " at %s", describeRect(element.Box))
		if element.ContentBox != element.Box {
			fmt.Fprintf(&text, ", content box %s", describeRect(element.ContentBox))
		}
		if clip, ok := element.Clip.Get(); ok {
			fmt.Fprintf(&text, ", cut to %s", describeRect(clip))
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
}

// describeID answers an ID of the game's, quoted where it is a string.
func describeID[I comparable](id I) string {
	description := fmt.Sprintf("%+v", id)
	if reflect.ValueOf(id).Kind() == reflect.String {
		return strconv.Quote(description)
	}
	return description
}

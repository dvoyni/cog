package ui

import (
	"fmt"
	"strings"

	"github.com/dvoyni/cog/libs/m"
)

// InspectedTree is a tree written down as Tree.Inspect found it: the screen of its
// last LayOut and each of its elements, what it was declared as beside what layout
// made of it. It is a copy, which the tree's next Reset leaves as it is, and String
// writes it as text, for an agent to log. Every length and place in it is in the
// screen's units.
//
// I is the game's own ID type, and T the material elements are painted by.
type InspectedTree[I comparable, T any] struct {
	// Screen is the screen the tree was laid out on, cut to whole pixels where it is
	// on them, SafeArea the part of it the roots but CoverScreen ones were laid out
	// inside, cut inward to them, and PixelsPerUnit its pixels to a unit. They are
	// zero where the tree has never been laid out. FloatingPointPosition is whether
	// nothing was rounded.
	Screen                m.Rect
	SafeArea              m.Rect
	PixelsPerUnit         float32
	FloatingPointPosition bool
	// Elements are the roots and everything inside them, in the tree's order: roots
	// in the order they were added, a parent before its children, children in their
	// order, and after them the tracks of its scrollbars, each with its thumb. An element that
	// is neither a root nor inside one is not among them.
	Elements []InspectedElement[I, T]
	// Reports are those Inspect was given.
	Reports []error
}

// String writes the tree as text: its screen, its safe area where that is less than
// the screen, its reports, one a line after a !, and its elements, each on a line of
// its own, indented under its parent's, with what InspectedElement.String says of it
// on lines after a · below.
func (inspected InspectedTree[I, T]) String() string {
	var text strings.Builder
	fmt.Fprintf(&text, "screen %s, %g px/unit", describeRect(inspected.Screen), inspected.PixelsPerUnit)
	if inspected.SafeArea != inspected.Screen {
		fmt.Fprintf(&text, ", safe area %s", describeRect(inspected.SafeArea))
	}
	if inspected.FloatingPointPosition {
		text.WriteString(", floating point positions")
	}
	text.WriteString("\n")
	for _, report := range inspected.Reports {
		fmt.Fprintf(&text, "! %v\n", report)
	}
	for _, element := range inspected.Elements {
		indentation := strings.Repeat("  ", element.Depth)
		text.WriteString(indentation)
		text.WriteString(strings.ReplaceAll(element.String(), "\n", "\n"+indentation))
		text.WriteString("\n")
	}
	return text.String()
}

// addElement adds declared and everything inside it, which lie under the element at
// parentIndex, where drawOrders are the places of what the last layout reached in the
// order of drawing.
func (inspected *InspectedTree[I, T]) addElement[M, D any](
	declared *declaredElement[I, M, D, T], parentIndex int, drawOrders map[*declaredElement[I, M, D, T]]int,
) {
	element := InspectedElement[I, T]{
		ParentIndex: parentIndex,
		ID:          declared.id,
		Part:        declared.part,
		Declaration: inspectedDeclarationFromDeclaredElement(declared),
	}
	if parentIndex >= 0 {
		element.Depth = inspected.Elements[parentIndex].Depth + 1
	}
	// An element an earlier layout reached is not among them, nor one whose grid no
	// longer has a cell for it.
	if drawOrder, ok := drawOrders[declared]; ok {
		element.fillLaidOut(declared, drawOrder)
	}
	index := len(inspected.Elements)
	inspected.Elements = append(inspected.Elements, element)
	for child := declared.firstChild; child != nil; child = child.nextSibling {
		inspected.addElement(child, index, drawOrders)
	}
}

// describeRect answers rect's place and size.
func describeRect(rect m.Rect) string {
	return fmt.Sprintf("(%g, %g) %s", rect.X, rect.Y, describeSize(rect.Size()))
}

// describeSize answers a size's width and height.
func describeSize(size m.Vec2) string {
	return fmt.Sprintf("%g×%g", size.X, size.Y)
}

package ui

import (
	"fmt"

	"github.com/dvoyni/cog/libs/m"
)

// elementChunkLength is how many elements are allocated at once.
const elementChunkLength = 256

// defaultElementCount is how many elements a tree starts with.
const defaultElementCount = 1024

// Tree holds the elements one declarer makes, with those among them it adds to
// the screen as roots, and lays them out. Its constructors answer the elements,
// which are preallocated and handed out again after each Reset, so declaring
// and laying out an unchanged screen allocates nothing.
//
// I is the game's own ID type. M is what visuals measure with, D what they draw
// with, and T the material they are painted by: the library only hands them on.
//
// A Tree is not safe for concurrent use.
type Tree[I comparable, M, D, T any] struct {
	// elementChunks hold the elements. A chunk never moves, so the pointers
	// between elements and in Element stay good as the tree grows.
	elementChunks []*[elementChunkLength]declaredElement[I, M, D, T]
	declaredCount int
	roots         []*declaredElement[I, M, D, T]
	// line is what layout shares a main axis in, one line at a time.
	line line
	// declarationNumber counts the Resets, to refuse an Element of before one.
	declarationNumber uint64
}

// NewTree answers a tree with room for elementCount elements, zero meaning
// 1024. It grows past that, allocating, as more are declared. A count below
// zero panics.
func NewTree[I comparable, M, D, T any](elementCount int) *Tree[I, M, D, T] {
	if elementCount < 0 {
		panic(fmt.Sprintf("ui: a tree cannot start with %d elements", elementCount))
	}
	if elementCount == 0 {
		elementCount = defaultElementCount
	}
	tree := &Tree[I, M, D, T]{
		elementChunks: make([]*[elementChunkLength]declaredElement[I, M, D, T],
			(elementCount+elementChunkLength-1)/elementChunkLength),
	}
	for index := range tree.elementChunks {
		tree.elementChunks[index] = new([elementChunkLength]declaredElement[I, M, D, T])
	}
	return tree
}

// NewElement declares an empty element, to be set up by its setters. Its
// children, if given any, each lie at the top left of its content box unless
// placed or aligned otherwise.
func (tree *Tree[I, M, D, T]) NewElement() Element[I, M, D, T] {
	return tree.declare(layoutNone)
}

// Overlay declares an element whose children each lie at the top left of its
// content box unless placed by their edges and pivots or aligned otherwise, a
// later one over an earlier.
func (tree *Tree[I, M, D, T]) Overlay(children ...Element[I, M, D, T]) Element[I, M, D, T] {
	return tree.declare(layoutNone).Children(children...)
}

// Horizontal declares an element that places its children from left to right,
// GapX apart, spread along it by ChildrenAlignmentX.
func (tree *Tree[I, M, D, T]) Horizontal(children ...Element[I, M, D, T]) Element[I, M, D, T] {
	return tree.declare(layoutHorizontal).Children(children...)
}

// Vertical declares an element that places its children from top to bottom,
// GapY apart, spread along it by ChildrenAlignmentY.
func (tree *Tree[I, M, D, T]) Vertical(children ...Element[I, M, D, T]) Element[I, M, D, T] {
	return tree.declare(layoutVertical).Children(children...)
}

// Spacer declares an element that holds room among its siblings. It stretches
// on both axes, with a weight of 1: along a horizontal or vertical it takes
// what is to spare, beyond a size set on it, and across, it fills its parent
// where no size is set.
func (tree *Tree[I, M, D, T]) Spacer() Element[I, M, D, T] {
	return tree.declare(layoutNone).StretchX(1).StretchY(1)
}

// Add adds roots, after those the tree has. Each is placed on the screen LayOut
// is given, as an overlay places a child. layer is the canvas layer they go on,
// which orders what is drawn and nothing of layout: nothing draws yet, so the
// tree does not keep it.
//
// Each root takes its one place: one that has a parent or is a root already
// panics, as do one of another tree and one from before the tree's last Reset.
// A zero root is an empty element.
func (tree *Tree[I, M, D, T]) Add(layer int32, roots ...Element[I, M, D, T]) {
	for _, root := range roots {
		tree.roots = append(tree.roots, tree.attach(root))
	}
}

// Reset takes every element back for the tree to be declared anew. Every
// Element declared before it panics when used.
func (tree *Tree[I, M, D, T]) Reset() {
	tree.declarationNumber++
	tree.declaredCount = 0
	tree.roots = tree.roots[:0]
}

// LayOut gives every root, and every element inside one, its rectangle on
// screen, in the screen's units: the screen holds a root as an overlay's content
// box holds a child, so a root lies at its top left unless placed by its edges
// and pivots or aligned otherwise, is shrunk to fit it, fills it where it
// stretches, and takes its shares of it.
//
// An element's size along an axis is the one set on it, or else what its
// children give, within its minimum and maximum. A parent is sized from its
// children's exact sizes as they are before any is stretched or shrunk into it,
// and then gives each child its share of it, where one is set: it is not sized
// again. A share counts while the parent is sized too only where the parent's
// size along the axis is a number set on it, or a share of one, the screen's
// being set. A horizontal stretches and shrinks along its width among all its
// children at once, a vertical along its height, and every other parent child
// by child. Every size is a whole number: what is set is rounded up, as a share
// is, and the sizes along a horizontal or vertical are rounded together.
func (tree *Tree[I, M, D, T]) LayOut(screen m.Rect) {
	screenSize := [2]m.Maybe[float32]{m.Some(screen.Width), m.Some(screen.Height)}
	for _, root := range tree.roots {
		root.measureWidths(screenSize)
		root.sizeAcross(axisX, screen.Width)
		root.layOutWidths()
		root.sizeAcross(axisY, screen.Height)
		root.position = [2]float32{
			screen.X + root.offsetAcross(axisX, screen.Width),
			screen.Y + root.offsetAcross(axisY, screen.Height),
		}
		root.layOutHeights()
	}
}

// Rect answers where LayOut put the element with id, and whether there is one:
// its whole rectangle, in the screen's units. Where several share the ID, it is
// the first in the tree, whatever order the calls that made them ran in: roots
// in the order they were added, a parent before its children, children in their
// order. An element no LayOut has reached since it was declared, as one of no
// root, has no rectangle.
func (tree *Tree[I, M, D, T]) Rect(id I) (m.Rect, bool) {
	for _, root := range tree.roots {
		if found := root.find(id); found != nil {
			return found.rect(), true
		}
	}
	return m.Rect{}, false
}

// declare takes the next element, adding a chunk when those there are, are
// full.
func (tree *Tree[I, M, D, T]) declare(childLayout layout) Element[I, M, D, T] {
	chunkIndex := tree.declaredCount / elementChunkLength
	if chunkIndex == len(tree.elementChunks) {
		tree.elementChunks = append(tree.elementChunks, new([elementChunkLength]declaredElement[I, M, D, T]))
	}
	declared := &tree.elementChunks[chunkIndex][tree.declaredCount%elementChunkLength]
	tree.declaredCount++
	*declared = declaredElement[I, M, D, T]{tree: tree, layout: childLayout, shrinkWeight: [2]float32{1, 1}}
	return Element[I, M, D, T]{declared: declared, declarationNumber: tree.declarationNumber}
}

// attach marks the element reference names as a child or a root, and answers
// it, declaring an empty one for the zero Element.
func (tree *Tree[I, M, D, T]) attach(reference Element[I, M, D, T]) *declaredElement[I, M, D, T] {
	if reference.declared == nil {
		reference = tree.NewElement()
	}
	declared := reference.requireCurrent()
	if declared.tree != tree {
		panic("ui: an Element of another tree was given to this one")
	}
	if declared.attached {
		panic("ui: an element was given a second parent: it is a child or a root already")
	}
	declared.attached = true
	return declared
}

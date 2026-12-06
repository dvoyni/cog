package ui

import (
	"fmt"
	"math"

	"github.com/dvoyni/cog/libs/m"
)

// maximumStripCount is the most columns, and the most rows, that may be set on a
// grid, far more than a screen shows, so that a count given by mistake panics
// before it takes the memory.
const maximumStripCount = 10000

// Element is a checked reference to one element of a Tree, whose constructors
// answer it. A setter changes the element it is called on and answers the same
// reference, so calls chain, and every copy of a reference names the one
// element.
//
// An element has one parent: giving it a second, as a child or a root, panics.
// It lives until its tree's next EndDeclaration or Reset: using it after panics.
// The zero Element names no element: Children and Tree.Add take it as an empty
// one, which has its place among its siblings and their gaps, and a setter on it
// panics, so an element to set is made with Tree.NewElement.
//
// A setter panics for NaN, and for an infinite size, minimum, padding, gap, edge,
// pivot, weight or share, or a maximum infinite below zero. A maximum infinite
// above it, exact or a share, is none.
type Element[I comparable, M, D, T any] struct {
	declared *declaredElement[I, M, D, T]
	// declarationNumber is the tree's when the element was declared.
	declarationNumber uint64
}

// ID gives the element the game's ID, by which its tree's Rect, Layer, Clip and
// DrawOrder find it and an Interface tells of it. Every value of I is an ID, its zero
// value too, and an element given none has none. Several elements may share one, and
// are then one target.
//
// What the pointer does on an element with an ID, and on what is inside it that has
// none, is the element's. A scrollbar's track and thumb go by their scroll area's, and
// one of their own panics.
func (element Element[I, M, D, T]) ID(id I) Element[I, M, D, T] {
	declared := element.requireCurrent()
	if declared.part != PartNone {
		panic("ui: ID was called on a scrollbar's track or thumb: it goes by the scroll area's")
	}
	declared.id = m.Some(id)
	return element
}

// Children adds children after those the element has, in their order. A
// horizontal element places them from left to right, a vertical one from top to
// bottom, a grid each in a cell, and any other each at the top left of its
// content box, where their edges, pivots and alignment do not say otherwise. A
// child that ignores layout takes no place among them.
//
// Each child takes its one place: one that has a parent or is a root panics, as
// do one of another tree, one from before the tree's last Reset, the element
// itself and one the element is inside. A zero child is an empty element.
func (element Element[I, M, D, T]) Children(children ...Element[I, M, D, T]) Element[I, M, D, T] {
	declared := element.requireCurrent()
	for _, child := range children {
		declared.addChild(declared.tree.attach(child, declared))
	}
	return element
}

// Visual sets what the element shows, visual with this element's params, in
// place of any it had with the params StateParams gave it, and sizes the element
// by it, as the Visual interface says. A nil visual panics. A text field's text shows over
// it.
//
// The tree keeps visual and its own copy of params until its next Reset, which
// lets go of both. It copies nothing they point to, so none of that may be
// changed in place until then. A visual that is a value with fields
// of its own allocates each time it is given: what differs between elements
// belongs in params.
func (element Element[I, M, D, T]) Visual[P any](visual Visual[M, D, T, P], params P) Element[I, M, D, T] {
	declared := element.requireCurrent()
	if visual == nil {
		panic("ui: Visual was given no visual")
	}
	declared.visual = declared.tree.storeVisual(visual, params)
	return element
}

// State changes the visual states the element is in, and so those of everything
// inside it but what floats: they are its parent's, without those in remove and with
// those in add. A state in both is added. Called again, it adds and removes more.
//
// An element that cannot be used, with its label and its picture, is
// State(VisualStateFlagDisabled, 0), and a child that keeps its look whatever its
// parent is in is State(0, ^VisualStateFlags(0)).
func (element Element[I, M, D, T]) State(add, remove VisualStateFlags) Element[I, M, D, T] {
	declared := element.requireCurrent()
	declared.addedStates |= add
	declared.removedStates |= remove
	return element
}

// StateParams sets the params the element's visual draws with, in place of all of its
// own, while the element is in state or, where that is several, in any of them. Of the
// states it is in that have params, the highest decides, in the order VisualStateFlags
// says, and of the params given for that one, the last.
//
// A state changes how the element looks and never its size: the visual is measured
// with its own params alone.
//
// Set the visual first: an element that shows none panics, as do no state and params
// of another type than the visual's. The tree keeps its copy of params as Visual does.
func (element Element[I, M, D, T]) StateParams[P any](state VisualStateFlags, params P) Element[I, M, D, T] {
	declared := element.requireCurrent()
	declared.tree.storeStateParams(declared.visual, state, params)
	return element
}

// TextStateParams sets the params a text field's text draws with, in place of all of its own
// but for the text itself, while the field is in state, as StateParams does for its visual:
// the text is measured for the field's height with its own params alone.
//
// An element that is no text field panics, as do no state and params of another type than
// the text's. The tree keeps its copy of params as Visual does.
func (element Element[I, M, D, T]) TextStateParams[P any](state VisualStateFlags, params P) Element[I, M, D, T] {
	declared := element.requireCurrent()
	declared.tree.storeStateParams(declared.requireTextField("TextStateParams").text, state, params)
	return element
}

// Multiline has a text field's text wrap at the width of its content box, as high as its lines are,
// and has the field be a scroll area along the Y axis, as ScrollY has it: with MaxHeight it is as
// tall as its lines up to that, and then scrolls, and with ScrollbarY shows where it is. The text
// lies at the top of the content box, and is moved to show the caret as the player moves it or types.
// EditingActionEnter breaks the line. An element that is no text field panics.
func (element Element[I, M, D, T]) Multiline() Element[I, M, D, T] {
	element.requireCurrent().requireTextField("Multiline").text.setMultiline()
	return element.ScrollY()
}

// SubmitOnEnter has EditingActionEnter submit a text field that is Multiline, as it does any other,
// and break its line with Shift held alone. An element that is no text field panics.
func (element Element[I, M, D, T]) SubmitOnEnter() Element[I, M, D, T] {
	element.requireCurrent().requireTextField("SubmitOnEnter").submitsOnEnter = true
	return element
}

// Mask has a text field show each character of its text as mask, as a password is, a line break
// being one too. The text it is declared with, InteractionEdit's and every place in either are the
// caller's still. Words are gone through as they show. A rune that cannot be typed into a field, as
// a control character, and an element that is no text field panic.
func (element Element[I, M, D, T]) Mask(mask rune) Element[I, M, D, T] {
	field := element.requireCurrent().requireTextField("Mask")
	if !isTypable(mask) {
		panic(fmt.Sprintf("ui: a text field's characters cannot show as %q", mask))
	}
	field.mask = m.Some(mask)
	return element
}

// MaxLength has a text field take no more than characterCount characters, as the player sees them,
// a letter with its accents being one, and a line break: what is typed or inserted past that is left out, before it is
// told of. A text declared longer stays so, and takes nothing more until it is shorter. A count below
// zero and an element that is no text field panic.
func (element Element[I, M, D, T]) MaxLength(characterCount int) Element[I, M, D, T] {
	field := element.requireCurrent().requireTextField("MaxLength")
	if characterCount < 0 {
		panic(fmt.Sprintf("ui: a text field cannot be limited to %d characters", characterCount))
	}
	field.maxLength = m.Some(characterCount)
	return element
}

// AllowRunes has a text field leave out what allows answers false of, of what is typed or inserted,
// the line breaks of one that is Multiline included, before it is told of. The text it is declared with is as it is. allows is called while input is
// applied, in the update after, so it reads nothing that may change meanwhile. A nil allows and an
// element that is no text field panic.
//
// A function that captures variables allocates each time it is made, and one declared by itself, as
// unicode.IsDigit, does not.
func (element Element[I, M, D, T]) AllowRunes(allows func(character rune) bool) Element[I, M, D, T] {
	field := element.requireCurrent().requireTextField("AllowRunes")
	if allows == nil {
		panic("ui: AllowRunes was given no function")
	}
	field.allowsRune = allows
	return element
}

// Caret sets what a text field's caret is drawn with, visual with params, over a box as wide as
// CaretWidth says and as high as the caret's line. Without it the field's text draws one. A nil
// visual and an element that is no text field panic. The tree keeps visual and params as Visual
// does.
func (element Element[I, M, D, T]) Caret[P any](visual Visual[M, D, T, P], params P) Element[I, M, D, T] {
	declared := element.requireCurrent()
	if visual == nil {
		panic("ui: Caret was given no visual")
	}
	declared.requireTextField("Caret").caret = declared.tree.storeVisual(visual, params)
	return element
}

// CaretWidth sets how wide a text field's caret is, in the screen's units, whatever it is drawn
// with. Zero is a point of its window, and a width below zero is zero. One that is infinite or
// NaN and an element that is no text field panic.
func (element Element[I, M, D, T]) CaretWidth(width float32) Element[I, M, D, T] {
	declared := element.requireCurrent()
	width = requireFinite("CaretWidth", width)
	declared.requireTextField("CaretWidth").caretWidth = m.Some(max(width, 0))
	return element
}

// Selection sets what a text field's selection is drawn with, visual with params, under its text,
// once for each line of it, or on a line of text of both directions for each stretch, over a box
// as wide as that is and as high as the line. Without it the field's text draws it. A nil visual
// and an element that is no text field panic. The tree keeps visual and params as Visual does.
func (element Element[I, M, D, T]) Selection[P any](visual Visual[M, D, T, P], params P) Element[I, M, D, T] {
	declared := element.requireCurrent()
	if visual == nil {
		panic("ui: Selection was given no visual")
	}
	declared.requireTextField("Selection").selection = declared.tree.storeVisual(visual, params)
	return element
}

// IgnoreVisualSize keeps the element's visual from giving it a size or a
// minimum, on both axes, so it is sized by what is set on it, its children, its
// padding and its parent. A ratio PreserveAspectRatio keeps is still the
// visual's.
func (element Element[I, M, D, T]) IgnoreVisualSize() Element[I, M, D, T] {
	element.requireCurrent().ignoresVisualSize = true
	return element
}

// PreserveAspectRatio keeps the ratio of width to height that the visual's
// DefaultSize has, of the content box, as an image's picture keeps its shape.
// An element whose visual answers no width or no height keeps none.
//
// A ratio fills the axis nothing else sizes, and counts for the parent too: with
// a width and no height set, or stretched to, the height follows the final
// width. A width follows a height only where that height is known before any
// width is: one set on the element, one two opposite edges give it, or the room
// it is stretched to across, where the room's height is known so in turn. A
// height that comes from what its siblings hold, or is changed once the widths
// are final, leaves the width as it was. A grid's cell has no height known
// before widths, so a width follows neither a stretch to it nor a share of it.
// With both set, they win, and a length two opposite edges give counts as set.
// Where no height is known, MaxHeight still caps the width: an image of 100 by
// 100 with MaxHeight(50) is 50 by 50. MaxHeightRel does where the height it is a
// share of is known by then. An author's AspectRatio beats this one.
//
// PaddingRel's shares count around the ratio, and the length the ratio finds
// holds those of itself: a square image 100 wide, a tenth of its height at the
// top and at the bottom, is tall enough to leave its content box square. Where
// the shares of the two sides add up to 1 or more no length does, and the exact
// padding counts. It does too in a width that is the visual's own, where no
// height is known.
func (element Element[I, M, D, T]) PreserveAspectRatio() Element[I, M, D, T] {
	element.requireCurrent().preservesAspectRatio = true
	return element
}

// AspectRatio keeps the element's width ratio times its height, of its whole box,
// as Width and Height are, and fills an axis as PreserveAspectRatio does. An
// infinite ratio, and one of zero or less, sets none, and NaN panics.
func (element Element[I, M, D, T]) AspectRatio(ratio float32) Element[I, M, D, T] {
	declared := element.requireCurrent()
	if ratio < 0 || ratio > math.MaxFloat32 {
		ratio = 0
	}
	declared.aspectRatio = requireFinite("AspectRatio", ratio)
	return element
}

// Width sets the element's width, in the screen's units, its padding included,
// in place of the one its visual and children give. It is rounded up to a whole
// pixel, and one below zero is zero.
//
// The element's parent is sized from it, held within MinWidth and MaxWidth, but
// the element can still end up another width: WidthRel replaces it once the
// parent is sized, shrinking, on unless ShrinkX turns it off, fits it into its
// parent, and StretchX grows it along a horizontal.
//
// Without one the element is as wide as the larger of what its visual asks for
// and what its children give, side by side with their gaps in a horizontal, its
// columns with theirs in a grid and the widest of them in any other element,
// with its left and right padding, unless a ratio it keeps gives the width.
func (element Element[I, M, D, T]) Width(value float32) Element[I, M, D, T] {
	element.requireCurrent().authorSize[axisX].exact = m.Some(requireFinite("Width", value))
	return element
}

// Height sets the element's height, in the screen's units, its padding
// included, in place of the one its visual and children give. It is rounded up
// to a whole pixel, and one below zero is zero.
//
// The element's parent is sized from it, held within MinHeight and MaxHeight,
// but the element can still end up another height: HeightRel replaces it once
// the parent is sized, shrinking, on unless ShrinkY turns it off, fits it into
// its parent, and StretchY grows it along a vertical.
//
// Without one the element is as tall as the larger of what its visual asks for
// and what its children give, one under another with their gaps in a vertical,
// its rows with theirs in a grid and the tallest of them in any other element,
// with its top and bottom padding, unless a ratio it keeps gives the height.
func (element Element[I, M, D, T]) Height(value float32) Element[I, M, D, T] {
	element.requireCurrent().authorSize[axisY].exact = m.Some(requireFinite("Height", value))
	return element
}

// WidthRel sets the element's width as a share of its parent's content box, of
// its parent's whole box where the element ignores layout, or of the screen for
// a root, 0.5 being half of it. A share below zero is zero.
//
// It replaces the width once the parent is sized. The parent is sized from the
// width Width set, or else from what the element's visual and children give, and
// is not sized again. Where the parent's width is itself a number set on it, the
// share counts while the parent is sized too.
//
// A grid's child takes its share of its cell instead. A cell is not known while
// the grid is sized, so the share never counts then, whatever is set on the
// grid.
//
// Shrinking, on unless ShrinkX turns it off, keeps the element within its
// parent as it does any other, so a share above 1 is cut to the parent's room
// without ShrinkX(0).
func (element Element[I, M, D, T]) WidthRel(share float32) Element[I, M, D, T] {
	element.requireCurrent().authorSize[axisX].share = m.Some(requireFinite("WidthRel", share))
	return element
}

// HeightRel sets the element's height as a share of its parent's content box,
// as WidthRel does its width. An element with one does not sit on its row's
// baseline, whatever the alignment.
func (element Element[I, M, D, T]) HeightRel(share float32) Element[I, M, D, T] {
	element.requireCurrent().authorSize[axisY].share = m.Some(requireFinite("HeightRel", share))
	return element
}

// MinWidth sets the least the element is wide, in the screen's units, its
// padding included, rounded up and not below zero. Shrinking stops there. It
// beats MaxWidth and a smaller Width. MinWidthRel applies beside it.
//
// Without either the minimum is the larger of the visual's and what the
// children's minimums give with the gaps, with the padding, and no more than
// the width or the maximum.
func (element Element[I, M, D, T]) MinWidth(value float32) Element[I, M, D, T] {
	element.requireCurrent().authorMinimum[axisX].exact = m.Some(requireFinite("MinWidth", value))
	return element
}

// MinHeight sets the least the element is tall, in the screen's units, its
// padding included, rounded up and not below zero. Shrinking stops there. It
// beats MaxHeight and a smaller Height. MinHeightRel applies beside it.
//
// Without either the minimum is the larger of the visual's and what the
// children's minimums give with the gaps, with the padding, and no more than
// the height or the maximum. A visual whose height depends on its width has that
// height for its minimum. A horizontal's minimum holds what sits on its baseline,
// and a wrapping one's is the height of its lines.
func (element Element[I, M, D, T]) MinHeight(value float32) Element[I, M, D, T] {
	element.requireCurrent().authorMinimum[axisY].exact = m.Some(requireFinite("MinHeight", value))
	return element
}

// MaxWidth sets the most the element is wide, in the screen's units, its
// padding included, rounded up and not below zero. Neither Width, the visual,
// the children nor stretching take it past, and it beats the minimum the visual
// and the children give, while one set with MinWidth beats it. MaxWidthRel applies
// beside it, and without either there is no most, as with infinity. A grid with
// neither Columns nor Rows, and no width set, chooses its shape by the most it is
// wide as by a width.
func (element Element[I, M, D, T]) MaxWidth(value float32) Element[I, M, D, T] {
	element.requireCurrent().authorMaximum[axisX].exact = makeMaximum("MaxWidth", value)
	return element
}

// MaxHeight sets the most the element is tall, in the screen's units, its
// padding included, rounded up and not below zero. Neither Height, the visual,
// the children nor stretching take it past, and it beats the minimum the visual
// and the children give, while one set with MinHeight beats it. MaxHeightRel
// applies beside it, and without either there is no most, as with infinity. A
// ratio gives no width past the one it gives at this height, as
// PreserveAspectRatio says. A grid with neither Columns nor Rows does not choose
// its shape by it.
func (element Element[I, M, D, T]) MaxHeight(value float32) Element[I, M, D, T] {
	element.requireCurrent().authorMaximum[axisY].exact = makeMaximum("MaxHeight", value)
	return element
}

// MinWidthRel sets the least the element is wide as a share of its parent's
// content box, of its whole box where the element ignores layout, or of the
// screen for a root, rounded up, or along a line together with the line's other
// lengths, as WidthRel is. It applies beside MinWidth, the larger of the two
// winning, and beats a maximum as MinWidth does.
//
// It holds the element once the parent is sized. While the parent is sized it
// counts only where the parent's width is a number set on it: elsewhere the
// element sizes its parent as though it were not set. For a grid's child the
// share is of its cell, and never counts while the grid is sized.
func (element Element[I, M, D, T]) MinWidthRel(share float32) Element[I, M, D, T] {
	element.requireCurrent().authorMinimum[axisX].share = m.Some(requireFinite("MinWidthRel", share))
	return element
}

// MinHeightRel sets the least the element is tall as a share of its parent's
// content box, as MinWidthRel does the least it is wide.
func (element Element[I, M, D, T]) MinHeightRel(share float32) Element[I, M, D, T] {
	element.requireCurrent().authorMinimum[axisY].share = m.Some(requireFinite("MinHeightRel", share))
	return element
}

// MaxWidthRel sets the most the element is wide as a share of its parent's
// content box, of its whole box where the element ignores layout, or of the
// screen for a root, rounded as MinWidthRel's is. It applies beside MaxWidth, the
// smaller of the two winning, and an infinite share sets none.
//
// It holds the element once the parent is sized. While the parent is sized it
// counts only where the parent's width is a number set on it, so an element
// can widen a parent sized from its children past what it is itself then held
// to. For a grid's child the share is of its cell, and never counts while the
// grid is sized.
func (element Element[I, M, D, T]) MaxWidthRel(share float32) Element[I, M, D, T] {
	element.requireCurrent().authorMaximum[axisX].share = makeMaximum("MaxWidthRel", share)
	return element
}

// MaxHeightRel sets the most the element is tall as a share of its parent's
// content box, as MaxWidthRel does the most it is wide. A ratio gives no width
// past the one it gives at this height where the height the share is of is known
// before any width, as a root's is and one in a set height.
func (element Element[I, M, D, T]) MaxHeightRel(share float32) Element[I, M, D, T] {
	element.requireCurrent().authorMaximum[axisY].share = makeMaximum("MaxHeightRel", share)
	return element
}

// StretchX lets the element grow along the X axis into room its parent has to
// spare, never past its maximum. It is off unless set, and a weight of zero or
// less leaves it off.
//
// In a horizontal, the children that stretch split the spare room by their
// weights, each growing from the width it has, one its author set among them.
// In any other parent, and for a root, any weight above zero means on, as
// AlignStretch does: the element fills its parent's content box, its cell in a
// grid, or the screen, unless its author set a width, exact or a share, or an
// edge or a left pivot places it there. It does nothing for an element that
// ignores layout.
//
// Where the parent wraps, a horizontal's children split the spare room of their
// own line, and a vertical's child fills its column, as Wrap says.
func (element Element[I, M, D, T]) StretchX(weight float32) Element[I, M, D, T] {
	declared := element.requireCurrent()
	declared.stretchWeight[axisX] = requireFinite("StretchX", weight)
	declared.setsStretch[axisX] = true
	return element
}

// StretchY lets the element grow along the Y axis, as StretchX does along the X
// axis: a vertical's children split its spare room by their weights, and in any
// other parent a weight above zero fills it, or the element's cell in a grid,
// unless the author set a height or an edge or a top pivot places the element
// there. A horizontal's child with a weight above zero does not sit on its
// baseline. It does nothing for an element that ignores layout.
func (element Element[I, M, D, T]) StretchY(weight float32) Element[I, M, D, T] {
	declared := element.requireCurrent()
	declared.stretchWeight[axisY] = requireFinite("StretchY", weight)
	declared.setsStretch[axisY] = true
	return element
}

// ShrinkX sets how the element gives way along the X axis when its parent has
// too little room. Every element shrinks, with a weight of 1, unless set
// otherwise, one with a width set among them. A weight of zero or less keeps it
// at its width, which its parent may then not hold: its minimum, from which its
// parent's comes, stays what it was.
//
// A horizontal takes what its children are too wide by from the largest first,
// until it matches the next, and so on, none below its minimum; weights split
// only what is taken from equal ones. In any other parent, and for a root, the
// element is kept within its parent's content box, its cell in a grid, or the
// screen, down to its minimum. A width two opposite edges give is not shrunk,
// and it does nothing for an element that ignores layout.
//
// Where the parent wraps, a horizontal takes from the children of one line at a
// time, and a vertical's child is kept within its column, as Wrap says.
func (element Element[I, M, D, T]) ShrinkX(weight float32) Element[I, M, D, T] {
	declared := element.requireCurrent()
	declared.shrinkWeight[axisX] = requireFinite("ShrinkX", weight)
	declared.setsShrink[axisX] = true
	return element
}

// ShrinkY sets how the element gives way along the Y axis, as ShrinkX does
// along the X axis: a vertical takes what its children are too tall by from the
// largest first, and any other parent keeps the element within itself, a grid
// within its cell. A height two opposite edges give is not shrunk, and it does
// nothing for an element that ignores layout.
func (element Element[I, M, D, T]) ShrinkY(weight float32) Element[I, M, D, T] {
	declared := element.requireCurrent()
	declared.shrinkWeight[axisY] = requireFinite("ShrinkY", weight)
	declared.setsShrink[axisY] = true
	return element
}

// IgnoreChildrenSize keeps the element's children from giving it a size or a
// minimum, on both axes, so it is sized by what is set on it, its visual, its
// padding and its parent. The children are still laid out within it, and shrink
// to fit it where they can.
func (element Element[I, M, D, T]) IgnoreChildrenSize() Element[I, M, D, T] {
	element.requireCurrent().ignoresChildrenSize = true
	return element
}

// Padding sets the space between the element's box and its content on every
// side, in one to four values: one for all sides; top and bottom, then left and
// right; top, left and right, then bottom; or top, right, bottom and left. Any
// other number of values panics. A side's padding is rounded up to a whole
// pixel, and one below zero is zero, whichever call set it. A side's relative
// padding, as PaddingRel sets, replaces it where the element's size is known.
func (element Element[I, M, D, T]) Padding(values ...float32) Element[I, M, D, T] {
	declared := element.requireCurrent()
	top, right, bottom, left := spreadValuesOverSides("Padding", values)
	declared.padding[axisY][0].exact = m.Some(top)
	declared.padding[axisX][1].exact = m.Some(right)
	declared.padding[axisY][1].exact = m.Some(bottom)
	declared.padding[axisX][0].exact = m.Some(left)
	return element
}

// PaddingTop sets the padding of the top side alone, zero where below it.
func (element Element[I, M, D, T]) PaddingTop(value float32) Element[I, M, D, T] {
	element.requireCurrent().padding[axisY][0].exact = m.Some(requireFinite("PaddingTop", value))
	return element
}

// PaddingRight sets the padding of the right side alone, zero where below it.
func (element Element[I, M, D, T]) PaddingRight(value float32) Element[I, M, D, T] {
	element.requireCurrent().padding[axisX][1].exact = m.Some(requireFinite("PaddingRight", value))
	return element
}

// PaddingBottom sets the padding of the bottom side alone, zero where below it.
func (element Element[I, M, D, T]) PaddingBottom(value float32) Element[I, M, D, T] {
	element.requireCurrent().padding[axisY][1].exact = m.Some(requireFinite("PaddingBottom", value))
	return element
}

// PaddingLeft sets the padding of the left side alone, zero where below it.
func (element Element[I, M, D, T]) PaddingLeft(value float32) Element[I, M, D, T] {
	element.requireCurrent().padding[axisX][0].exact = m.Some(requireFinite("PaddingLeft", value))
	return element
}

// PaddingRel sets the padding of every side as a share of the element's own
// whole box, the left and right of its width and the top and bottom of its
// height, in one to four values in the order Padding takes them.
//
// It replaces the padding wherever that width or height is known: once it is
// final, and before where it is set, is a share of a set one, is a height
// PreserveAspectRatio counts as known, or is the length a ratio finds. Elsewhere,
// as while the element is sized from what it holds, it is the exact padding that
// counts, zero where none is set, and a share then leaves the content less room,
// or more, than the element was sized for.
func (element Element[I, M, D, T]) PaddingRel(shares ...float32) Element[I, M, D, T] {
	declared := element.requireCurrent()
	top, right, bottom, left := spreadValuesOverSides("PaddingRel", shares)
	declared.padding[axisY][0].share = m.Some(top)
	declared.padding[axisX][1].share = m.Some(right)
	declared.padding[axisY][1].share = m.Some(bottom)
	declared.padding[axisX][0].share = m.Some(left)
	return element
}

// PaddingTopRel sets the padding of the top side alone as a share of the
// element's height, as PaddingRel does every side.
func (element Element[I, M, D, T]) PaddingTopRel(share float32) Element[I, M, D, T] {
	element.requireCurrent().padding[axisY][0].share = m.Some(requireFinite("PaddingTopRel", share))
	return element
}

// PaddingRightRel sets the padding of the right side alone as a share of the
// element's width.
func (element Element[I, M, D, T]) PaddingRightRel(share float32) Element[I, M, D, T] {
	element.requireCurrent().padding[axisX][1].share = m.Some(requireFinite("PaddingRightRel", share))
	return element
}

// PaddingBottomRel sets the padding of the bottom side alone as a share of the
// element's height.
func (element Element[I, M, D, T]) PaddingBottomRel(share float32) Element[I, M, D, T] {
	element.requireCurrent().padding[axisY][1].share = m.Some(requireFinite("PaddingBottomRel", share))
	return element
}

// PaddingLeftRel sets the padding of the left side alone as a share of the
// element's width.
func (element Element[I, M, D, T]) PaddingLeftRel(share float32) Element[I, M, D, T] {
	element.requireCurrent().padding[axisX][0].share = m.Some(requireFinite("PaddingLeftRel", share))
	return element
}

// GapX sets the room a horizontal element leaves between one child and the
// next, and a grid between one column and the next, rounded up to a whole
// pixel. It may be negative. GapXRel replaces it where the element's width is
// known. A wrapping vertical leaves it between its columns.
func (element Element[I, M, D, T]) GapX(value float32) Element[I, M, D, T] {
	element.requireCurrent().gap[axisX].exact = m.Some(requireFinite("GapX", value))
	return element
}

// GapY sets the room a vertical element leaves between one child and the next,
// and a grid between one row and the next, rounded up to a whole pixel. It may
// be negative. GapYRel replaces it where the element's height is known. A wrapping
// horizontal leaves it between its lines.
func (element Element[I, M, D, T]) GapY(value float32) Element[I, M, D, T] {
	element.requireCurrent().gap[axisY].exact = m.Some(requireFinite("GapY", value))
	return element
}

// GapXRel sets that room as a share of the width of the element's content box,
// rounded up. It may be negative.
//
// It replaces the gap wherever that box is known, which is where PaddingRel's
// shares count. Elsewhere, as while the element is sized from what it holds, it is
// the exact gap that counts, zero where none is set.
func (element Element[I, M, D, T]) GapXRel(share float32) Element[I, M, D, T] {
	element.requireCurrent().gap[axisX].share = m.Some(requireFinite("GapXRel", share))
	return element
}

// GapYRel sets the room between one child and the next of a vertical element,
// or between a grid's rows, as a share of the height of its content box, as
// GapXRel does along X.
func (element Element[I, M, D, T]) GapYRel(share float32) Element[I, M, D, T] {
	element.requireCurrent().gap[axisY].share = m.Some(requireFinite("GapYRel", share))
	return element
}

// Layout changes how the element places its children, whatever declared it: it
// lays out as one declared by Tree.Horizontal, Vertical or Grid does, or, with
// LayoutNone, by Overlay. The last call holds. An unknown layout panics.
//
// All else set on the element stays as it is, and what does nothing under one
// layout, as Wrap on a grid or Columns on a horizontal, counts again under one it
// is for. Called after LayOut, it holds from the next.
func (element Element[I, M, D, T]) Layout(layout Layout) Element[I, M, D, T] {
	declared := element.requireCurrent()
	layout.requireKnown()
	declared.layout = layout
	return element
}

// Wrap makes a horizontal or vertical element break its children into lines,
// each as many of them as fit along it with their gaps, and one at least. It
// does nothing for any other element, a grid among them.
//
// Along the element each line stretches, shrinks and aligns its own children.
// Across it, each is a room of its own, as long as the longest in it, even where
// it is the only one: stretching and AlignStretch fill that, AlignX or AlignY
// and the element's alignment place a child in it, and shrinking keeps a child
// within it. A share a child takes stays one of the element's content box. The
// lines lie one after another from the start, the gap across between them: GapY
// for a horizontal and GapX for a vertical.
//
// A horizontal is sized as one line for its parent, then breaks at the width it
// gets and grows taller, and can be as narrow as its widest child. Its lines are
// never made shorter, so they are its least height, and under a height set too
// small for them they stick out.
//
// A vertical breaks into columns only where its height is set: by Height, or by
// HeightRel of a size that is itself set, as the screen's is and a grid's cell
// is not, within the minimum and maximum set. A height two edges or stretching
// give does not count, nor does a maximum alone, and it then lays out as it
// would without Wrap. Its columns are broken before any width is known, by the
// heights its children would have with nothing wrapped and at the height set,
// and not again: a text that narrows and grows taller, or a vertical its parent
// makes shorter, can leave a column running past the bottom. Columns too wide
// together narrow, each by its room above its minimum.
func (element Element[I, M, D, T]) Wrap() Element[I, M, D, T] {
	element.requireCurrent().wraps = true
	return element
}

// Columns gives a grid count columns, which its children fill row by row, in as
// many rows as they take. With Rows set too it has that many of each, filled row
// by row, and a child past them has no cell: it is not laid out, so nothing
// draws or clicks it. A count below one is one, and one past 10000 panics. It
// does nothing on an element that is no grid.
func (element Element[I, M, D, T]) Columns(count int) Element[I, M, D, T] {
	element.requireCurrent().authorStripCount[axisX] = requireStripCount("Columns", count)
	return element
}

// Rows gives a grid count rows, which its children fill column by column, in as
// many columns as they take, or, with Columns set too, as Columns says. A count
// below one is one, and one past 10000 panics. It does nothing on an element that
// is no grid.
func (element Element[I, M, D, T]) Rows(count int) Element[I, M, D, T] {
	element.requireCurrent().authorStripCount[axisY] = requireStripCount("Rows", count)
	return element
}

// Left places the element's left side value in from the left side of its
// parent's content box, or of the screen for a root, rounded up. It may be
// negative.
//
// Edges place a root, a child of an overlay or of any element that is neither a
// horizontal, a vertical nor a grid, and, against the parent's whole box, a
// child that ignores layout. On any other child of one of those three they do
// nothing.
//
// An edge decides its axis: alignment does not place the element there, and
// StretchX does nothing. One edge never narrows the element, which keeps the
// width it would have, shrunk into its parent as ShrinkX says but not by the
// edge, so it can stick out. Two opposite edges, Left and Right, give it the
// width between them, within its minimum and maximum, unless a width is set,
// which the left edge then places.
//
// A parent sized from its children counts the exact edges around the element's
// width, a negative one as none.
func (element Element[I, M, D, T]) Left(value float32) Element[I, M, D, T] {
	element.requireCurrent().placement[axisX].edge[0].exact = m.Some(requireFinite("Left", value))
	return element
}

// Right places the element's right side value in from the right side of its
// parent, as Left does its left side. With Left set too it gives the width;
// where a width is set as well, Left places the element and Right does nothing.
func (element Element[I, M, D, T]) Right(value float32) Element[I, M, D, T] {
	element.requireCurrent().placement[axisX].edge[1].exact = m.Some(requireFinite("Right", value))
	return element
}

// Top places the element's top side value down from the top of its parent, as
// Left does along the X axis, with StretchY doing nothing beside it.
func (element Element[I, M, D, T]) Top(value float32) Element[I, M, D, T] {
	element.requireCurrent().placement[axisY].edge[0].exact = m.Some(requireFinite("Top", value))
	return element
}

// Bottom places the element's bottom side value up from the bottom of its
// parent. With Top set too it gives the height, as Left and Right do the width.
func (element Element[I, M, D, T]) Bottom(value float32) Element[I, M, D, T] {
	element.requireCurrent().placement[axisY].edge[1].exact = m.Some(requireFinite("Bottom", value))
	return element
}

// LeftRel sets the left edge as a share of the width of the parent's content
// box, of its whole box for an element that ignores layout, or of the screen for
// a root, rounded up. It may be negative.
//
// It replaces the edge Left sets once the parent is sized: while the parent is
// sized it is the exact edge that counts, zero where none is set. Two opposite
// relative edges, as Fill sets, give the parent nothing along their axis but the
// minimum set on the element, unless a size is set there.
func (element Element[I, M, D, T]) LeftRel(share float32) Element[I, M, D, T] {
	element.requireCurrent().placement[axisX].edge[0].share = m.Some(requireFinite("LeftRel", share))
	return element
}

// RightRel sets the right edge as a share of the parent's width, as LeftRel does
// the left one.
func (element Element[I, M, D, T]) RightRel(share float32) Element[I, M, D, T] {
	element.requireCurrent().placement[axisX].edge[1].share = m.Some(requireFinite("RightRel", share))
	return element
}

// TopRel sets the top edge as a share of the parent's height, as LeftRel does
// along the X axis.
func (element Element[I, M, D, T]) TopRel(share float32) Element[I, M, D, T] {
	element.requireCurrent().placement[axisY].edge[0].share = m.Some(requireFinite("TopRel", share))
	return element
}

// BottomRel sets the bottom edge as a share of the parent's height.
func (element Element[I, M, D, T]) BottomRel(share float32) Element[I, M, D, T] {
	element.requireCurrent().placement[axisY].edge[1].share = m.Some(requireFinite("BottomRel", share))
	return element
}

// PivotLeft sets the point of the element that its left edge places, value in
// from its left side, rounded up, one below zero being zero: Left(20) with
// PivotLeft(5) puts the left side 15 in.
//
// With no edge along the X axis it still places the element, its left side value
// left of the parent's, so that alignment does not and StretchX does nothing.
// Beside a Right edge alone it does nothing. With Left and Right both, each
// pivot lies at its edge, so the width is the room between them and the two
// pivots. A pivot counts nothing in a parent's size, and, as an edge, does
// nothing on a child of a horizontal, vertical or grid that does not ignore
// layout.
func (element Element[I, M, D, T]) PivotLeft(value float32) Element[I, M, D, T] {
	element.requireCurrent().placement[axisX].pivot[0].exact = m.Some(requireFinite("PivotLeft", value))
	return element
}

// PivotRight sets the point of the element that its right edge places, value in
// from its right side: Right(20) with PivotRight(5) puts the right side 15 in.
// It does nothing without a Right edge.
func (element Element[I, M, D, T]) PivotRight(value float32) Element[I, M, D, T] {
	element.requireCurrent().placement[axisX].pivot[1].exact = m.Some(requireFinite("PivotRight", value))
	return element
}

// PivotTop sets the point of the element that its top edge places, value down
// from its top, as PivotLeft does along the X axis, placing it with no edge too.
func (element Element[I, M, D, T]) PivotTop(value float32) Element[I, M, D, T] {
	element.requireCurrent().placement[axisY].pivot[0].exact = m.Some(requireFinite("PivotTop", value))
	return element
}

// PivotBottom sets the point of the element that its bottom edge places, value
// up from its bottom. It does nothing without a Bottom edge.
func (element Element[I, M, D, T]) PivotBottom(value float32) Element[I, M, D, T] {
	element.requireCurrent().placement[axisY].pivot[1].exact = m.Some(requireFinite("PivotBottom", value))
	return element
}

// PivotLeftRel sets the left pivot as a share of the element's own width, in
// place of the one PivotLeft sets. A place it gives is rounded down, so
// LeftRel(0.5) with PivotLeftRel(0.5) centres the element on its parent as
// AlignCenter does. Between Left and Right, relative pivots adding up to 1 or
// more leave the element no width but its minimum.
func (element Element[I, M, D, T]) PivotLeftRel(share float32) Element[I, M, D, T] {
	element.requireCurrent().placement[axisX].pivot[0].share = m.Some(requireFinite("PivotLeftRel", share))
	return element
}

// PivotRightRel sets the right pivot as a share of the element's own width, as
// PivotLeftRel does the left one.
func (element Element[I, M, D, T]) PivotRightRel(share float32) Element[I, M, D, T] {
	element.requireCurrent().placement[axisX].pivot[1].share = m.Some(requireFinite("PivotRightRel", share))
	return element
}

// PivotTopRel sets the top pivot as a share of the element's own height.
func (element Element[I, M, D, T]) PivotTopRel(share float32) Element[I, M, D, T] {
	element.requireCurrent().placement[axisY].pivot[0].share = m.Some(requireFinite("PivotTopRel", share))
	return element
}

// PivotBottomRel sets the bottom pivot as a share of the element's own height.
func (element Element[I, M, D, T]) PivotBottomRel(share float32) Element[I, M, D, T] {
	element.requireCurrent().placement[axisY].pivot[1].share = m.Some(requireFinite("PivotBottomRel", share))
	return element
}

// Fill sets all four relative edges to zero, as LeftRel(0), RightRel(0),
// TopRel(0) and BottomRel(0) do, so the element covers its parent's content box,
// the parent's whole box where it ignores layout, or the screen for a root. On
// an axis with a size set it keeps that size. It does nothing on a child of a
// horizontal, vertical or grid that does not ignore layout.
//
// A parent sized from its children takes nothing from a filling child but the
// minimum set on it: use WidthRel(1) and HeightRel(1) for a child whose content
// is to size its parent.
func (element Element[I, M, D, T]) Fill() Element[I, M, D, T] {
	return element.LeftRel(0).RightRel(0).TopRel(0).BottomRel(0)
}

// IgnoreLayout takes the element out of its parent's layout: it takes no place
// among its siblings and no gap, and gives the parent no size and no minimum. It
// is placed against the parent's whole box, padding included, by its edges, and
// along an axis with none by its alignment, there being no main axis for it.
// Centring and the end hold even where it is larger than that box, so a tooltip
// wider than its button can stay centred on it, sticking out on both sides.
// Every share it takes of its parent is of that whole box.
//
// Neither its parent nor, for a root, the screen stretches or shrinks it:
// StretchX, StretchY, ShrinkX, ShrinkY and AlignStretch do nothing for it, and
// Fill or two opposite edges are what give it that size.
//
// It sits on no baseline of its parent's, AlignBaseline centring it, and gives
// its parent none.
func (element Element[I, M, D, T]) IgnoreLayout() Element[I, M, D, T] {
	element.requireCurrent().ignoresLayout = true
	return element
}

// Layer puts the element, and everything inside it that sets no layer of its
// own, offset layers above the layer its root was added on, below it where
// offset is negative. It counts from the root's layer however deep the element
// lies, not from its parent's. It orders what is drawn, and nothing of layout:
// a higher layer lies over a lower one, and within a layer an element later in
// the tree over an earlier one. LayOut panics where the layer it comes to is past
// what an int32 holds.
func (element Element[I, M, D, T]) Layer(offset int32) Element[I, M, D, T] {
	element.requireCurrent().layerOffset = m.Some(offset)
	return element
}

// Material sets what pictures and fills are painted by in the element and everything
// inside it, but for what sets one of its own: the tree hands it to the visuals, and
// knows nothing of it. The zero T set on an element takes back one set around it. A
// floating element takes its anchor's, as any child its parent's.
func (element Element[I, M, D, T]) Material(material T) Element[I, M, D, T] {
	declared := element.requireCurrent()
	declared.material = material
	declared.setsMaterial = true
	return element
}

// TextMaterial sets what text is painted by in the element and everything inside it,
// as Material does what pictures and fills are.
func (element Element[I, M, D, T]) TextMaterial(material T) Element[I, M, D, T] {
	declared := element.requireCurrent()
	declared.textMaterial = material
	declared.setsTextMaterial = true
	return element
}

// IgnoreClip frees the element of the clips of the elements around it: it is
// cut to the screen alone, wherever it sticks out of them. What is inside it is
// cut to it again.
func (element Element[I, M, D, T]) IgnoreClip() Element[I, M, D, T] {
	element.requireCurrent().ignoresClip = true
	return element
}

// IgnoreHitTest lets the pointer through the element to what lies beneath, whether it
// has an ID or not, and through what is inside it that has no ID, up to it, as a
// tooltip's. One inside it with an ID still takes the pointer, with what it holds.
//
// Every other element takes the pointer, drawn or not: a container that covers the
// screen to lay out what is in it, as a HUD's does, keeps it from everything beneath,
// the game's own world included, unless it ignores hit tests. Then so do the panels
// inside it that have no ID, and one that must keep the pointer takes an ID.
func (element Element[I, M, D, T]) IgnoreHitTest() Element[I, M, D, T] {
	element.requireCurrent().ignoresHitTest = true
	return element
}

// Draggable has a button held on the element drag it, once the pointer is further from
// where the button was pressed than Interface.SetDragThreshold says, by any button. An
// Interface then tells of the drag until the release, which is no click. What is inside it
// with an ID holds its own buttons, and drags nothing unless it is draggable itself.
//
// Whether a button drags is settled as it is pressed, so a drag goes on, as a hold does,
// where the element is not declared again.
//
// What is under the pointer is the drag's drop target, so an element declared under the
// pointer to show what is dragged goes with IgnoreHitTest.
func (element Element[I, M, D, T]) Draggable() Element[I, M, D, T] {
	element.requireCurrent().isDraggable = true
	return element
}

// Cursor sets the pointer's shape over the element and over everything inside it, up to
// what has a Cursor of its own: a floating element takes its anchor's, as any child its
// parent's. It counts whether the element has an ID or not, and whether it is disabled or
// not, but one that lets the pointer through gives it none. An unknown shape panics.
//
// An element that holds a button gives the pointer its shape wherever the pointer is, as
// Interface.SettleVisualStates says.
func (element Element[I, M, D, T]) Cursor(shape CursorShape) Element[I, M, D, T] {
	declared := element.requireCurrent()
	shape.requireKnown()
	declared.cursor = m.Some(shape)
	return element
}

// Focusable lets the element have its window's focus, where it has an ID: navigation moves
// onto it, and a click on it where something has focus, unless it is disabled, and
// FocusRequest puts it there. Without an ID it does nothing.
func (element Element[I, M, D, T]) Focusable() Element[I, M, D, T] {
	element.requireCurrent().isFocusable = true
	return element
}

// FocusUp names the element focus moves to from this one, when the player moves it up, in
// place of the nearest that way, as the three after it do for the other directions. Where
// no element with id can be moved to in the window, as a disabled one, the nearest is after
// all, and the element's own ID keeps focus where it is.
func (element Element[I, M, D, T]) FocusUp(id I) Element[I, M, D, T] {
	return element.setFocusNeighbor(NavigationUp, id)
}

// FocusDown is FocusUp for down.
func (element Element[I, M, D, T]) FocusDown(id I) Element[I, M, D, T] {
	return element.setFocusNeighbor(NavigationDown, id)
}

// FocusLeft is FocusUp for left.
func (element Element[I, M, D, T]) FocusLeft(id I) Element[I, M, D, T] {
	return element.setFocusNeighbor(NavigationLeft, id)
}

// FocusRight is FocusUp for right.
func (element Element[I, M, D, T]) FocusRight(id I) Element[I, M, D, T] {
	return element.setFocusNeighbor(NavigationRight, id)
}

// AdjustableX has the element, while it has focus, take the directions along the X axis for
// itself, as a slider does: NavigationLeft and NavigationRight, and each repeat of them, then
// tell InteractionAdjust of it, with the direction, and move focus nowhere, not even to a
// neighbor named for them. While it is disabled they move focus. It does not make the element
// focusable, which Focusable does.
func (element Element[I, M, D, T]) AdjustableX() Element[I, M, D, T] {
	element.requireCurrent().adjustedAxes |= axisFlagX
	return element
}

// AdjustableY is AdjustableX for the Y axis, with NavigationUp and NavigationDown.
func (element Element[I, M, D, T]) AdjustableY() Element[I, M, D, T] {
	element.requireCurrent().adjustedAxes |= axisFlagY
	return element
}

// KeepFocusInside has the element keep its window's focus inside it while it is declared, as
// a dialog does. It needs an ID: one without keeps nothing and is reported, as
// ErrFocusKeeperWithoutID.
//
// As it appears, focus moves to the first element inside it that navigation can move onto, or
// to the one marked FocusFirst, and where there is none the element counts as focused itself,
// until there is one. Navigation then moves focus inside it alone, and a click outside it
// takes none. Once the element goes, what had focus before has it again, nothing included, or
// what a FocusRequest asked for outside it meanwhile. NavigationDismiss tells
// InteractionDismiss of it, unless it is disabled.
//
// Of two in a window the one that appeared later is the innermost, which focus is kept
// inside, and of those that appear at once the later in the trees; but one inside another
// always is, whenever the outer one appeared. It does not keep the pointer inside: what is
// to block that takes it, as any element under the pointer does.
func (element Element[I, M, D, T]) KeepFocusInside() Element[I, M, D, T] {
	element.requireCurrent().keepsFocusInside = true
	return element
}

// FocusFirst has the element take focus first of those inside one that keeps focus inside, as
// that one appears, in place of the first of them. It does nothing for one that navigation
// cannot move onto, as one that is not focusable or is disabled, and of several marked the
// first in the tree takes it.
func (element Element[I, M, D, T]) FocusFirst() Element[I, M, D, T] {
	element.requireCurrent().isFocusedFirst = true
	return element
}

// WithFloating hangs floating on anchor, as a tooltip, a dropdown or a badge
// hangs, and answers anchor, so the anchor stays where it was declared, as it
// was. floating becomes the anchor's next child, with IgnoreLayout and
// IgnoreClip: it takes no place among the anchor's children and gives the anchor
// no size, it is placed against the anchor's whole box by its edges and
// alignment, it shows past the anchor, and it takes none of the anchor's visual
// states. floating takes its one place, as any
// child does, and the zero Element panics, as it does under the two setters: to
// hang nothing, make no call.
//
// It lies over what the anchor holds by then, and under children the anchor is
// given afterwards: Layer lifts it over what lies around.
func WithFloating[I comparable, M, D, T any](
	anchor, floating Element[I, M, D, T],
) Element[I, M, D, T] {
	declared := floating.requireCurrent()
	declared.ignoresLayout = true
	declared.ignoresClip = true
	declared.isFloating = true
	return anchor.Children(floating)
}

// StayOnScreen slides the element back onto the screen once it is placed,
// without resizing it, and what it holds with it: inside the safe area, unless its
// root is CoverScreen. One longer than that room on an axis lies at the room's
// start there and runs past its end. It is IgnoreLayout too, so that no sibling is
// placed by where the element was before it was slid: nothing stretches or
// shrinks it. It is no IgnoreClip: what is slid is still cut by what holds it.
func (element Element[I, M, D, T]) StayOnScreen() Element[I, M, D, T] {
	declared := element.requireCurrent()
	declared.ignoresLayout = true
	declared.staysOnScreen = true
	return element
}

// CoverScreen has the element, as a root, laid out against the whole screen, in
// place of the safe area Tree.SetSafeArea gives, as a background or a picture that
// reaches the screen's edges is. A child is placed by its parent, so on one it does
// nothing.
func (element Element[I, M, D, T]) CoverScreen() Element[I, M, D, T] {
	element.requireCurrent().coversScreen = true
	return element
}

// AlignX sets where the element sits along the X axis in the room its parent
// has to spare there, in place of the parent's ChildrenAlignmentX: across a
// vertical, in an overlay or a grid's cell, and on the screen for a root. Along
// a horizontal it is ignored, the horizontal's own alignment spreading the whole
// line. For an element that ignores layout it applies in any parent, in the
// parent's whole box, even one smaller than the element, and AlignStretch does
// nothing there. Where an edge or a left pivot places the element, it is ignored.
// An unknown alignment panics.
//
// In a wrapping vertical it places the element within its column.
func (element Element[I, M, D, T]) AlignX(alignment Alignment) Element[I, M, D, T] {
	declared := element.requireCurrent()
	alignment.requireKnown()
	declared.alignment[axisX] = m.Some(alignment)
	return element
}

// AlignY sets where the element sits along the Y axis, as AlignX does along the
// X axis: it is ignored along a vertical, except for an element that ignores
// layout.
func (element Element[I, M, D, T]) AlignY(alignment Alignment) Element[I, M, D, T] {
	declared := element.requireCurrent()
	alignment.requireKnown()
	declared.alignment[axisY] = m.Some(alignment)
	return element
}

// ChildrenAlignmentX sets where the element's children sit along the X axis in
// the room it has to spare, AlignStart unless set. A horizontal spreads its
// whole line by it, and any other element aligns each child by it, one with an
// AlignX of its own aside, or placed by an edge or a left pivot. A grid aligns
// each child in that child's cell. A child that ignores layout is aligned by it
// on its own, whatever the element, and even where the child is the larger of
// the two. An unknown alignment panics.
//
// A wrapping horizontal spreads each of its lines by it, and a wrapping vertical
// aligns each child by it within the child's column.
func (element Element[I, M, D, T]) ChildrenAlignmentX(alignment Alignment) Element[I, M, D, T] {
	declared := element.requireCurrent()
	alignment.requireKnown()
	declared.childrenAlignment[axisX] = m.Some(alignment)
	return element
}

// ChildrenAlignmentY sets where the element's children sit along the Y axis, as
// ChildrenAlignmentX does along the X axis: a vertical spreads its whole line
// by it.
func (element Element[I, M, D, T]) ChildrenAlignmentY(alignment Alignment) Element[I, M, D, T] {
	declared := element.requireCurrent()
	alignment.requireKnown()
	declared.childrenAlignment[axisY] = m.Some(alignment)
	return element
}

// ScrollX makes the element a scroll area along the X axis: what it holds is never shrunk to
// fit it there, and where that is wider than it, is moved sideways through it. It needs an ID,
// by which its position is kept, and moved by Tree.ScrollTo and Tree.ScrollIntoView; one
// without stays at its start and is reported.
//
// Along the axis it sizes its parent by its content as any element does, so it grows with
// that, up to its maximum, and it shrinks to nothing, whatever its content's minimum, unless
// a minimum is set on it. Its content box as it lies in it, its visible box, is the room of
// what it holds, as of any element: a child's share is of it, edges count from it, alignment
// and stretching go by it, Wrap breaks its lines by it and a grid that chooses its shape goes
// by it. What is larger than it runs past its end.
//
// What lies in the content box is moved: the children, and what its visual draws there, such
// as a label's text or an image's picture. What a visual draws on the whole box, as a colour
// panel does, stays, and so does a child that ignores layout, which is no part of the content
// either. What is moved is cut to the element's whole rectangle, so it shows over the padding.
// The content reaches as far as its children do, and as what its visual asks for, unless
// IgnoreVisualSize drops that.
//
// The player moves it by the wheel and by navigation, by a drag where DragScroll has it, and by a
// scrollbar, as Interface.ApplyInput says, unless it is disabled, when only the game does. One that has focus,
// with nothing inside that focus could move onto, is scrolled by the directions, a notch of the
// wheel at a time, until its end.
func (element Element[I, M, D, T]) ScrollX() Element[I, M, D, T] {
	return element.scroll(axisFlagX)
}

// ScrollY makes the element a scroll area along the Y axis, as ScrollX does along the X axis:
// a list of ScrollY and MaxHeight is as tall as what is in it up to that, and then scrolls.
func (element Element[I, M, D, T]) ScrollY() Element[I, M, D, T] {
	return element.scroll(axisFlagY)
}

// DragScroll has the left button drag what the element scrolls, pressed anywhere on it, along
// the axes ScrollX and ScrollY scroll it, as on a touch screen. Without them it does nothing.
//
// The drag begins once the pointer is further along one of them from where the button was
// pressed than Interface.SetDragThreshold says. What holds the button then, the element itself
// included, ends with InteractionCancel, and nothing else tells of the drag. What is Draggable
// keeps the button it holds, and alone is dragged, and a text field keeps it, and selects. Of
// elements of DragScroll inside each other, the innermost whose content can still move that way is
// dragged, and no other till the release: the axis the pointer moved further along is tried before
// the other.
//
// Released as it moves, the content coasts: it slows down to a stop over the time
// Interface.SetScrollCoast says, and stops at once at an end. Any button pressed on it meanwhile
// stops it, and tells of nothing.
func (element Element[I, M, D, T]) DragScroll() Element[I, M, D, T] {
	element.requireCurrent().scrollsByDrag = true
	return element
}

// ScrollbarX gives the element a scrollbar along the X axis, made of track and thumb, elements like
// any other. It lies over the element's content, at its bottom, and shows only while there is
// something to scroll, sizing nothing: padding at the bottom makes it a gutter. It does not have the
// element scroll, which ScrollX does.
//
// track reaches from the element's left to its right, and is as high as Height sets it, as a share
// of the element's whole box too, or else as its visual and its children are. Beside ScrollbarY's,
// each stops short of the other. thumb lies in track's content box and fills that across, unless a
// height is set on it. It is as much of track's length as shows of the content, up to its maximum
// width, and no shorter than its minimum width or, where none is set on it, than track is high and
// its visual and children let it be. Nothing else set on them says where they lie or how long they
// are: a width, an edge, an alignment and a ratio do nothing. Both are IgnoreLayout.
//
// What the left button does on them scrolls the element, unless it is disabled: held on thumb, it
// moves the content in proportion, from the first movement on, and on track it brings thumb's
// middle to the pointer and goes on so. What they hold is told of by the element's ID, with their
// Part, and nothing else tells of the scrolling. They look hovered and pressed by the pointer on
// them alone, thumb as its track does too, and take the element's other states.
//
// Each takes its one place, as a child does. The zero Element panics, as do one with an ID, which
// the parts take from the element, and a second scrollbar along the axis.
func (element Element[I, M, D, T]) ScrollbarX(track, thumb Element[I, M, D, T]) Element[I, M, D, T] {
	return element.setScrollbar("ScrollbarX", axisX, track, thumb)
}

// ScrollbarY gives the element a scrollbar along the Y axis, at its right, as ScrollbarX does along
// the X axis.
func (element Element[I, M, D, T]) ScrollbarY(track, thumb Element[I, M, D, T]) Element[I, M, D, T] {
	return element.setScrollbar("ScrollbarY", axisY, track, thumb)
}

// requireStripCount answers the columns or rows a grid has where call was given
// count, one for a count below it, panicking past maximumStripCount.
func requireStripCount(call string, count int) int32 {
	if count > maximumStripCount {
		panic(fmt.Sprintf("ui: %s cannot be %d: %d is the most", call, count, maximumStripCount))
	}
	return int32(max(count, 1))
}

// requireFinite answers value, which call was given, panicking where it is
// infinite or NaN. It calls nothing, so that the setters are inlined.
func requireFinite(call string, value float32) float32 {
	// Any other number times zero is zero. Not value-value: arm64 fuses an
	// inlined product into that subtraction, leaving its rounding error.
	if value*0 != 0 {
		panic("ui: " + call + " was given a number that is infinite or NaN")
	}
	return value
}

// makeMaximum answers the maximum call was given, none where it is infinite,
// panicking where it is infinite below zero or NaN.
func makeMaximum(call string, maximum float32) m.Maybe[float32] {
	if maximum > math.MaxFloat32 {
		return m.Maybe[float32]{}
	}
	return m.Some(requireFinite(call, maximum))
}

// spreadValuesOverSides answers the padding of each side from the one to four
// values call was given, panicking for any other number of them, and for one that
// is infinite or NaN.
func spreadValuesOverSides(call string, values []float32) (top, right, bottom, left float32) {
	if len(values) < 1 || len(values) > 4 {
		panic(fmt.Sprintf("ui: %s takes one to four values, given %d", call, len(values)))
	}
	for _, value := range values {
		requireFinite(call, value)
	}
	top = values[0]
	right = top
	if len(values) > 1 {
		right = values[1]
	}
	bottom = top
	if len(values) > 2 {
		bottom = values[2]
	}
	left = right
	if len(values) > 3 {
		left = values[3]
	}
	return top, right, bottom, left
}

// requireCurrent answers the element the reference names, panicking for the
// zero Element and for one from before its tree's last Reset or EndDeclaration.
func (element Element[I, M, D, T]) requireCurrent() *declaredElement[I, M, D, T] {
	if element.declared == nil {
		panic("ui: a setter was called on the zero Element, which names none: make one with Tree.NewElement")
	}
	if element.declarationNumber != element.declared.tree.declarationNumber {
		panic("ui: an Element from before its tree's last Reset or EndDeclaration was used")
	}
	return element.declared
}

// scroll makes the element one that scrolls along axes too.
func (element Element[I, M, D, T]) scroll(axes axisFlags) Element[I, M, D, T] {
	declared := element.requireCurrent()
	declared.addScrollArea()
	declared.scrolledAxes |= axes
	return element
}

// setScrollbar gives the element the scrollbar along axis that call was given track and thumb for.
func (element Element[I, M, D, T]) setScrollbar(call string, axis axis, track, thumb Element[I, M, D, T]) Element[I, M, D, T] {
	declared := element.requireCurrent()
	for _, part := range [2]Element[I, M, D, T]{track, thumb} {
		if part.requireCurrent().id.Present() {
			panic("ui: " + call + " was given a track or a thumb with an ID: it goes by the scroll area's")
		}
	}
	declared.addScrollArea()
	scrollbar := &declared.scrollArea().scrollbars[axis]
	if scrollbar.track != nil {
		panic("ui: " + call + " was called twice on one element")
	}
	scrollbar.track = declared.tree.attach(track, declared)
	declared.addPart(scrollbar.track, trackParts[axis])
	scrollbar.thumb = declared.tree.attach(thumb, scrollbar.track)
	scrollbar.track.addPart(scrollbar.thumb, thumbParts[axis])
	return element
}

// setFocusNeighbor names the element focus moves to from this one in direction.
func (element Element[I, M, D, T]) setFocusNeighbor(direction NavigationAction, id I) Element[I, M, D, T] {
	declared := element.requireCurrent()
	if declared.focusNeighbors == nil {
		declared.focusNeighbors = declared.tree.focusNeighbors.take()
	}
	declared.focusNeighbors[direction] = m.Some(id)
	return element
}

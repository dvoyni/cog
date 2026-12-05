// Package ui is the layout engine of Cog's user interface. It knows no plugin
// and imports only libs/m: plugins/ui is what binds it to cog, and the design
// of both is plugins/ui/docs/design.md.
//
// A caller declares elements through a Tree's constructors, adds the outermost
// ones to it as roots, lays it out on a screen and reads where each element
// landed by its ID. Reset takes the elements back for the next declaration:
//
//	type GameID int
//
//	const closeID GameID = 1
//
//	tree := ui.NewTree[GameID, *Measurer, *Drawer, Material](0)
//
//	tree.Reset()
//	header := tree.Horizontal(
//		tree.Spacer(),
//		tree.NewElement().ID(closeID).Width(24).Height(24),
//	).StretchX(1)
//	tree.Add(0, tree.Vertical(
//		header,
//		tree.NewElement().Height(200).StretchX(1),
//	).Width(300).Padding(8).GapY(4))
//	tree.LayOut(m.Rect{Width: 800, Height: 600}, measurer)
//	rect, found := tree.Rect(closeID) // {X: 268, Y: 8, Width: 24, Height: 24}
//	tree.Draw(measurer, func(element ui.DrawnElement[*Measurer, Material]) (*Drawer, bool) {
//		return drawer.On(element.Layer, element.Clip), true
//	})
//
// A caller that draws one declaration while it makes the next keeps two trees, used
// in turn, and ends each declaration, once laid out, with EndDeclaration.
//
// An Element is a reference: a setter changes the element it is called on. An
// element has one parent and lives until its tree's next EndDeclaration or Reset,
// and giving it a second one, or using it after, panics. So does giving a setter a
// number that is infinite or NaN, but that an infinite maximum is none.
//
// An element with no set size takes its children's, within its minimum and
// maximum. Room a parent has to spare goes to the children that stretch, and
// what they are too big by comes from those that shrink, which every element
// does unless told not to, the largest first.
//
// A tree's constructors say how an element places its children, and Layout
// changes it, as for an element that shows a visual and is a vertical too.
//
// Wrap breaks a horizontal's children into lines at the width it gets, having
// been sized as one line for its parent, and a vertical's into columns where its
// height is set. Each line stretches and aligns its own children.
//
// A size, a minimum, a maximum, padding and a gap can each be a share too, set
// by the call's Rel form: of the parent's content box for a size, and of the
// element's own box for padding and gaps. The parent is sized from exact values
// first and is not sized again. An exact and a relative size are kept apart: an
// element of Width(200).WidthRel(0.5) counts as 200 while its parent is sized,
// then is half the parent. ChildrenAlignmentX and ChildrenAlignmentY, and a
// child's own AlignX and AlignY across a main axis, place what has room to
// spare.
//
// A Grid places its children in the cells of its columns and rows: Columns fills
// it row by row, Rows column by column, and with neither it chooses its shape by
// the width and height set on it, and again where it ends up another width. With
// both, a child past the last cell is not laid out. A column is as wide as what
// is in it, a wider grid adds to each by that width and a narrower one takes
// from each by its room above its minimum, and rows follow the same rule. A
// child's shares are of its cell.
//
//	tree.Grid(slots...).Columns(4).GapX(2).GapY(2)
//
// On a root, and on a child of any element but a horizontal, vertical or grid,
// the edges Left, Right, Top and Bottom and the pivots beside them place an element
// instead: an edge decides its axis, one edge never narrows the element, and
// two opposite edges give it the size between them unless one is set. Fill sets
// all four to a share of zero. IgnoreLayout takes an element out of its parent's
// layout and places it so in the parent's whole box, whatever the parent, where
// it is centred or put at the end even when it is the larger of the two.
//
// SetSafeArea gives a tree the safe area, the part of its screen nothing covers,
// such as a phone's notch and system bars: every root is laid out inside it, as
// it is on the screen without one, but one that is CoverScreen, as a background
// is, which is laid out against the whole screen.
//
//	tree.SetSafeArea(m.Rect{X: 30, Width: 770, Height: 600})
//	tree.Add(0, tree.NewElement().Fill().CoverScreen())
//
// WithFloating hangs a tooltip, a dropdown or a badge on an anchor without
// resizing it, and StayOnScreen slides an element back onto the screen, inside the
// safe area unless its root covers the screen. Layer
// puts an element, with what is inside it, a number of layers from its root's,
// and within a layer what is later in the tree lies on top. An element cuts its
// children to its rectangle, but only one that sticks out is cut, so what draws
// past its own rectangle shows while the rectangle fits, and one wholly cut away,
// as a row scrolled out of sight, is not drawn at all; IgnoreClip frees an
// element of what is around it. Layer, Clip and DrawOrder of a Tree answer what
// LayOut found of these.
//
// Layout works in the screen's framebuffer pixels, SetPixelsPerUnit of them to a
// unit, and puts everything on whole ones unless SetFloatingPointPosition says
// otherwise. What it answers is in units.
//
// A Visual gives an element its look and the size that look asks for. It is
// stateless, takes one element's params and needs no registration, so a caller's
// own is as the ones a caller is handed:
//
//	tree.Visual(textVisual, TextParams{Text: "Healing potion"}).MaxWidth(300)
//
// An element is as large as its visual or its children, whichever is larger,
// plus its padding. A visual may say how small it can be shrunk
// (MinimumSizeVisual), how tall it is at a width, as wrapped text does
// (HeightForWidthVisual), and where its baseline lies (BaselineVisual). One that wraps
// draws at DrawnElement's MeasuredWidth, the width its height was asked for.
// PreserveAspectRatio keeps the visual's ratio of width to height, and
// AspectRatio the caller's. Measure answers an element's size with all that
// counted, before it is added anywhere.
//
// Material says what pictures and fills are painted by in an element and everything
// inside it, and TextMaterial what text is: the visuals are handed them as they draw.
//
// An element is in its parent's visual states, as State changes them, but a floating
// one in none of its anchor's, and StateParams gives its visual another set of params
// for a state, the highest state deciding. No state changes a size.
//
//	tree.Visual(panelVisual, PanelParams{Color: gray}).
//		StateParams(ui.VisualStateFlagDisabled, PanelParams{Color: dark}).
//		State(ui.VisualStateFlagDisabled, 0)
//
// ScrollX and ScrollY make an element with an ID a scroll area, which shows what it holds
// through its own box: nothing in it is shrunk along that axis, it grows with it up to its
// maximum, and then scrolls. Interface keeps where each is, and ScrollPositions, read from it,
// is what trees are laid out by and what ScrollTo, ScrollIntoView and typing move:
//
//	state.ReadScrollPositions(&positions)
//	tree.SetScrollPositions(&positions)
//	tree.LayOut(screen, measurer)
//	trees.SettleScrollPositions(&positions)
//	state.KeepEditedFieldClear(trees, window, keyboardArea)
//	state.SettleTextFields(trees, measurer)
//	state.KeepScrollPositions(&positions)
//
// ApplyInput scrolls what a wheel or a touchpad is over, and has what glides, by a notch or by
// ScrollIntoView, do so for the time that passed. Where DragScroll lets it, the left button drags
// the content, taking over from what it pressed, and the content coasts on as it is released.
// ScrollbarX and ScrollbarY give an area a track and a thumb over its edge, which the left button
// scrolls it by, told of by the area's ID and their Part.
//
// Any element with an ID is pressed and clicked, and Tree.Button declares one as a
// vertical. A caller keeps one Interface, which lasts while what is declared does not, and
// in each update applies the player's input to the trees the last one laid out, before it
// declares, and settles what that makes of the looks of its own, once they are laid out:
//
//	interactions = state.ApplyInput(trees, ui.Input[Window]{Events: events}, measurer, interactions[:0])
//	// Declare and lay out, and place what was laid out in its windows.
//	cursorShapes = state.SettleVisualStates(trees, cursorShapes[:0])
//	state.SettleFocus(trees, requests, &settledFocus)
//	state.SettleTextFields(trees, measurer)
//	// Exchange the trees with those drawn.
//	state.TakeFocus(&settledFocus)
//
// The pointer goes to the topmost element under it, drawn or not, and tells the nearest
// around it that has an ID. A container that covers the screen takes it from everything
// beneath, unless it ignores hit tests. What it is on is told of as it comes, stays and
// goes, and looks hovered.
//
// A Draggable element held is dragged once the pointer has moved far enough, and told of in
// every update until it is released. Where SetLongPressTime gives a time, a hold kept within the
// drag threshold for it is a long press, told of once, whose release is no click. A hold that
// ends with no release, or with one that
// InputEvent.IsMadeUp says the player did not make, ends with InteractionCancel. Cursor gives
// the pointer a shape over an element and what is inside it, which SettleVisualStates answers.
//
// Each window has one focus, which the caller asks for and a player's navigation moves over
// the laid-out rectangles, among the elements that are Focusable. Laying out only reads an
// Interface: where that leaves focus is taken as the trees are exchanged. NavigationPress
// presses what has focus, as a left button held on it does. AdjustableX and AdjustableY have an
// element that has focus take the directions along an axis for itself, told of as
// InteractionAdjust. What focus moves onto is scrolled into view, and what is around it is
// scrolled by a stick and by page.
//
// KeepFocusInside makes an element a dialog: it takes focus as it appears, keeps navigation
// inside and gives focus back once it goes, and NavigationDismiss tells InteractionDismiss of
// it.
//
// Tree.TextField declares an element that shows a text of the caller's with a TextFieldVisual,
// and lets the player edit it, whom ApplyInput tells of by InteractionEdit, an EditingAction saying
// what a key does in it, and the left button selecting in it. SettleTextFields finds where its caret
// and its selection are in the trees laid out with the new text, and Tree.CaretRect answers where the
// caret is. KeepEditedFieldClear has the scroll areas around one that is edited scroll it above
// what covers part of its window, as an on-screen keyboard does, and where that is not enough
// moves its root up, unless the root is CoverScreen. One that is Multiline wraps its text,
// has its lines broken and is a scroll area. Mask hides the text, and MaxLength and AllowRunes limit
// what is typed. What Tree.StartEditing, StopEditing, SetSelection, InsertText and DeleteBackward ask
// of a field is done by the next ApplyInput.
//
// A Tree is generic over the caller's ID type and over what visuals measure
// with, what they draw with and the material, which the library only hands on.
// Applying input to, declaring, laying out and drawing an unchanged screen allocates
// nothing.
//
// Inspect writes a tree down as it is, what each element was declared as beside what
// layout made of it, as a value whose String is an indented tree for an agent to log:
//
//	log.Print(tree.Inspect(nil))
package ui

// Package ui is the plugin that shows a game's interface: trees of elements declared
// anew each update, sized, placed and drawn through canvas. The engine under it is
// libs/ui, whose documentation says what each call on an Element does.
//
// A game lists the plugin after canvas, with its own type of element IDs:
//
//	ui.NewPlugin[GameID]()
//
// On each metronome.UpdateEvent, whose track the application declares, ui publishes
// ReactEvent, where the game acts on what happened, and then DeclareEvent, where it
// declares, and lays out. A handler schedules its tasks after the event's Ready and
// joins them into the out dependency it returns:
//
//	func declare(ex *kernel.Executor, in kernel.JobHandle, event ui.DeclareEvent) (ui.DeclareEvent, kernel.JobHandle) {
//		return event, ex.Join(in, ex.Schedule(declareMenu, kernel.NoArg{}, event.Ready).Handle())
//	}
//
// A declaring task takes a Tree, one of its own, so declarers run beside each other:
//
//	func declareMenu(k *kernel.Kernel, _ kernel.NoArg, tree ui.Tree[GameID]) kernel.NoResult {
//		tree.Add(1000, tree.Vertical(
//			tree.ColorPanel(ui.ColorParams{Color: red}).ID(headerID).Height(40),
//			tree.Spacer(),
//		).Width(300).Padding(8).ChildrenAlignmentX(ui.AlignStretch))
//		return kernel.NoResult{}
//	}
//
// Tree.Label shows text, with all of canvas's, wrapped at the width it gets where it is
// asked to:
//
//	tree.Label(ui.TextParams{Text: description, WordWrapping: true}).MaxWidth(300)
//
// Each canvas.FrameEvent draws the trees last laid out, with no camera of the game's:
// ui's default one shows the main window, one unit to a point from its top left, and
// takes the canvas layers from the lowest the interface draws on upward.
// Tree.SetCamera gives a tree another.
//
// Roots lie inside the window's safe area, what a phone's cutout and system bars leave
// uncovered, as platform.WindowManager.SafeArea answers it, mapped through the tree's camera
// into what that shows. On desktop it is the whole window. Element.CoverScreen lays a root out
// against the whole screen, as a background is:
//
//	tree.Add(0, tree.ColorPanel(ui.ColorParams{Color: backdrop}).Fill().CoverScreen())
//
// The layer a root is added on is a canvas layer, as the game's own entries' are.
// ui's layers must not be in canvas.Config.RegroupedLayers, which would draw elements
// out of their order.
//
// Image, Image9Sliced, Image9SliceTiled, ColorPanel and Label declare elements that show
// something, and Element.Material and TextMaterial say what everything inside an element
// is painted by:
//
//	tree.Vertical(
//		tree.Image(ui.SpriteParams{Image: portrait, Fit: ui.SpriteCover}).Width(64).Height(64),
//	).Padding(12).Visual(ui.Sprite9Sliced(ui.Sprite9SlicedParams{Image: panel})).Material(faded)
//
// Interactions answers what the player did, to the elements with an ID, and where one is:
//
//	if interactions.Get().Clicked(startID) {
//
// The element under the pointer is told of by InteractionIn, InteractionHover and
// InteractionOut, and looks hovered. A HoverTracker tells once the pointer has rested on one
// for a while, or focus, for a tooltip that WithFloating hangs on it. Element.Draggable has one
// dragged, told of from InteractionDragStart to InteractionDragEnd, or to InteractionCancel where
// the hold is lost. Config.LongPressTime, or WriteInteractions.SetLongPressTime while the game
// runs, has a hold kept still a long press, told of by InteractionLongPress, whose release is no
// click. Element.Cursor gives the cursor a shape over one. Element.DragScroll has what
// one scrolls dragged, which cancels the press of what it began on, and coast on as it is
// released, and Element.ScrollbarY gives it a scrollbar, whose Part an Interaction tells of.
// Element.AdjustableX has one take the directions that would move focus, as a slider
// does.
//
// Tree.TextField shows a text the game holds, and Interactions tells of what the player makes of
// it, by InteractionEdit, to declare it with:
//
//	tree.TextField(nameID, ui.TextParams{Text: state.Name})
//
// Element.Mask hides the text, Element.MaxLength and Element.AllowRunes limit what is typed, and
// Tree.StartEditing, StopEditing, SetSelection, InsertText and DeleteBackward drive a field from the
// game. While a field is edited, ui shows platform's OnScreenKeyboard in its window, beside the
// caret; a game that edits text without ui shows and hides it itself. The field is kept clear of
// what the keyboard covers: its scroll areas scroll it above that, and where they cannot, its root
// is moved up by what is left until editing ends, unless the root is Element.CoverScreen.
//
// The topmost element under the pointer takes it, a layout container too. A container that
// covers the screen, as a HUD's does, takes every click on what lies beneath, the game's
// world included, unless it ignores hit tests; and then a panel in it that must keep them
// takes an ID. A mistake the caller can check
// panics, and one found while running is a Report, logged once. Inspector has a drawn
// frame written down, whole, beside canvas's and render's accounts of it, which
// InspectedEvent delivers. An agent reads the next frame's inspection, ui's text followed
// by canvas's and render's, through ui_inspection, a read-only capability ui binds to
// mcp's socket when a plugin declares it, taking an InspectionRequest and answering a
// capability.InspectionResponse.
//
// A test runs a screen through the uitest package. See docs/README.md for the guide
// and docs/design.md for the design.
package ui

package ui

import (
	"fmt"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
)

// Tree is the task parameter a task declares elements through, declared in its
// signature as kernel.Read is, ID being the game's own, as NewPlugin was given it:
//
//	func declareMenu(k *kernel.Kernel, event ui.DeclareEvent, tree ui.Tree[GameID]) kernel.NoResult
//
// Each task declaring it gets a tree of its own at registration, so tasks declaring
// together never contend. The trees are one screen, in registration order: plugin
// order, then the order each plugin registers its tasks, so within a layer a later
// tree is on top. A tree is declared anew each update, and what an update declares is
// drawn until the next one's is laid out.
//
// A task that takes a tree locks, all for read, ui's own state, which is written only
// as ui opens the trees and lays them out, platform's WindowManager, canvas's
// FontLibrary, and what canvas.Assets does, so it can write none of them. Its tree is
// for one job at a time, so a task scheduled twice in an update orders its jobs. It is
// valid only while the task's job runs.
//
// Roots are added, the camera set, focus and scroll areas moved and text fields driven from
// DeclareEvent's Ready until ui lays out, and at any other time refused and reported once for the
// tree, as ReportKindDeclaredOutsideEvent. Measure works in any job.
type Tree[ID comparable] struct {
	declaring kernel.Read[*declaringState[ID]]
	manager   kernel.Read[*platform.WindowManager]
	inventory render.Inventory
	fonts     kernel.Read[canvas.FontLibrary]
	assets    canvas.Assets
	declarer  *declarer[ID]
}

// Declare declares Tree's locks, gives the task being registered a tree of its own,
// after every tree given before, and answers Tree bound to it.
func (Tree[ID]) Declare(access *kernel.Access) Tree[ID] {
	declaring := access.Read[*declaringState[ID]]()
	return Tree[ID]{
		declaring: declaring,
		manager:   access.Read[*platform.WindowManager](),
		inventory: render.Inventory{}.Declare(access),
		fonts:     access.Read[canvas.FontLibrary](),
		assets:    canvas.Assets{}.Declare(access),
		declarer:  declaring.Get().addDeclarer(),
	}
}

// NewElement declares an empty element, to be set up by its setters.
func (t Tree[ID]) NewElement() Element[ID] {
	return t.declarer.elements.NewElement()
}

// Overlay declares an element whose children each lie at the top left of its content
// box unless placed or aligned otherwise, a later one over an earlier.
//
// Call it directly, as every constructor that takes children: picked into a variable
// first, as in declare := tree.Overlay, and then called with children, it allocates
// for them.
func (t Tree[ID]) Overlay(children ...Element[ID]) Element[ID] {
	return t.declarer.elements.Overlay(children...)
}

// Horizontal declares an element that places its children from left to right.
func (t Tree[ID]) Horizontal(children ...Element[ID]) Element[ID] {
	return t.declarer.elements.Horizontal(children...)
}

// Vertical declares an element that places its children from top to bottom.
func (t Tree[ID]) Vertical(children ...Element[ID]) Element[ID] {
	return t.declarer.elements.Vertical(children...)
}

// Grid declares an element that places each child in a cell of its columns and rows.
func (t Tree[ID]) Grid(children ...Element[ID]) Element[ID] {
	return t.declarer.elements.Grid(children...)
}

// Spacer declares an element that holds room among its siblings, stretching on both
// axes.
func (t Tree[ID]) Spacer() Element[ID] {
	return t.declarer.elements.Spacer()
}

// Button declares an element with id that places its children from top to bottom,
// together in the middle of it and each stretched across it, and that can have focus, with
// no look of its own. It is pressed and clicked as any element with an ID is, and one that
// cannot be used is State(VisualStateFlagDisabled, 0).
func (t Tree[ID]) Button(id ID, children ...Element[ID]) Element[ID] {
	return t.declarer.elements.Button(id, children...)
}

// Visual declares an element that shows visual with params, as Element.Visual sets
// them on one declared otherwise.
//
// params are read at every frame that draws the element, and nothing they point to is
// copied, so none of that may be changed in place until a later update's declaration
// has been laid out in its stead. A visual that is a value with fields of its own
// allocates each time it is given: what differs between elements belongs in params.
func (t Tree[ID]) Visual[P any](visual Visual[P], params P) Element[ID] {
	return t.declarer.elements.Visual(visual, params)
}

// ColorPanel declares an element filled with a colour, white where params name none.
// It is as large as it is set to be, stretched or placed.
func (t Tree[ID]) ColorPanel(params ColorParams) Element[ID] {
	return t.Visual(Color(params))
}

// Image declares an element that shows a picture in its content box and keeps the
// picture's shape, as Element.PreserveAspectRatio does.
func (t Tree[ID]) Image(params SpriteParams) Element[ID] {
	return t.Visual(Sprite(params)).PreserveAspectRatio()
}

// Image9Sliced declares an element that shows a picture cut into nine over its whole box,
// keeping the corners at their size.
func (t Tree[ID]) Image9Sliced(params Sprite9SlicedParams) Element[ID] {
	return t.Visual(Sprite9Sliced(params))
}

// Image9SliceTiled declares an element that shows nine pictures over its whole box, those
// of the sides and the middle repeated.
func (t Tree[ID]) Image9SliceTiled(params Sprite9SliceTiledParams) Element[ID] {
	return t.Visual(Sprite9SliceTiled(params))
}

// Label declares an element that shows text, with all of canvas's: markup, spans,
// icons, languages, font sets and outlines. Text says how it is sized and placed.
//
// A label whose text stays as it was allocates nothing. Formatting a string each
// update, or making its spans anew, is the game's own cost.
func (t Tree[ID]) Label(params TextParams) Element[ID] {
	return t.Visual(Text(params))
}

// TextField declares an element with id that shows params' Text and lets the player edit it, one
// line of it, where it has no line breaks of its own, unless it is Element.Multiline. The game holds
// the text: Interactions tells
// of each change by InteractionEdit, with the new text, and the game declares the field with it in
// the same update. A game that does not sees typing do nothing. Of two changes told in two
// updates before the game has answered the first, only the second is kept, so it answers as
// ReactEvent's tasks run; changes told in one update are each made to the one before.
//
// The text looks as a label's of the params does, in the content box, cut to the field where it
// is longer, but is plain: Markup, Spans and WordWrapping are not read. It gives the field its
// height, and no width. Element.TextStateParams gives it params for a state, whose Text is not
// read either; Element.Visual sets a background, under the selection, the text and the caret, with
// Element.StateParams for its states; Element.Caret and Element.CaretWidth a caret, in place of one
// a point wide in the text's colour; and Element.Selection a selection, in place of a faint one in
// that colour. A placeholder is a child label with IgnoreHitTest, declared while the text is
// empty.
//
// Element.Mask has each character show as one rune, as a password's, Element.MaxLength limits how
// many there are, and Element.AllowRunes says which, both before InteractionEdit tells of a change.
// Where the game changes the text the caret keeps its place, and is at the text's end while that is
// shorter. StartEditing, StopEditing, SetSelection, InsertText and DeleteBackward drive a field from
// the game, as from an on-screen keyboard of its own.
//
// A field can have focus, and is edited apart from that, as libs/ui's Interface.ApplyInput says:
// from a left press on it, or the gamepad's OK where it has focus, until Enter or OK, which
// InteractionSubmit tells of, Escape or cancel, a press elsewhere, or focus moving. The keyboard
// moves the caret, selects and removes by character, word and line as the system's own fields have
// it, arrows being mirrored in a paragraph that reads right to left. The left button places the caret,
// and selects by a drag, with Shift, and by two and three clicks. One that cannot be edited is
// State(VisualStateFlagDisabled, 0).
//
// Element.Multiline has the text wrap, the field grow with its lines, up to its maximum height, and
// then scroll, and Enter break a line, unless Element.SubmitOnEnter has Shift+Enter do it.
func (t Tree[ID]) TextField(id ID, params TextParams) Element[ID] {
	return t.declarer.elements.TextField(id, textFieldVisual{}, textFieldVisual{}.ReplaceText(params, params.Text, false))
}

// Add adds roots on layer, a canvas layer, from which Element.Layer counts. Each is
// placed inside the safe area of the screen of the tree's camera, what of it the
// window's platform.WindowManager.SafeArea shows, or on the whole screen where it is
// Element.CoverScreen, as an overlay places a child. A root takes its one place, as a
// child does, and the zero Element is an empty one.
//
// What the trees without a camera of their own draw is seen through ui's default
// camera, which takes every layer from the lowest of theirs on upward, so a game
// that draws on canvas itself gives the interface layers above its own.
func (t Tree[ID]) Add(layer int32, roots ...Element[ID]) {
	if t.checkDeclaring() {
		t.declarer.elements.Add(layer, roots...)
	}
}

// SetCamera sets the camera the tree is seen through this update, in place of ui's
// default one: what it shows is the screen the roots are placed on, as large as its
// window or texture is when the tree is laid out. A tree given none in an update is
// seen through the default one in it, and one given a second is seen through that.
//
// ui sets the camera in each frame as it is written, its layers and order included,
// once for all the trees it is given to, so a game does not set it too: that draws
// its entries twice. As on any canvas camera, no layers means every layer, less those
// another claims, so cameras that split the screen take layers apart. An element on a
// layer the camera does not take is not drawn, and reported as
// ReportKindLayerNotTaken.
//
// A camera that is turned, mirrored, or shows different pixels to a unit on X and Y
// is reported once, as ReportKindCameraUneven, and the trees it is given to are laid
// out at the X scale in floating point. A sample count other than 0, 1 and 4 panics, as it
// does in canvas.
func (t Tree[ID]) SetCamera(camera canvas.Camera) {
	if err := camera.CheckSampleCount(); err != nil {
		panic(fmt.Sprintf("ui: SetCamera: %v", err))
	}
	if !t.checkDeclaring() {
		return
	}
	t.declarer.camera = m.Some(camera)
	t.declarer.setPixels(findScreenView(camera, t.manager.Get(), t.inventory))
}

// Focus moves focus to the Focusable element with id as the update is laid out, of any
// tree: in the window this one is seen in where it is there, and otherwise in the one it is
// seen in. ReactEvent's Interactions tell of it in the next update. Of several calls in an
// update each is met in turn, trees in the order their tasks were registered.
//
// An element that the update does not declare, or not as Focusable or with no ID, takes no
// focus, and neither does one whose window has not opened yet: call it again, as while
// Interactions.Focused answers none. One outside an element that keeps focus inside takes
// it once that one goes. One of a tree drawn into a texture never takes any, which is reported
// as ReportKindFocusOnTexture.
func (t Tree[ID]) Focus(id ID) { t.requestFocus(m.Some(id)) }

// ClearFocus has nothing have focus in the window the tree is seen in, the main one without
// SetCamera, once the update is laid out, so that what FocusKeys binds is the game's there
// again; while an element keeps focus inside, nothing has it once that one goes. In a tree
// drawn into a texture it does nothing, and is reported as ReportKindFocusOnTexture.
func (t Tree[ID]) ClearFocus() { t.requestFocus(m.Maybe[ID]{}) }

// Measure answers the size element would have as a root on a screen of available's
// size, in the screen's units, its visuals and everything inside it counted. It places
// nothing and takes no element's one place, so what is measured can be added or given
// to a parent afterwards. As an update declares, it goes by the pixels of the camera
// the tree was given before the call, or else the default camera's, and between
// updates by those the tree was last laid out by. The zero Element measures nothing.
func (t Tree[ID]) Measure(element Element[ID], available m.Vec2) m.Vec2 {
	return t.declarer.elements.Measure(element, available, Measurer{fonts: t.fonts.Get(), assets: t.assets})
}

// ScrollTo has the scroll area with id be at position from this update's layout on: how far
// its content is moved along each axis it scrolls, in its screen's units, from zero to the end
// of the content, which a position past it stands for. The last call for an ID wins, the trees
// taken in their order, and stops the area where it glides.
//
// The area may be declared in any tree, and may be disabled. One that is not declared is at
// position once it is, however much later. A number that is infinite or NaN panics.
func (t Tree[ID]) ScrollTo(id ID, position m.Vec2) {
	if t.checkDeclaring() {
		t.declarer.elements.ScrollTo(id, position)
	}
}

// ScrollIntoView has each scroll area around the element with id glide just far enough from
// where it is headed to show it, as this update's layout finds it, after every ScrollTo: the
// element may be declared in any tree, and for the first time. The glide takes
// Config.ScrollGlide and goes on from the next update, and with Config.InstantScroll the area
// is there in this one. One larger than what shows of its area's content is shown from its
// start. An area that is disabled moves all the same, and an element not declared moves
// nothing. Called for what is shown, or is about to be, it changes nothing, so it may be called
// in each update.
func (t Tree[ID]) ScrollIntoView(id ID) {
	if t.checkDeclaring() {
		t.declarer.elements.ScrollIntoView(id)
	}
}

// StartEditing has the text field with id edited from the next update's input on, with the caret at
// the end of its text, as Interactions then tells by InteractionEditStart. The field may be
// declared in any tree: where it is in several windows, it is the one in the window this tree is
// seen in, if it is there. One that is edited already is as it was. One that the update does not
// declare, that is disabled, or whose window has not opened yet is not edited: call it again, as
// while Interactions.Editing answers none. One of a tree drawn into a texture never is. It moves no
// focus, which Focus called beside it does.
//
// StartEditing, StopEditing, SetSelection, InsertText and DeleteBackward are done in the order they
// are called in, trees in the order they are drawn, before anything the player does in the next
// update.
func (t Tree[ID]) StartEditing(id ID) {
	if t.checkDeclaring() {
		t.declarer.elements.StartEditing(id)
	}
}

// StopEditing ends the editing of the text field edited in the window the tree is seen in, the main
// one without SetCamera, before the next update's input, as Interactions then tells by
// InteractionEditEnd. Focus a click gave the field goes back, as when the player ends it.
func (t Tree[ID]) StopEditing() {
	if t.checkDeclaring() {
		t.declarer.elements.StopEditing()
	}
}

// SetSelection selects in the text of the text field with id, found as StartEditing finds it, from
// from to to, in bytes of the text it is declared with, with the caret at to, which may come before
// from, as Interactions.Selection answers them. Where they are equal, the caret is there with nothing
// selected. The player sees it in this
// update's layout, and Interactions answers it in the next. A field not edited keeps it for
// InsertText and DeleteBackward, until it is edited or no longer declared. A place past the text's
// end stands for that until the text reaches it, and one inside a character for its start. One below
// zero panics.
func (t Tree[ID]) SetSelection(id ID, from, to int) {
	if t.checkDeclaring() {
		t.declarer.elements.SetSelection(id, from, to)
	}
}

// InsertText inserts text into the text field with id, found as StartEditing finds it, at its caret,
// in place of what is selected, as if the player typed it: control characters, line breaks but for
// newlines in a field that is Multiline, and what Element.AllowRunes and Element.MaxLength do not
// allow are left out. The next update's Interactions tell of it by InteractionEdit, as of a change of
// the player's, and the game declares the field with the new text.
//
// The field may be edited or not. One edited earlier has its caret where that was left, and one
// never edited at the end of its text, unless SetSelection put it elsewhere. One that is disabled
// takes nothing, and neither does one of a tree drawn into a texture.
func (t Tree[ID]) InsertText(id ID, text string) {
	if t.checkDeclaring() {
		t.declarer.elements.InsertText(id, text)
	}
}

// DeleteBackward removes the character before the caret of the text field with id, or what is
// selected in it, when, where and as InsertText inserts.
func (t Tree[ID]) DeleteBackward(id ID) {
	if t.checkDeclaring() {
		t.declarer.elements.DeleteBackward(id)
	}
}

// requestFocus asks for focus as request says, as the layout meets it.
func (t Tree[ID]) requestFocus(request m.Maybe[ID]) {
	if t.checkDeclaring() {
		t.declarer.focusRequests = append(t.declarer.focusRequests, request)
	}
}

// checkDeclaring answers whether an update is declaring, reporting once for the tree
// where none is.
func (t Tree[ID]) checkDeclaring() bool {
	declaring := t.declaring.Get()
	if !declaring.isDeclaring {
		declaring.reporter.reportOnce(t.declarer.outsideEvent)
	}
	return declaring.isDeclaring
}

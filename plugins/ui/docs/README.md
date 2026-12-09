# ui guide

How to use `github.com/dvoyni/cog/plugins/ui`, with examples: declaring a screen,
the update it is declared in, its layers and cameras, visuals of your own, their looks
for a state, pressing, tooltips, dragging, focus, sliders and dialogs, text fields, scrolling,
inspecting a drawn frame, and testing a screen. For the reasons behind each choice, see [design.md](design.md);
for the words it uses, [CONTEXT.md](../CONTEXT.md). It assumes the
[kernel guide](../../../kernel/docs/README.md) and the
[canvas guide](../../canvas/docs/README.md). What each call on an element does is in
[libs/ui](../../../libs/ui/README.md)'s documentation.

- [Quick start](#quick-start)
- [The plugin and its Config](#the-plugin-and-its-config)
- [The update](#the-update)
- [Declaring](#declaring)
- [Layers](#layers)
- [Cameras](#cameras)
- [The safe area](#the-safe-area)
- [Labels](#labels)
- [Pictures](#pictures)
- [Visuals](#visuals)
- [Materials](#materials)
- [States](#states)
- [Pressing and clicking](#pressing-and-clicking)
- [Hovering](#hovering)
- [Tooltips](#tooltips)
- [Dragging](#dragging)
- [The cursor](#the-cursor)
- [Focus](#focus)
- [Adjusting](#adjusting)
- [Dialogs](#dialogs)
- [Text fields](#text-fields)
- [Where an element is](#where-an-element-is)
- [Scrolling](#scrolling)
- [Inspections](#inspections)
- [Reports](#reports)
- [Testing with uitest](#testing-with-uitest)

## Quick start

A game opens a window and shows a panel with three bars in it. Its plugin declares the
panel on each `ui.DeclareEvent`, and sets no camera.

```go
package main

import (
	"runtime"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/host"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/wgpunative"
)

// GameID is the game's type of element IDs: any comparable type.
type GameID int

const menuID GameID = 1

// layerMenu is the canvas layer the menu is on, above the game's own.
const layerMenu int32 = 1000

// game declares its menu on each update.
type game struct{}

func (*game) Name() kernel.PluginName { return "game" }

// Dependencies names platform, whose Tasks Init reads, and ui, whose Tree it takes.
func (*game) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName, ui.PluginName}
}

func (*game) Init(configurator *kernel.Configurator, _ any) error {
	declareMenuTask := configurator.RegisterTask1(declareMenu)
	// Declaring starts once ui has opened the trees, and ui lays out once what is
	// joined into the out dependency has ended.
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.DeclareEvent) (ui.DeclareEvent, kernel.JobHandle) {
		return event, ex.Join(in, ex.Schedule(declareMenuTask, kernel.NoArg{}, event.Ready).Handle())
	})
	tasks, _ := configurator.Resource[platform.Tasks]()
	processEvents := tasks.ProcessEvents
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, beat gfx.RenderEvent) (gfx.RenderEvent, kernel.JobHandle) {
		return beat, ex.Join(in, ex.Schedule(processEvents, kernel.NoArg{}).Handle())
	})
	return nil
}

func (*game) Start(*kernel.Kernel) error { return nil }
func (*game) Stop(*kernel.Kernel) error  { return nil }
func (*game) Destroy() error             { return nil }

// declareMenu declares the menu: three bars, each as wide as the panel around them.
func declareMenu(k *kernel.Kernel, _ kernel.NoArg, tree ui.Tree[GameID]) kernel.NoResult {
	menu := tree.Vertical().ID(menuID).Width(300).Padding(8).GapY(4).
		ChildrenAlignmentX(ui.AlignStretch).
		Visual(ui.Color(ui.ColorParams{Color: m.NewColorSrgb8(40, 44, 52, 255)}))
	for range 3 {
		menu.Children(tree.ColorPanel(ui.ColorParams{Color: m.NewColorSrgb8(90, 140, 220, 255)}).Height(32))
	}
	tree.Add(layerMenu, menu.AlignX(ui.AlignCenter).AlignY(ui.AlignCenter))
	return kernel.NoResult{}
}

func init() { runtime.LockOSThread() }

func main() {
	vsync := metronome.Variable()
	vsync.MinInterval = time.Second / 240
	vsync.MaxDelta = 250 * time.Millisecond

	supervisor := kernel.NewSupervisor(nil)
	config := map[kernel.PluginName]any{
		metronome.PluginName: &metronome.Config{Tracks: []metronome.Track{
			metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(60)),
			metronome.NewTrack[gfx.RenderEvent]("render", vsync),
		}},
		host.PluginName: &host.Config{
			MainWindow: platform.WindowEntry{Title: "Menu", Size: platform.Size{Width: 1280, Height: 720}},
		},
	}
	if _, err := supervisor.Spawn(config, runtime.GOMAXPROCS(0),
		platform.NewPlugin(),
		metronome.NewPlugin(),
		input.NewPlugin(),
		gfx.NewPlugin(),
		host.NewPlugin(), // windows, and keyboard and mouse
		wgpunative.NewPlugin(),     // the backend
		render.NewPlugin(),
		canvas.NewPlugin(),
		ui.NewPlugin[GameID](),
		&game{},
	); err != nil {
		panic(err)
	}
	for supervisor.WaitMainThread() {
		supervisor.TickMainThread()
	}
}
```

## The plugin and its Config

ui is listed after platform, input, render and canvas, and every plugin that takes a `Tree`
after ui. Its `Config` sits under `ui.PluginName`, and each field has a default when
zero:

```go
var uiConfig = map[kernel.PluginName]any{
	ui.PluginName: &ui.Config{
		// Each tree starts with room for 4096 elements; zero means 1024. It grows
		// past that.
		TreeElements: 4096,
		// Places and sizes are not made whole framebuffer pixels.
		FloatingPointPosition: true,
		// A drag starts 8 window points from its press; zero means 4.
		DragThreshold: 8,
		// Two clicks within 300 ms are a double click; zero means 500 ms.
		DoubleClickTime: 300 * time.Millisecond,
		// A hold kept within the drag threshold for 400 ms is a long press, whose release is
		// no click; zero means there are none.
		LongPressTime: 400 * time.Millisecond,
		// A wheel's notch scrolls 90 window points, zero meaning 60, gliding there over
		// 150 ms, zero meaning 100, and content released as it is dragged coasts for 300 ms,
		// zero meaning 500. InstantScroll turns gliding and coasting off.
		ScrollStep:  90,
		ScrollGlide: 150 * time.Millisecond,
		ScrollCoast: 300 * time.Millisecond,
		// The focused look shows while the pointer is in use too.
		AlwaysShowFocus: true,
		// A gamepad direction held moves focus again after 300 ms, zero meaning 400, and
		// then every 80 ms, zero meaning 100.
		FocusRepeatDelay:    300 * time.Millisecond,
		FocusRepeatInterval: 80 * time.Millisecond,
		// A stick pushed past 0.6 is held in that direction, or scrolls, zero meaning 0.5.
		StickThreshold: 0.6,
		// The stick that scrolls, at its end, does so by 1200 window points a second, zero
		// meaning 800.
		StickScrollSpeed: 1200,
		// A text field's caret shows for 400 ms and hides for as long, zero meaning 530.
		// SteadyCaret turns the blinking off.
		CaretBlinkTime: 400 * time.Millisecond,
		// Text selected in by a drag is moved as far as the pointer is past the field's side in
		// 100 ms, zero meaning 200.
		TextDragScrollTime: 100 * time.Millisecond,
	},
}
```

The type given to `NewPlugin` is that of every element's ID, and is written wherever a
`Tree`, an `Element` or `Interactions` is named. An element needs no ID unless the game
asks about it.

## The update

```
 metronome.UpdateEvent, after the jobs of the handlers ordered before ui's
        │
        ├─ what the player did is applied to the trees laid out last
        ├─ ReactEvent ── what happened since the last update changes the game's state
        │      everything joined to it ends
        ├─ DeclareEvent ── tasks declare into trees of their own, beside each other
        │      everything joined to it ends
        └─ layout, and the cursor's shape

 canvas.FrameEvent ── the trees last laid out are drawn, however often it comes
```

Both events carry the update's beat and a `Ready`. A handler schedules its tasks after
`Ready`, not after `in`, and returns `ex.Join(in, own)`:

- Scheduled after `in`, a declarer waits for those of the handlers before it.
- Scheduled after neither, it may run before the trees are open, and what it adds is
  refused and reported.
- Not joined, it is not waited for. What it adds once layout has begun is refused and
  reported.

A game's own handler of `metronome.UpdateEvent`, such as its simulation's, is shown in
the same update only where it is ordered before ui's:

```go
func subscribeSimulation(configurator *kernel.Configurator, simulate kernel.SubscriptionFunc[metronome.UpdateEvent]) {
	simulation := configurator.Subscribe(simulate)
	handlers, _ := configurator.Resource[ui.Handlers]()
	configurator.OrderSubscriptions(simulation, handlers.Update)
}
```

## Declaring

A task declares through its `Tree`. An `Element` is a reference: a setter changes the
element it is called on and answers it again. It has one parent, and lives for one
update: using it once its tree was laid out panics.

```go
func declareList(tree ui.Tree[GameID], colors []m.Color) ui.Element[GameID] {
	list := tree.Vertical().MaxWidth(300).GapY(2).ChildrenAlignmentX(ui.AlignStretch)
	for _, color := range colors {
		list.Children(tree.Horizontal(
			tree.ColorPanel(ui.ColorParams{Color: color}).Width(16).Height(16),
			tree.Spacer(),
		))
	}
	return list
}
```

Trees are one screen: within a layer, what a task registered later declares is on top.
A task's tree is for one job at a time, so a task scheduled twice in an update orders its
jobs.

`tree.Measure` answers an element's size before it is added, in any job of a task with a
`Tree`, on an update or not:

```go
func measureList(tree ui.Tree[GameID], colors []m.Color) m.Vec2 {
	return tree.Measure(declareList(tree, colors), m.Vec2{X: 1280, Y: 720})
}
```

What params point to is read each time the element is drawn, until the next update's
trees replace it, so it is not changed in place. Text a game formats each update is the
game's own cost.

## Layers

The layer given to `tree.Add` is a canvas layer, numbered as the game's own entries are,
and `Element.Layer` counts from it. The interface is drawn over what is on lower layers,
and among what is on its own. A game that draws through canvas too gives the interface
layers above its own, such as 1000.

ui's layers must not be in canvas's `Config.RegroupedLayers`, which would draw elements
out of their order.

## Cameras

A tree given no camera is seen through ui's default one: the main window, one unit to a
point from its top left, clearing nothing, drawn after every other camera. It takes every
canvas layer from the lowest those trees show anything on upward, and claims them: a
camera of the game's that names no layers leaves them to it, and canvas's default camera
still draws the layers below in a game that sets no camera. A game's own entry above that
lowest layer is drawn through it too, in points of the window.

`tree.SetCamera` gives a tree another camera for the update. What it shows is the screen
roots are placed on:

```go
func declarePlayerHUD(tree ui.Tree[GameID], player int32, health float32) {
	// Each half of a split screen, on layers of its own.
	tree.SetCamera(canvas.Camera{
		Pivot:    m.Vec2{X: -0.5, Y: -0.5},
		Viewport: m.Rect{X: 0.5 * float32(player), Width: 0.5, Height: 1},
		Layers:   canvas.MakeLayer(1000 + player),
		Order:    1,
	})
	tree.Add(1000+player, tree.ColorPanel(ui.ColorParams{Color: m.Color{R: 1, A: 1}}).Width(health).Height(8))
}
```

- ui sets that camera each frame as it is written, its layers and order included, once
  for all the trees that give the same one. **The game does not set it too: a camera given
  to a tree and set by the game as well draws its entries twice.**
- No layers means every layer, less those another camera claims, as on any canvas
  camera. Cameras that split the screen take layers apart, as above, or each draws the
  other's. What is on a layer the tree's camera does not take is not drawn, and
  reported.
- A camera without `KeepDefaultCamera` drops canvas's default camera, as anywhere.
- A camera that is turned, mirrored, or shows different pixels to a unit on X and Y is
  reported once, and its tree laid out at the X scale in floating point.
- A camera into a texture lays its tree out on all of the texture.
- With no window, or one of no size, trees are declared and laid out on a screen of no
  size, and nothing is drawn.

A game that draws its own things over the interface, in units of its own, gives ui a
camera of the game's and orders the two.

## The safe area

On a phone the window reaches under the cutout and the system bars. platform tells each
window's safe area, the part they leave uncovered, and ui lays every root out inside it,
mapped through the tree's camera into what that shows and kept inside its viewport, so each
half of a split screen keeps clear of what covers it. A turn that moves the cutout moves the
roots in the same update. On desktop the safe area is the whole window, and nothing changes.

A root marked `CoverScreen()` is laid out against the whole screen instead, for a
background or full-bleed art:

```go
func declareTitle(tree ui.Tree[GameID]) {
	// The backdrop reaches under the notch and the bars.
	tree.Add(0, tree.ColorPanel(ui.ColorParams{Color: m.Color{B: 0.2, A: 1}}).Fill().CoverScreen())
	// The button stays clear of them, at the safe area's lower right.
	tree.Add(0, tree.Button(playID, tree.Label(ui.TextParams{Text: "Play"})).Right(16).Bottom(16))
}
```

A background that stops short of the edge was not marked. `StayOnScreen` keeps an element
inside the room its root was laid out in, so a tooltip near the notch stays clear of it too.
An inspection writes a tree's safe area beside its screen where it is less than the screen.

## Labels

`tree.Label` shows text, in canvas's default font set and size unless its params name
others. It is as large as its text, and one that wraps grows taller as it gets narrower,
with what holds it:

```go
// declareTooltip declares a tooltip as wide as its text, up to 300.
func declareTooltip(tree ui.Tree[GameID], title, description string) ui.Element[GameID] {
	return tree.Vertical(
		tree.Label(ui.TextParams{Text: title, Size: 24, Profile: canvas.Outline(2, m.Black)}),
		tree.Label(ui.TextParams{Text: description, WordWrapping: true}),
	).MaxWidth(300).Padding(8).Visual(ui.Color(ui.ColorParams{Color: m.NewColorSrgb8(40, 44, 52, 255)}))
}
```

- There is no width to wrap at: `MaxWidth`, on the label or on what holds it, or any other
  size of theirs, says how wide it is. It can be shrunk to its longest word, and one that
  does not wrap to its line.
- With `Markup`, `Text` is read as canvas's markup, so `\c:gold{ten coins}` is in the
  colour registered as `gold`, `\i:coin` is the icon registered as `coin`, and
  `\l:ja{今}` is in Japanese. Without it text is drawn as written, as a name a player typed
  is to be. `Spans` give the same as values: keep the slice and what it holds as they are
  while the label is drawn.
- `Alignment` places the lines across the label's content box. Start and end follow each
  paragraph's direction, so Arabic starts at the right. The lines are centred down the box.
- `Profile` draws an outline, halo, glow or shadow under the text.
- `ui.Text` gives the same visual to an element declared otherwise.

A label whose text stays as it was is shaped once. Text formatted each
update is shaped each update, and is the game's own cost.

## Pictures

A picture is a `canvas.Image`, made once. Its element asks for its size in texels, one to
a unit, times `Scale`. `tree.Image` makes an element that is one and keeps its shape, and
draws it inside the element's padding:

```go
var (
	portrait = canvas.ImageFromFile("ui/portrait.png")
	dice     = canvas.ImageFromFile("ui/dice.png", canvas.ImageOptions{Sheet: canvas.Grid{Columns: 6}})
	panel    = canvas.ImageFromFile("ui/panel.png", canvas.ImageOptions{Slice: canvas.Insets{Left: 12, Top: 12, Right: 12, Bottom: 12}})
)

func declareHero(tree ui.Tree[GameID], roll uint32, isDead bool) ui.Element[GameID] {
	params := ui.SpriteParams{Image: portrait, Fit: ui.SpriteCover}
	if isDead {
		params.Tint = m.Color{R: 0.3, G: 0.3, B: 0.3, A: 1}
	}
	return tree.Horizontal(
		tree.Image(params).Width(64).Height(64),
		// A frame of a sheet, its texels sharp.
		tree.Image(ui.SpriteParams{Image: dice, Frame: roll, Scale: 2, Filter: canvas.FilterNearest}),
	).Padding(16).GapX(8).Visual(ui.Sprite9Sliced(ui.Sprite9SlicedParams{Image: panel}))
}
```

- `Fit` says how a picture lies in a box of another shape: stretched over it, all of it
  shown, or the box covered and the rest cut off. `Rotation` and `FlipX` turn and mirror
  it there, changing no size. The image's own pivot moves nothing.
- The tint multiplies, and no tint leaves the picture as painted.
- A nine-slice is cut by its image's `Slice`, and `SliceHollow` leaves its centre empty.
  It covers the whole box, as a colour panel does, asks for the size of its corners, and
  is not shrunk below it.
- `tree.Image9SliceTiled` is made of nine pictures, each side's repeated along it. A
  side's image wraps along that axis, or its tiles show seams. Its insets are its corner
  pictures' sizes where `Insets` says nothing.
- A missing file measures zero, and canvas reports it once.

## Visuals

A colour panel covers its element's whole box. `tree.ColorPanel` makes an element that is
one, and `ui.Color` gives its visual to any other, as the menu's background is above. No
colour means white.

A game's own visual is a type with two methods, for params of a type of its own. It is
stateless, and needs no registration:

```go
// healthParams are a health bar's.
type healthParams struct {
	share float32
	color m.Color
}

// healthVisual shows a bar filled as far as the share says.
type healthVisual struct{}

var _ ui.Visual[healthParams] = healthVisual{}

// DefaultSize is the size the bar asks for.
func (healthVisual) DefaultSize(ui.Measurer, healthParams) m.Vec2 { return m.Vec2{X: 100, Y: 8} }

// Draw fills part of the content box.
func (healthVisual) Draw(list canvas.CommandList, element ui.DrawnElement, params healthParams) {
	filled := element.ContentBox
	filled.Width *= params.share
	list.DrawShape(canvas.Shape{Rect: filled, Tint: params.color, Material: element.Material})
}

func declareHealth(tree ui.Tree[GameID], share float32) ui.Element[GameID] {
	return tree.Visual(healthVisual{}, healthParams{share: share, color: m.Color{G: 1, A: 1}})
}
```

The command list is narrowed to the element: what is drawn takes the element's layer and
clip, in the order of the calls, whatever layer and order an entry gives. An entry's own
clip cuts it further. An element out of sight, its box wholly outside its clip as a row
scrolled away, is not drawn at all, so what its visual draws past its box shows only while
some of the box can. A visual asks the `Measurer` it is given, and its
`DrawnElement`'s as it draws, for an image's size, slice insets and pivot. libs/ui's
`Visual` says which methods one may have beside these.

A visual that shows text measures it with `Measurer.LayOutText`, which answers canvas's
`TextLayout`; as it draws, the measurer is `element.Measurer`. One whose text wraps draws it
at `element.MeasuredWidth`, the width its `HeightForWidth` was asked about, so that the lines
drawn are those measured and the text is laid out once. A width of zero is told as zero,
which canvas takes for no wrapping.

## Materials

`Material` on an element sets the canvas 2D material that pictures and fills are drawn
with, in it and in everything inside it, and `TextMaterial` what text is:

```go
func declareFaded(tree ui.Tree[GameID], faded canvas.Material, content ui.Element[GameID]) ui.Element[GameID] {
	return tree.Overlay(content).Material(faded)
}
```

An element inside with one of its own draws with that, and the zero `canvas.Material` is
canvas's default again. A floating element takes its anchor's. What a material takes as
parameters is set on the material, through canvas: a material argument is not inherited,
so one that takes an argument is given its zero value. A label is the exception: it gives
its `TextMaterial` its `Profile`, as canvas's own takes it. With one that takes another
argument, or none, the label is not drawn and canvas reports it.

A game's own visual puts them on its entries, from its `DrawnElement`.

## States

An element is in some **visual states**, such as disabled or active, and a child is in its
parent's. `State(add, remove)` changes them for the element and all inside it. A floating
element takes none of its anchor's. `StateParams` gives any visual another whole set of
params for a state:

```go
// stateFlagPoisoned is a state of the game's own.
const stateFlagPoisoned = ui.VisualStateFlagUserDefinedBase

func declareTab(tree ui.Tree[GameID], isOpen, isLocked bool) ui.Element[GameID] {
	tab := tree.ColorPanel(ui.ColorParams{Color: m.NewColorSrgb8(60, 64, 72, 255)}).Width(120).Height(32).
		StateParams(ui.VisualStateFlagActive, ui.ColorParams{Color: m.NewColorSrgb8(90, 140, 220, 255)}).
		StateParams(ui.VisualStateFlagDisabled, ui.ColorParams{Color: m.NewColorSrgb8(40, 42, 46, 255)})
	if isOpen {
		tab.State(ui.VisualStateFlagActive, 0)
	}
	if isLocked {
		tab.State(ui.VisualStateFlagDisabled, 0)
	}
	return tab
}

func declareParty(tree ui.Tree[GameID], shares []float32, isPoisoned bool) ui.Element[GameID] {
	party := tree.Vertical().GapY(4)
	for _, share := range shares {
		// A game's own visual takes params for a state as ui's do, with those of what
		// it is in.
		party.Children(declareHealth(tree, share).
			StateParams(stateFlagPoisoned, healthParams{share: share, color: m.Color{R: 0.5, B: 0.5, A: 1}}))
	}
	if isPoisoned {
		party.State(stateFlagPoisoned, 0)
	}
	return party
}
```

- Of the states an element is in that its visual has params for, the highest decides:
  disabled, active, focused, hovered, pressed, editing and then the game's own, from
  `VisualStateFlagUserDefinedBase` up. Params given for several states, joined with `|`,
  are for each of them.
- A state changes no size: the visual is measured with its own params, and a label's text
  for a state is wrapped and placed in the box its own gave.
- `StateParams` comes after the visual. Params of another type than the visual's panic.
- A game's visual is told the states in `DrawnElement.VisualStates`.

## Pressing and clicking

Any element with an ID is pressed and clicked. `tree.Button` is a vertical with one that can
have [focus](#focus), whose children lie together in its middle, each as wide as it is. It has
no look of its own: what it shows is its visual's and its children's, pressed and disabled as
any element is.

```go
const startID GameID = 2

func declareStart(tree ui.Tree[GameID], canStart bool) ui.Element[GameID] {
	button := tree.Button(startID, tree.Label(ui.TextParams{Text: "Start"})).Padding(8, 16).
		Visual(ui.Color(ui.ColorParams{Color: m.NewColorSrgb8(90, 140, 220, 255)})).
		StateParams(ui.VisualStateFlagPressed, ui.ColorParams{Color: m.NewColorSrgb8(60, 100, 170, 255)}).
		StateParams(ui.VisualStateFlagDisabled, ui.ColorParams{Color: m.NewColorSrgb8(60, 64, 72, 255)})
	if !canStart {
		button.State(ui.VisualStateFlagDisabled, 0)
	}
	return button
}
```

A task of `ui.ReactEvent` reads what happened, and what it changes is declared in the same
update:

```go
// GameState is the game's own.
type GameState struct {
	IsStarted bool
}

func reactToMenu(_ *kernel.Kernel, _ kernel.NoArg, interactions kernel.Read[ui.Interactions[GameID]], state kernel.Write[*GameState]) kernel.NoResult {
	if interactions.Get().Clicked(startID) {
		state.Get().IsStarted = true
	}
	return kernel.NoResult{}
}

func subscribeReacting(configurator *kernel.Configurator) {
	reactTask := configurator.RegisterTask2(reactToMenu)
	configurator.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.ReactEvent) (ui.ReactEvent, kernel.JobHandle) {
		return event, ex.Join(in, ex.Schedule(reactTask, kernel.NoArg{}, event.Ready).Handle())
	})
}
```

- A press makes the target **hold** the button, and looks pressed, with what is inside it,
  until the release, wherever the pointer goes meanwhile. A release over the same ID is a
  click.
- `Clicked` is the left button's. `Has` tells of any button and kind, with where the pointer
  was and the element's rectangle, in the units of its screen, and `All` of everything, in
  the order it happened. None of them takes anything away, so tasks read side by side.
- Input is applied to what the update before laid out, which is what the player saw.
- A disabled element takes the pointer and reports nothing.

**Which element gets it.** The pointer goes to the topmost element under it, drawn or not,
by layers and as far as it shows. If that has an ID, it is the target, and otherwise the
nearest around it that has one. If none has, nobody is told, and nothing beneath gets the
pointer either way. Two things follow that are easy to trip over:

- **A layout container blocks too.** The container that covers the screen to lay out a HUD
  takes every click on the game's world, unless it ignores hit tests. Then a panel in it with
  no ID lets them through as well, and one that must keep them takes an ID:

```go
const panelID GameID = 3

func declareHUD(tree ui.Tree[GameID], panel ui.Element[GameID]) {
	tree.Add(layerMenu, tree.Vertical(tree.Spacer().IgnoreHitTest(), panel.ID(panelID)).Fill().IgnoreHitTest())
}
```

- **An ID makes an element a target.** One given only to find where the element is goes with
  `IgnoreHitTest`.

A game that moves its own world by the pointer asks first whether the interface has it:

```go
func canClickWorld(interactions ui.Interactions[GameID], window platform.Window) bool {
	return !interactions.IsPointerTaken(window)
}
```

Each window has its own pointer, tried against its cameras from the highest order down. A
tree on a texture takes none. One outside its window, hidden through
`input.HiddenPointers` or in a window that locks its cursor, is over nothing.

`ProcessInput` is the application's to run. The track that runs ui's update runs it first, as
[input's guide](../../input/README.md) says, or a click shows an update later.

## Hovering

The target under the pointer is hovered, unless it is disabled: it looks so, with what is
inside it, and is told of. A game shows it by params for the state, and reacts to it by ID:

```go
const slotID GameID = 5

func declareSlot(tree ui.Tree[GameID], icon canvas.Image) ui.Element[GameID] {
	return tree.Image(ui.SpriteParams{Image: icon}).ID(slotID).
		StateParams(ui.VisualStateFlagHovered, ui.SpriteParams{Image: icon, Tint: m.NewColorSrgb8(255, 240, 180, 255)})
}

func isSlotHovered(interactions ui.Interactions[GameID]) bool {
	_, isHovered := interactions.Has(slotID, ui.InteractionHover, ui.ButtonNone)
	return isHovered
}
```

| Kind | When |
|---|---|
| `InteractionIn` | the pointer came onto it |
| `InteractionHover` | every update it is there, the one it came in too |
| `InteractionOut` | the pointer is off it: elsewhere, or the element disabled, moved or gone |

- They are told once an update, after its presses and releases, of where the pointer is
  after them all. What it only passed over is not told of. An `InteractionOut` comes before
  the next element's `InteractionIn`.
- What is told is of the trees the update before laid out, as clicks are. The look is found
  again in the trees just laid out, so what opens or moves under a pointer that stays looks
  hovered at once, and is told of by the next update.
- A held button changes none of it: what an element is dragged over is hovered.
- What floats on an element takes none of its states, hovered included, though the pointer
  on it is on the element, unless the floating one has an ID of its own.

## Tooltips

A `HoverTracker` keeps what the pointer, or [focus](#focus), rests on and for how long. The
game holds it, tells it of each update's interactions as it reacts, with the time passed, and
asks it about an ID as it declares:

```go
// TooltipState is the game's own: what the pointer rests on, for half a second until that shows.
type TooltipState struct {
	Tracker ui.HoverTracker[GameID]
}

func makeTooltipState() TooltipState {
	return TooltipState{Tracker: ui.HoverTracker[GameID]{Dwell: 500 * time.Millisecond}}
}

// reactToHovering is a task scheduled on ui.ReactEvent, with its beat.
func reactToHovering(_ *kernel.Kernel, beat metronome.Beat, interactions kernel.Read[ui.Interactions[GameID]], state kernel.Write[*TooltipState]) kernel.NoResult {
	state.Get().Tracker.Update(interactions.Get(), beat.Delta+beat.Lost)
	return kernel.NoResult{}
}

func declareTool(tree ui.Tree[GameID], state *TooltipState, id GameID, icon canvas.Image, name, description string) ui.Element[GameID] {
	tool := tree.Button(id, tree.Image(ui.SpriteParams{Image: icon}))
	if state.Tracker.Hovered(id) {
		tooltip := declareTooltip(tree, name, description).IgnoreHitTest().StayOnScreen().Layer(500)
		ui.WithFloating(tool, tooltip.TopRel(1).AlignX(ui.AlignCenter))
	}
	return tool
}
```

`declareTooltip` is the one above, which wraps past a width. `TopRel(1)` hangs it under its
anchor, and `AlignX` centres it there.

- Adding a tooltip never resizes its anchor, nor anything around it.
- It ignores hit tests, so that the pointer on it is on what lies beneath, and nothing inside
  it takes an ID, or that keeps the pointer.
- `StayOnScreen` slides it back where it would stick out of the screen, and `Layer` lifts it
  over what is declared later.
- Moving straight from an element that shows its tooltip to another shows the other's at
  once. Crossing a row of them without resting shows none, and leaving every element, as in
  a gap between two, has the next wait the dwell out again.
- Once the player has used what moves focus, it is the element with focus that counts, as long
  as the pointer is not used again, with `Config.AlwaysShowFocus` too. `FocusInUse` of
  `ui.Interactions` answers that element, for a tooltip of the game's own.

What a game draws itself, as a world's sprites are, is no element. The game tests the
pointer against those, and tells the tracker what it found by `SetFallbackTooltip`, before
`Update`:

```go
// reactToSprites is given the text of the sprite the game found under the pointer, empty for
// none, and where the pointer is.
func reactToSprites(state *TooltipState, interactions ui.Interactions[GameID], text string, pointer m.Vec2, timePassed time.Duration) {
	if interactions.IsPointerTaken(platform.Window{}) {
		text = ""
	}
	state.Tracker.SetFallbackTooltip(text, pointer)
	state.Tracker.Update(interactions, timePassed)
}

func declareSpriteTooltip(tree ui.Tree[GameID], state *TooltipState) {
	if text, pointer := state.Tracker.FallbackTooltip(); text != "" {
		tooltip := declareTooltip(tree, "", text).IgnoreHitTest().StayOnScreen().Layer(500)
		tree.Add(layerMenu, tooltip.Left(pointer.X+16).Top(pointer.Y+16))
	}
}
```

- The text tells one sprite from another, so sprites with one text are one.
- A fallback goes before any element under the pointer, and `Hovered` is false of every ID
  while there is one: what lies under it is often an element that covers the world, for its
  clicks. Where an element that does lie over the sprite has the pointer, the game sets an
  empty text. With no element under the world, that is whenever `IsPointerTaken`, as here.
- What has focus goes before it, while that is what counts.
- Its dwell counts only while the pointer stays in place. Once shown, it follows the pointer.
- Going from an element to a fallback, or back, waits the dwell out again.

## Dragging

`Draggable` has a held element dragged, by any button, once the pointer is more than
`Config.DragThreshold` from where it was pressed, 4 points unless it is set. A game that
moves something by its drag adds the movement up:

```go
const mapID GameID = 4

// Map is the game's own.
type Map struct {
	Offset m.Vec2
}

func reactToMap(interactions ui.Interactions[GameID], state *Map) {
	for _, interaction := range interactions.All() {
		if interaction.ID != mapID || interaction.Button != ui.ButtonLeft {
			continue
		}
		switch interaction.Kind {
		case ui.InteractionDrag, ui.InteractionDragEnd:
			state.Offset = state.Offset.Add(interaction.Movement)
		}
	}
}

func declareMap(tree ui.Tree[GameID], state *Map, picture canvas.Image) {
	tree.Add(layerMenu, tree.Image(ui.SpriteParams{Image: picture}).ID(mapID).Draggable().
		Left(state.Offset.X).Top(state.Offset.Y))
}
```

| Kind | When |
|---|---|
| `InteractionDragStart` | the drag begins; its movement is zero |
| `InteractionDrag` | every update that ends with the drag on, the first with all since the press |
| `InteractionDragEnd` | the release, with the movement since the last of these |
| `InteractionUp` | after it, and no click |
| `InteractionCancel` | in place of the two: the hold was lost |

- Each of the first three carries `PressPosition`, `Movement` and `DropTarget`, the ID of
  the target under the pointer, in the units of the screen. A press on something inside with
  an ID of its own drags nothing.
- What is dragged and declared under the pointer is the target there itself, unless it
  ignores hit tests. A disabled element is a drop target too, so a game that minds checks.
- A drag goes on though its element is not declared again, with the last rectangle it had.
- **A hold may end with no release of the player's,** and then ends with `InteractionCancel`: a
  window lost the focus or closed, its cursor was locked, the element was disabled, or the
  gamepad whose OK held it disconnected. A game that began
  something on `InteractionDown` or `InteractionDragStart` ends it there too.
- `InteractionDoubleClick` comes after the second `InteractionClick` of two, pressed within
  `Config.DoubleClickTime`, half a second unless it is set.

## Long presses

On touch a player holds a finger still to ask what something is, and its lift must click
nothing. `Config.LongPressTime` has a hold kept within the drag threshold of its press for that
long be a **long press**: its target is told `InteractionLongPress` once, with where the pointer
is, and its release is `InteractionUp` alone, never a click. Zero, the default, has none.

ui does not know whether a mouse or a finger drives the pointer, so a game that switches
between them sets the time, and the wider drag threshold a finger wants, as it switches, through
the writing side of `ui.Interactions`. What it sets holds from the next update on:

```go
func playByTouch(_ *kernel.Kernel, isTouch bool, handle kernel.Write[ui.Interactions[GameID]]) kernel.NoResult {
	interactions := ui.ElevateInteractions(handle)
	if isTouch {
		interactions.SetLongPressTime(400 * time.Millisecond)
		interactions.SetDragThreshold(12)
	} else {
		interactions.SetLongPressTime(0)
		interactions.SetDragThreshold(0)
	}
	return kernel.NoResult{}
}
```

- A hold by any button of the pointer's may become one, and `ui.NavigationPress`'s never does.
- One moved past the threshold before the time is none. After it, a long press still drags a
  `Draggable` target.
- One lost before the time ends with `InteractionCancel`, as any hold does.
- The time counts as updates do, so a release in the update that reaches it is a long press too.

## The cursor

`Cursor` gives the cursor a shape over an element and over what is inside it, whether it has
an ID or not:

```go
func declareEdge(tree ui.Tree[GameID], edgeID GameID) ui.Element[GameID] {
	return tree.NewElement().ID(edgeID).Width(6).Draggable().Cursor(ui.CursorShapeResizeEastWest)
}
```

While an element holds a button, the shape is its own, wherever the pointer is. Once no
element gives one, ui puts back the shape the game last asked for with platform's
`SetCursorShape`. What the game asks for meanwhile shows then, unless it is the very shape
ui shows, which ui cannot tell from its own.

## Focus

Each window has one focus, on an element with an ID that declares `Focusable`, as a
`tree.Button` does by itself. Nothing has it until the game gives it or a [dialog](#dialogs)
takes it, and until then the buttons that move it are the game's:

```go
const (
	resumeID GameID = 5
	quitID   GameID = 6
)

func declarePause(tree ui.Tree[GameID], isOpened, isClosed bool) {
	if isClosed {
		tree.ClearFocus()
		return
	}
	menu := tree.Vertical().GapY(4).ChildrenAlignmentX(ui.AlignStretch)
	for _, id := range []GameID{resumeID, quitID} {
		menu.Children(tree.Button(id).Height(32).
			Visual(ui.Color(ui.ColorParams{Color: m.NewColorSrgb8(60, 64, 72, 255)})).
			StateParams(ui.VisualStateFlagFocused, ui.ColorParams{Color: m.NewColorSrgb8(90, 140, 220, 255)}))
	}
	tree.Add(layerMenu, menu.Width(200))
	if isOpened {
		tree.Focus(resumeID)
	}
}

func canMovePlayer(interactions ui.Interactions[GameID]) bool {
	_, isMenuFocused := interactions.Focused(platform.Window{})
	return !isMenuFocused
}
```

- **`Focus` and `ClearFocus` act as the update is laid out,** and the next update's
  interactions tell of it, `InteractionFocusOut` and then `InteractionFocusIn`. `Focus` does
  nothing for an element the update does not declare `Focusable`, nor while its window has
  not opened, so a menu shown as the game starts asks until `Focused` answers one.
- **The window is the tree's.** `ClearFocus` clears the focus of the window its tree is seen
  in, and `Focus` goes to the element with the ID there, or else to the window it is in. A
  tree drawn into a texture takes no focus, and asking is reported.
- **The d-pad and the left stick move it** to the nearest element that way by the laid-out
  rectangles, one in line before one that is not, whether or not it is in sight. It does not
  wrap. Where that guess is wrong, `FocusUp`, `FocusDown`, `FocusLeft` and `FocusRight` name
  the element to move to, and an element's own ID keeps focus where it is. What focus moves onto
  is brought into view, as `tree.ScrollIntoView` would, and so is what a dialog gives it as it
  opens and what the first press shows the focused look on. Where the game moves it by `Focus`,
  it asks for that itself.
- **Next and previous** go through the elements in the order of the tree, and wrap. They are
  bound to nothing unless the game binds them.
- **An element that goes,** or is declared without `Focusable`, passes focus to the nearest.
  A disabled one keeps it, and navigation does not move onto one.
- **A gamepad's OK presses it,** where that gamepad puts OK, as the left button would: it
  tells `InteractionDown`, `InteractionUp` and `InteractionClick` by `ButtonLeft`, so
  `Clicked` covers gamepads, and the element looks pressed while OK is held. It clicks only
  where the element still has focus as OK is released, and ends with `InteractionCancel` as
  any hold may. A disabled element is not pressed. Two presses soon after each other end in an
  `InteractionDoubleClick` too. Each `Position` is the pointer's, wherever it is, so a game
  that shows something at a click goes by `Rect`.
- **A click moves focus** onto a focusable element, by any button, but only where something
  has it already, or onto a [text field](#text-fields).
- **The focused look** is the state `VisualStateFlagFocused`. It shows once the player has
  used what moves focus, hides while the pointer moves or is pressed, and the first
  direction or OK then only shows it, so nothing moves or is pressed unseen, unless what has
  focus is a text field being edited, which its caret shows.
  `Config.AlwaysShowFocus` keeps it showing.

What moves focus is in `ui.FocusKeys`, which a task writes at any time:

```go
func bindKeys(_ *kernel.Kernel, _ kernel.NoArg, handle kernel.Write[ui.FocusKeys]) kernel.NoResult {
	keys := ui.ElevateFocusKeys(handle)
	keys.SetKeys(ui.NavigationNext, input.KeyTab, input.KeyGamepadRightShoulder)
	keys.SetKeys(ui.NavigationPrevious, input.KeyGamepadLeftShoulder)
	keys.SetMoveStick(ui.StickRight)
	keys.SetScrollStick(ui.StickLeft)
	return kernel.NoResult{}
}
```

`ui.NavigationPress` is bound to `input.KeyGamepadOK`, and `ui.NavigationDismiss` to
`input.KeyGamepadCancel`, which each gamepad has where it puts them. They act once for each
press. A gamepad direction held repeats as the `Config` says. A key of the keyboard bound here
repeats as the system has it; to have the keyboard play as a gamepad instead, map its keys
in `input.KeyboardGamepad`. Any gamepad drives the interface, unless `SetGamepad` names one,
in the window that has the keyboard focus.

## Adjusting

`AdjustableX` and `AdjustableY`, on an element that is `Focusable`, have it take the directions
along that axis for itself while it has focus, as a slider does. They then tell
`InteractionAdjust` of it, with the direction, and go on while they are held:

```go
const volumeID GameID = 10

func adjustVolume(interactions ui.Interactions[GameID], volume int) int {
	for _, interaction := range interactions.All() {
		if interaction.ID != volumeID || interaction.Kind != ui.InteractionAdjust {
			continue
		}
		if interaction.Direction == ui.NavigationLeft {
			volume--
		} else {
			volume++
		}
	}
	return min(max(volume, 0), 10)
}

func declareVolume(tree ui.Tree[GameID], volume int) ui.Element[GameID] {
	return tree.Overlay(
		tree.ColorPanel(ui.ColorParams{}).WidthRel(float32(volume) / 10).HeightRel(1),
	).ID(volumeID).Focusable().AdjustableX().Width(200).Height(16)
}
```

Several directions pressed between two updates are told of one by one, so a game goes through
`All`, where `Has` answers the latest alone. A disabled element takes none, and focus moves on.

## Dialogs

`KeepFocusInside`, on an element with an ID, has it keep its window's focus while it is
declared. It takes it as it appears and gives it back once it goes, and tells the game when the
player dismisses it with a gamepad's cancel:

```go
const (
	quitDialogID GameID = 7
	staysID      GameID = 8
	quitsID      GameID = 9
)

// QuitState is the game's own.
type QuitState struct {
	IsAsking bool
}

func (s *QuitState) react(interactions ui.Interactions[GameID]) {
	_, isDismissed := interactions.Has(quitDialogID, ui.InteractionDismiss, ui.ButtonNone)
	if isDismissed || interactions.Clicked(staysID) {
		s.IsAsking = false
	}
	s.IsAsking = s.IsAsking || interactions.Clicked(quitID)
}

func (s *QuitState) declare(tree ui.Tree[GameID]) {
	if !s.IsAsking {
		return
	}
	tree.Add(layerMenu+1, tree.Vertical(
		tree.Label(ui.TextParams{Text: "Quit the game?"}),
		tree.Button(quitsID, tree.Label(ui.TextParams{Text: "Quit"})),
		tree.Button(staysID, tree.Label(ui.TextParams{Text: "Stay"})).FocusFirst(),
	).ID(quitDialogID).KeepFocusInside().Width(240).Padding(16).AlignX(ui.AlignCenter).AlignY(ui.AlignCenter))
}
```

- **As it appears,** focus moves to the first element inside that navigation can move onto, or
  to the one marked `FocusFirst`. Where there is none, as in a message with no button, the
  dialog itself counts as focused, and looks so, until there is one.
- **While it is declared,** navigation stays inside, and a click outside takes no focus. It does
  not block the pointer: for that, declare something under the dialog that takes it, such as
  an element with no visual that fills the screen. A `tree.Focus` of something inside moves
  focus there.
- **Once it goes,** what had focus before has it again, nothing included, or what a
  `tree.Focus` of something outside, or a `tree.ClearFocus`, asked for meanwhile. So a menu may
  go on asking for focus under a dialog.
- **They stack.** The one that appeared last is the innermost, and of those that appear at
  once the last in the trees, but one inside another is always further in.
- **Dismissing** tells `InteractionDismiss` of the innermost one, unless it is disabled, and
  closes nothing: the game stops declaring it. Where there is none, cancel is the game's. It acts at once, whether or not the focused look shows.
- One with no ID keeps nothing, and is reported as `ReportKindFocusKeeperWithoutID`.

## Text fields

`tree.TextField` shows a text the game holds and lets the player edit it. Each change is told of
by `InteractionEdit`, with the new text, and the game declares the field with it in the same
update:

```go
const chatID GameID = 10

// ChatState is the game's own.
type ChatState struct {
	Text string
	Said []string
}

func (s *ChatState) react(interactions ui.Interactions[GameID]) {
	for _, interaction := range interactions.All() {
		switch {
		case interaction.ID != chatID:
		case interaction.Kind == ui.InteractionEdit:
			s.Text = interaction.Text
		case interaction.Kind == ui.InteractionSubmit:
			s.Said = append(s.Said, s.Text)
			s.Text = ""
		}
	}
}

func (s *ChatState) declare(tree ui.Tree[GameID]) {
	chat := tree.TextField(chatID, ui.TextParams{Text: s.Text}).Width(300).Padding(6).
		Visual(ui.Color(ui.ColorParams{Color: m.NewColorSrgb8(40, 44, 52, 255)})).
		StateParams(ui.VisualStateFlagEditing, ui.ColorParams{Color: m.NewColorSrgb8(60, 64, 72, 255)})
	if s.Text == "" {
		chat.Children(tree.Label(ui.TextParams{Text: "say something"}).IgnoreHitTest())
	}
	tree.Add(layerMenu, chat)
}

func canReadKeys(interactions ui.Interactions[GameID]) bool {
	_, isTyping := interactions.Editing(platform.Window{})
	return !isTyping
}
```

- **The text is the game's.** A game that does not declare the new one sees typing do nothing.
  It answers as `ReactEvent`'s tasks run: each change told in an update is made to the one
  before, but the first is made to the text declared, so of two told in two updates before the
  game has answered the first only the second is kept. The caret keeps its place when the game
  changes the text, and edits at the end of one too short for it.
- **It looks as a label of its params does,** but reads no `Markup`, `Spans` or `WordWrapping`.
  The text gives the field its height and no width, and where it is longer than the field it is
  cut to it, and moved while it is edited to keep the caret in view. `TextStateParams` gives the
  text params for a state, whose `Text` is not read.
- **A background is the field's `Visual`,** with `StateParams` for its states, and a click on it
  is on the field. A child lies over the text, as a placeholder does, which takes
  `IgnoreHitTest`.
- **The caret** is a window's point wide in the text's colour, or drawn with what `Caret` sets and
  as wide as `CaretWidth` says, and blinks, solid from the moment the player types or moves it. **The
  selection** is a faint stretch of the text's colour under it on each line, or what `Selection`
  sets. The pointer over a field has the text shape.

  ```go
  field.Caret(ui.Color(ui.ColorParams{Color: m.NewColorSrgb8(255, 200, 90, 255)})).CaretWidth(3).
  	Selection(ui.Color(ui.ColorParams{Color: m.NewColorSrgb8(50, 90, 160, 255)}))
  ```

- **A multi-line field,** `Multiline`, wraps its text and grows with its lines up to its `MaxHeight`,
  and then is a [scroll area](#scrolling) that keeps the caret in view as the player types or moves
  it. Its text lies at its top. Enter breaks the line and a gamepad's OK only ends the editing, or
  with `SubmitOnEnter` both submit and Shift+Enter breaks. Padding at its right keeps the text clear
  of a scrollbar, over which the pointer takes the field's text shape unless the track has its own:

  ```go
  func (s *NotesState) declare(tree ui.Tree[GameID]) {
  	tree.Add(layerMenu, tree.TextField(notesID, ui.TextParams{Text: s.Text}).Multiline().
  		Width(300).MaxHeight(120).Padding(6).PaddingRight(20).
  		ScrollbarY(
  			tree.ColorPanel(ui.ColorParams{Color: m.NewColorSrgb8(40, 44, 52, 255)}).Width(12).Cursor(ui.CursorShapeDefault),
  			tree.ColorPanel(ui.ColorParams{Color: m.NewColorSrgb8(120, 130, 150, 255)}),
  		))
  }
  ```

- **The keyboard** moves the caret as the system's own fields have it: by a character with the
  arrows, which go the other way through a paragraph that reads right to left, by a line with Up and
  Down, by as many lines as show with Page Up and Page Down, by a word with Ctrl, or Option on macOS,
  to the line's ends with Home and End, or Cmd and an arrow, and to the text's
  with Ctrl+Home and Ctrl+End, or Cmd with Up and Down. With Shift each selects, and Ctrl+A or Cmd+A
  selects all. What is typed takes the place of what is selected, and Backspace and Delete remove
  that, or a character, or with Ctrl or Option a word. A key held does it again as the system repeats
  it. The game's own shortcuts by Ctrl, Cmd or the Windows key type nothing.
  `Interactions.Selection(id)` answers what is selected, in bytes of the text last told, `to` being
  where the caret is, which is before `from` where the player selects backwards:

  ```go
  func (s *ChatState) findSelected(interactions ui.Interactions[GameID]) string {
  	from, to, _ := interactions.Selection(chatID)
  	return s.Text[min(from, to):max(from, to)]
  }
  ```

- **Passwords and limits.** `Mask` shows each character as one rune, as `MaxLength` counts them, a
  letter with its accents being one, and `AllowRunes` says which the field takes. What it does not
  take is left out before the game is told, whoever types it. The game holds the text as it is, and
  `Edit` tells it so. Words and line breaks are hidden with the rest, so a jump by a word goes to the
  text's end. `AllowRunes`' function is called while input is applied, so it reads nothing that may
  change meanwhile.

  ```go
  func declareLogin(tree ui.Tree[GameID], login *Login) {
  	password := tree.TextField(passwordID, ui.TextParams{Text: login.Password}).Width(200)
  	if !login.ShowsPassword {
  		password.Mask('•')
  	}
  	pin := tree.TextField(pinID, ui.TextParams{Text: login.PIN}).Width(200).
  		MaxLength(4).AllowRunes(unicode.IsDigit)
  	tree.Add(layerMenu, tree.Vertical(password, pin))
  }
  ```

- **The game drives a field** as the player does, through any tree: `StartEditing(id)` and
  `StopEditing()`, `SetSelection(id, from, to)`, in bytes, with the caret at `to`, and, for an
  on-screen keyboard of its own, `InsertText(id, text)` and `DeleteBackward(id)`. They are done in
  the order they are called in, as the next update's input begins, whose interactions tell of them;
  a selection is seen at once. The field is edited or not: one no longer edited has the caret where
  it was left, so a click on a key of the game's, which ends the editing, types there, and one never
  edited types at the end of its text.

  ```go
  // declareKeys declares an on-screen keyboard that types into the field with fieldID.
  func declareKeys(tree ui.Tree[GameID], interactions ui.Interactions[GameID], fieldID GameID) {
  	keys := tree.Horizontal()
  	for index, letter := range "abc" {
  		id := firstKeyID + GameID(index)
  		keys.Children(tree.Button(id, tree.Label(ui.TextParams{Text: string(letter)})))
  		if interactions.Clicked(id) {
  			tree.InsertText(fieldID, string(letter))
  		}
  	}
  	if interactions.Clicked(backspaceID) {
  		tree.DeleteBackward(fieldID)
  	}
  	tree.Add(layerMenu, keys.Children(tree.Button(backspaceID, tree.Label(ui.TextParams{Text: "<"}))))
  }
  ```

- **The pointer** places the caret by a press of the left button, and selects by a drag, the line
  moving on while the pointer is past the field's side, or a multi-line field up or down while it is
  past its top or bottom, as fast as `Config.TextDragScrollTime` says. Shift extends what is selected to where it
  clicks, two clicks take a word and three a line, and a drag then goes on by words or lines. A field
  in a list of `DragScroll` keeps its drags, and is told of the click its release is.
- **Editing is apart from [focus](#focus).** It starts with a left press on the field, or with a
  gamepad's OK where the field has focus, as that is released, told by `InteractionEditStart`,
  and `InteractionEditEnd` ends it: on Enter or OK, after `InteractionSubmit`; on Escape, with no
  keyboard gamepad too, or a gamepad's cancel, which then dismisses nothing; on a press elsewhere
  in its window; where focus moves; and with the field disabled or no longer declared. A field that
  is edited is in `VisualStateFlagEditing`, and `Editing` answers which one is. Its window losing
  the keyboard focus leaves it edited.
- **A click gives a field focus,** by any button, even where nothing has it. Once its editing
  ends, focus goes back to what had it before, or to nothing, unless it has moved since or that
  element is gone, so a chat leaves a game's keys to the game. A field that navigation
  reached keeps focus.
- **Keys held as editing starts** type nothing until they are released, and neither does the press
  that ends it press anything: a game that opens its chat on T, or walks while the player clicks
  it, types no row of letters. Backspace and Delete remove a character, as the player sees one.
- **Typing navigates and plays nothing.** While a field of the window with the keyboard focus is
  edited, a key of the keyboard presses nothing on the
  [keyboard gamepad](../../input/docs/README.md), for ui as for the game, and no action it is bound
  to in `FocusKeys`, but for what is bound to `NavigationDismiss`, `NavigationNext` and
  `NavigationPrevious`, through which the player leaves the field. A key that prints a character or
  edits presses not even that: a Tab bound to next moves focus, and a Backspace bound to previous
  deletes. One held off presses nothing until it is released, so the Enter that submits presses
  nothing more. Shift, Ctrl, Alt and the other modifier keys count among the keys that edit, so a
  Shift bound to one of the three ends no editing as a capital is typed. A game that reads the
  keyboard's keys itself asks `Editing`.
- **The on-screen keyboard opens while a field is edited.** As editing starts in a window, ui
  shows platform's on-screen keyboard there, beside the field's caret, and as editing ends there it
  hides it, so a player with no physical keyboard, as on a phone, types with the system's own. A
  click from one field onto another of the window leaves it open. ui shows and hides it only in the
  windows its own fields are edited in. A game that edits text without ui shows and hides it
  itself, through `platform.ElevateOnScreenKeyboard` on a write handle of
  `platform.OnScreenKeyboard`, as it tells input's `EditedTextFields` itself.
- **ui says where the field edited lies.** It tells input where the field is in its window and
  where its caret is, and input tells the keyboard source, which may place the system's input
  method's candidates beside the field. A game that edits text without ui says it with
  `input.WriteEditedTextFields`' `SetArea`.
- **The field edited stays clear of the on-screen keyboard.** While the keyboard covers part of
  the window, ui first scrolls the field's scroll areas so that it shows above what is covered, as
  `ScrollIntoView` does. Where that is not enough, it moves the field's root up by what is left, and
  the root lies where it is laid out again once editing ends. A root that is `CoverScreen` never
  moves, and a field clear of the keyboard moves nothing. The keyboard tells what it covers once it
  has opened, so this follows by an update.

Characters arrive as the keyboard's layout and input method commit them, with no control
characters and no line breaks but those Enter makes in a multi-line field. A text of the game's with
line breaks shows them in any.

## Where an element is

`ui.Interactions` is a resource of reads, and answers where an element was laid out last,
so a game can draw beside it or fly something to it:

```go
func findMenu(interactions kernel.Read[ui.Interactions[GameID]]) (m.Rect, bool) {
	return interactions.Get().Rect(menuID)
}
```

In a job of `ReactEvent` or `DeclareEvent` that is the last update's, so an element
declared for the first time is found an update later.

## Scrolling

Any element with an ID scrolls, by `ScrollY`, `ScrollX` or both. A list that scrolls is as
tall as what is in it up to its maximum, and gives up its room before what it stands beside:

```go
func declareLog(tree ui.Tree[GameID], lines []string) {
	log := tree.Vertical().ID(logID).ScrollY().MaxHeight(300).Padding(8).GapY(2).
		Visual(ui.Color(ui.ColorParams{Color: m.Color{A: 0.8}}))
	for _, line := range lines {
		log.Children(tree.Label(ui.TextParams{Text: line, WordWrapping: true}))
	}
	tree.Add(layerMenu, log)
	// Past the end stands for the end, so the log follows it.
	tree.ScrollTo(logID, m.Vec2{Y: math.MaxFloat32})
}
```

- What is in it is never shrunk along an axis it scrolls, and goes by the box that shows: a
  child's `HeightRel(1)` fills that, a line wraps at it, and an edge counts from it.
- Its children move, a label's text and an image's picture too, cut to its whole rectangle, its
  padding and all. Its panel stays, and so does a child with `IgnoreLayout`, as a badge at its
  corner. A game's own visual that draws in `ContentBox` gives its entries
  `element.ContentClip.Or(m.Rect{})` as their clip.
- A row scrolled wholly out of sight is laid out but not drawn, so a long list records only
  what shows. A glow or a shadow its visual draws past its box goes with it: art that must
  show while any of it can is an element as large as the art.
- The wheel and a touchpad scroll the area under the pointer, or, where it is at its end, the
  one around it. Shift turns the wheel sideways, in a window without the focus too where the
  system tells of it there, and so does an area that scrolls sideways where
  no area under the pointer has anything to scroll vertically, in it or around it. The wheel
  over any element is the interface's, so a game that zooms by it asks `IsPointerTaken` first.
  Notches glide over `Config.ScrollGlide`.
- `DragScroll` has the left button drag its content, as on a touch screen, from a button in it
  too, which is told of `InteractionCancel` in place of the click. What is `Draggable` in it is
  dragged itself instead, and a text field selects. Content released as it moves coasts for `Config.ScrollCoast`, and a
  press that stops it clicks nothing.
- `ScrollbarY` and `ScrollbarX` give it a scrollbar, of a track and a thumb of the game's own:

```go
func addScrollbar(tree ui.Tree[GameID], list ui.Element[GameID]) ui.Element[GameID] {
	return list.PaddingRight(20).ScrollbarY(
		tree.ColorPanel(ui.ColorParams{Color: m.NewColorSrgb8(40, 44, 52, 255)}).Width(16).Padding(3),
		tree.ColorPanel(ui.ColorParams{Color: m.NewColorSrgb8(110, 118, 132, 255)}).MinHeight(24).
			StateParams(ui.VisualStateFlagHovered, ui.ColorParams{Color: m.NewColorSrgb8(150, 158, 172, 255)}).
			StateParams(ui.VisualStateFlagPressed, ui.ColorParams{Color: m.NewColorSrgb8(90, 140, 220, 255)}),
	)
}
```

  - It shows only while there is something to scroll, over the content at the area's right, or
    bottom, sizing nothing: the padding here keeps it off the content. It is as thick as its
    track, and the thumb as the track's content box.
  - The thumb is as long as what shows is of the content, and no shorter than the minimum set on
    it, or than the track is thick where none is. With both bars, each stops short of the other.
  - The thumb is dragged at once, and a press on the track brings the thumb's middle to the
    pointer. They are hovered and pressed apart from the area.
  - What happens to them is told of by the area's ID, with `Interaction.Part` saying which it is.
    `Has`, `Clicked` and a `HoverTracker` are for the area itself. A track or a thumb with an ID
    of its own panics.
- The right stick scrolls the area around what has [focus](#focus), each axis the innermost that
  has anything to scroll along it, the area with focus itself included. At its end it passes
  nothing on.
  `NavigationPageUp` and `NavigationPageDown`, which the game binds in `ui.FocusKeys`, scroll it
  by as much as shows.
- A `Focusable` area with nothing inside that focus could move onto, such as a long text, is
  scrolled by the directions while it has focus, a notch at a time, and from its end they move
  focus on.
- `tree.ScrollTo(id, position)` moves it and `tree.ScrollIntoView(id)` has every area around an
  element glide until it shows it, both by this update's layout and from any task that takes a
  tree: what was added just now can be shown, and an area declared later is moved then. They
  belong in a job of `DeclareEvent`, as `Add` does.
- `ScrollPosition` of `ui.Interactions` answers where it is and how far it can go, as the last
  update laid it out. ui keeps where it is while it is not declared.
- A disabled area is scrolled by the game's calls alone, and one with no ID stays at its start
  and is reported.

## Inspections

A tool asks for an inspection of a frame through `ui.Inspector`, a task parameter, and reads
it in a task off `InspectedEvent` joined into the out dependency:

```go
func requestInspection(_ *kernel.Kernel, _ kernel.NoArg, inspector ui.Inspector[GameID]) kernel.NoResult {
	inspector.RequestInspection()
	return kernel.NoResult{}
}

func logInspection(_ *kernel.Kernel, event ui.InspectedEvent, inspector ui.Inspector[GameID]) kernel.NoResult {
	if inspection, err := inspector.ReadInspection(event); err == nil {
		log.Print(inspection)
		log.Print(inspection.Canvas)
	}
	return kernel.NoResult{}
}

func subscribeInspection(configurator *kernel.Configurator) {
	logTask := configurator.RegisterTask1(logInspection)
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.InspectedEvent) (ui.InspectedEvent, kernel.JobHandle) {
		return event, ex.Schedule(logTask, event, in).Handle()
	})
}
```

It is of the first frame to begin after the request, or of a later one where canvas is
already asked for an inspection. Asked for while an update reacts or declares, that frame may
begin before the update is laid out and show the one before: a tree's `Update` tells which.
Asked for while a frame is recorded, it is of the next. Every other frame pays one check.

An `Inspection` holds each task's tree: the camera it is seen through and the window, the
update and the screen it was laid out on, and its elements in one list, a parent before its
children. An element has what was set on it, its ID, the sizes layout found, and where it
came to lie, in the screen's units and in its window's points, as the pointer's place is
given, and `IsOutOfSight` where that left it undrawn. Its `Entries` names the canvas entries its visual drew, which are in `Canvas`,
canvas's inspection of the same frame, under that `CommandListIndex`, from `From` up to
`To`. `Canvas.Render` is render's. The reports ui logged since the request are there too.
Printed, it is an indented tree:

```
frame 41

  tree 0, laid out in update 41, seen in window {1} by a camera of order 2147483646 and layers 1000–2147483646
    screen (0, 0) 400×300, 1 px/unit
    overlay id 1 at (100, 100) 200×100, layer 1000, drawn 0
        · Visual(ui.colorVisual, ui.ColorParams) Width(200) Height(100) AlignX(AlignCenter) AlignY(AlignCenter)
        · content 0×0, least 0×0; exact 200×100, least 0×0; height before widths 100; containing width 400; containing height 300
        · in its window at (100, 100) 200×100
        · drew canvas entry 0 of command list 1
```

A game that lists mcp offers an agent `ui_inspection`, which asks for the next frame's
inspection and answers its text, `Inspection.String` under the heading `# ui inspection`,
then canvas's under `# canvas inspection` and render's under `# render inspection`, with the
frame's `tick` and `interpolatedTick`: inline, or written to any absolute path the agent names.
A call while another waits shares its frame, it is never answered by a frame written down
before it, and one that no frame serves within 2 s answers that the game may be minimised,
paused or not rendering. While the updates are paused, the trees show the last layout. It
never steps or changes the game, and a game of any ID type gets it with nothing to set up.

## Reports

A mistake the caller can check panics. One found while running is a `ui.Report`, logged
through `LogErr` once and carried past:

| Kind | What |
|---|---|
| `ReportKindDeclaredOutsideEvent` | a root added, a camera given, focus asked for or cleared, or an area told to scroll, while no update declares |
| `ReportKindLayerNotTaken` | an element on a layer its tree's camera does not take |
| `ReportKindCameraUneven` | a camera that is turned, mirrored or stretched |
| `ReportKindFocusOnTexture` | focus asked for, or cleared, in a tree drawn into a texture |
| `ReportKindScrollAreaWithoutID` | an element that scrolls and has no ID |
| `ReportKindFocusKeeperWithoutID` | an element declared with `KeepFocusInside` and no ID |

## Testing with uitest

`uitest` runs ui in a real kernel on render's fake GPU. A test hands it a function that
declares a screen, and each `Step` runs one update and draws one frame:

```go
func TestTheMenuIsCentred(t *testing.T) {
	h := uitest.NewHarness[GameID](t)
	h.Spawn(nil, nil, nil)
	h.OpenWindow(platform.Size{Width: 400, Height: 300})
	h.Declare(func(tree ui.Tree[GameID]) {
		tree.Add(0, tree.ColorPanel(ui.ColorParams{}).ID(menuID).Width(200).Height(100).
			AlignX(ui.AlignCenter).AlignY(ui.AlignCenter))
	})

	h.Step()

	if rect, found := h.Rect(menuID); !found || rect != (m.Rect{X: 100, Y: 100, Width: 200, Height: 100}) {
		t.Errorf("the menu lies at %+v", rect)
	}
}
```

What the player does waits for the next `Step`. `Click` clicks an element by its ID, and
fails the test where something else would get the click: a panel over it, or nothing, where
its middle is cut away. `Hover` moves the pointer onto one, and fails as `Click` does.
`Type` types into a text field, clicking it first where it is not edited, which places the caret at
its middle, or behind a text that ends before, and `Editing` answers which one is. `KeyboardMouse`
is the rest of what a keyboard and mouse do, `Gamepads` what gamepads do, `Focused` what has focus,
and `Interactions` what each update's game was told. `Drag` and `DragOnto` press an element and move
the pointer, and the drag is on until `Drop`; `SetFocused` takes the window's focus away;
`Windows` and `OnScreenKeyboard` answer the headless windows and on-screen keyboard, for a safe
area or a covered area; and `CursorShape` answers the cursor's shape:

```go
func TestStartIsClicked(t *testing.T) {
	h := uitest.NewHarness[GameID](t)
	h.Spawn(nil, nil, nil)
	h.OpenWindow(platform.Size{Width: 400, Height: 300})
	h.Declare(func(tree ui.Tree[GameID]) { tree.Add(0, declareStart(tree, true)) })
	h.Step()
	h.Click(startID)

	h.Step()

	if told := h.Interactions()[1]; len(told) < 3 || told[2].Kind != ui.InteractionClick {
		t.Errorf("the click was told of as %+v", told)
	}
}
```

```go
func TestTheMapIsDragged(t *testing.T) {
	var state Map
	h := uitest.NewHarness[GameID](t)
	h.Spawn(nil, nil, nil)
	h.OpenWindow(platform.Size{Width: 400, Height: 300})
	h.Declare(func(tree ui.Tree[GameID]) {
		tree.Add(0, tree.NewElement().ID(mapID).Width(100).Height(100).Draggable().Left(state.Offset.X))
	})
	h.Step()
	h.Drag(mapID, platform.Point{X: 30})
	h.Step()
	h.Drop()

	h.Step()

	if told := h.Interactions()[2]; len(told) == 0 || told[0].Kind != ui.InteractionDragEnd {
		t.Errorf("the drop was told of as %+v", told)
	}
}
```

A test of the game's own plugins lists them in `Spawn`. `Inspections` answers each frame
in ui's words, what layout made of every element, and `Rect` reads the last of them.
`Frames` answers what each frame drew in canvas's words. The test fails on any error the kernel logs, a `ui.Report` among
them, unless it named its kind with `ExpectReport`.

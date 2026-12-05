package ui

import (
	"cmp"
	"fmt"
	"math"
	"runtime"
	"time"

	"github.com/dvoyni/cog/kernel"
	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
)

// PluginName is ui's plugin name.
const PluginName kernel.PluginName = "ui"

// The defaults are what a Config's StickThreshold and StickScrollSpeed of zero stand for.
const (
	defaultStickThreshold   = 0.5
	defaultStickScrollSpeed = 800
)

// Config is ui's part of the kernel's config, under PluginName.
type Config struct {
	// TreeElements is how many elements each tree starts with, zero meaning
	// 1024. A tree grows past that, allocating, as more are declared.
	TreeElements int
	// FloatingPointPosition turns whole pixels off: places and sizes are then
	// as arithmetic leaves them, where they are otherwise whole framebuffer
	// pixels.
	FloatingPointPosition bool
	// DragThreshold is how far the pointer moves from where a button was pressed, in
	// the window's points, before it drags a draggable element or content, how far apart the
	// presses of a double click may be and how far a long press may move, zero meaning 4.
	// WriteInteractions.SetDragThreshold changes it while the game runs. Below zero it panics.
	DragThreshold float32
	// DoubleClickTime is how long after the press of a click the press of another makes
	// that one a double click, zero meaning 500 ms. Below zero it panics.
	DoubleClickTime time.Duration
	// LongPressTime is how long a button is held, the pointer kept within DragThreshold of
	// where it was pressed, until it is a long press, whose release is no click, zero meaning
	// there are none. WriteInteractions.SetLongPressTime changes it while the game runs. Below
	// zero it panics.
	LongPressTime time.Duration
	// ScrollStep is how far a notch of a wheel scrolls, in the window's points, zero meaning
	// 60. Below zero, infinite and NaN it panics.
	ScrollStep float32
	// ScrollGlide is how long a scroll area glides to where a notch or ScrollIntoView sends
	// it, zero meaning 100 ms. Below zero it panics.
	ScrollGlide time.Duration
	// ScrollCoast is how long content coasts once a drag of it is released, zero meaning 500 ms.
	// Below zero it panics.
	ScrollCoast time.Duration
	// InstantScroll has a scroll area be at once where it would otherwise glide to, and stay
	// where a drag of its content is released.
	InstantScroll bool
	// AlwaysShowFocus keeps the focused look showing, which otherwise hides while the
	// pointer is in use.
	AlwaysShowFocus bool
	// FocusRepeatDelay is how long a gamepad direction, or another button FocusKeys binds,
	// is held until it moves focus again, and FocusRepeatInterval how long from then until
	// each time after, once an update at most, zero meaning 400 ms and 100 ms. A key of
	// the keyboard bound directly repeats as the system has it. Below zero they panic.
	FocusRepeatDelay    time.Duration
	FocusRepeatInterval time.Duration
	// StickThreshold is how far a stick is pushed, 1 being its end, to count as held in a
	// direction, and to begin to scroll, zero meaning 0.5. Below zero, above 1 and NaN it
	// panics.
	StickThreshold float32
	// StickScrollSpeed is how far the stick that scrolls does so in a second, pushed to its
	// end, in the window's points, zero meaning 800. Below zero, infinite and NaN it panics.
	StickScrollSpeed float32
	// CaretBlinkTime is how long a text field's caret shows, and then hides, in turn, zero
	// meaning 530 ms. Below zero it panics.
	CaretBlinkTime time.Duration
	// SteadyCaret has the caret show all the time, which otherwise blinks.
	SteadyCaret bool
	// TextDragScrollTime is how long the text of a field, selected in by a drag, takes to be moved
	// as far as the pointer is past the field's side, zero meaning 200 ms. Below zero it panics.
	TextDragScrollTime time.Duration
}

// Plugin is ui: on each metronome.UpdateEvent it applies what the player did to the
// trees laid out last, publishes ReactEvent and then DeclareEvent and lays out what was
// declared, and on each canvas.FrameEvent it draws what was laid out last. ID is the game's own type of element IDs.
type Plugin[ID comparable] struct{}

// NewPlugin returns ui for elements with IDs of type ID.
func NewPlugin[ID comparable]() *Plugin[ID] { return &Plugin[ID]{} }

// Name returns PluginName.
func (*Plugin[ID]) Name() kernel.PluginName { return PluginName }

// Dependencies names canvas, which ui draws through, platform and render, whose windows
// and textures its cameras show it on, and input, whose pointer it follows and whose keys navigate it; ui is listed
// after them, and a plugin that takes a Tree after ui.
func (*Plugin[ID]) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName, input.PluginName, render.PluginName, canvas.PluginName}
}

// Init installs Interactions, FocusKeys and Handlers, with the private state of what is
// being declared, of what the player did since the last update, of the cursor shapes shown, of
// the text fields told of as edited, of the inspection asked for and of ui_inspection's calls
// waiting, and subscribes to metronome.UpdateEvent, canvas.FrameEvent, canvas.InspectedEvent,
// input's KeyEvent, TextEvent, ScrollEvent, PointerEnterEvent and PointerLeaveEvent, platform's
// WindowClosedEvent, and its own private events delivering inspections and arming ui_inspection's
// calls; and binds ui_inspection, a read-only capability.Func, with BindSocketIfDeclared, so a
// kernel that lists no mcp runs without it. A config of another type than
// *Config is a composition error, and panics.
func (*Plugin[ID]) Init(configurator *kernel.Configurator, config any) error {
	uiConfig := kernel.PluginConfigOrDefault[Config](config)
	if !(uiConfig.StickThreshold >= 0 && uiConfig.StickThreshold <= 1) {
		panic(fmt.Sprintf("ui: Config's StickThreshold is %v, not from 0 to 1", uiConfig.StickThreshold))
	}
	if !(uiConfig.StickScrollSpeed >= 0 && uiConfig.StickScrollSpeed <= math.MaxFloat32) {
		panic(fmt.Sprintf("ui: Config's StickScrollSpeed is %v, not a finite number from 0 up", uiConfig.StickScrollSpeed))
	}
	installed := &interactions[ID]{}
	installed.state.SetDragThreshold(uiConfig.DragThreshold)
	installed.state.SetDoubleClickTime(uiConfig.DoubleClickTime)
	installed.state.SetLongPressTime(uiConfig.LongPressTime)
	installed.state.SetScrollStep(uiConfig.ScrollStep)
	installed.state.SetScrollGlide(uiConfig.ScrollGlide)
	installed.state.SetScrollCoast(uiConfig.ScrollCoast)
	installed.state.SetInstantScroll(uiConfig.InstantScroll)
	installed.state.SetAlwaysShowFocus(uiConfig.AlwaysShowFocus)
	installed.state.SetFocusRepeatDelay(uiConfig.FocusRepeatDelay)
	installed.state.SetFocusRepeatInterval(uiConfig.FocusRepeatInterval)
	installed.state.SetCaretBlinkTime(uiConfig.CaretBlinkTime)
	installed.state.SetSteadyCaret(uiConfig.SteadyCaret)
	installed.state.SetTextDragScrollTime(uiConfig.TextDragScrollTime)
	installed.state.SetWordJumpToStart(runtime.GOOS == operatingSystemWindows)
	installed.state.SetLineMoveToTextEnd(runtime.GOOS == operatingSystemMacOS)
	request := &requestedInspection{}
	configurator.InitResource(&declaringState[ID]{
		reporter:              reporter{logger: configurator.Logger(), request: request},
		treeElementCount:      uiConfig.TreeElements,
		floatingPointPosition: uiConfig.FloatingPointPosition,
	})
	configurator.InitResource[Interactions[ID]](installed)
	configurator.InitResource(&inspectionState[ID]{request: request})
	configurator.InitResource[FocusKeys](newFocusKeys())
	configurator.InitResource(&inputQueue{navigation: navigationInput{
		stickThreshold: cmp.Or(uiConfig.StickThreshold, defaultStickThreshold),
		scrollSpeed:    cmp.Or(uiConfig.StickScrollSpeed, defaultStickScrollSpeed),
	}})
	configurator.InitResource(&cursorShower{})
	configurator.InitResource(&editedTextFieldTeller{})
	configurator.InitResource(&pendingInspectionCalls{})
	collectTask := configurator.RegisterTask1(collectInput)
	applyInputTask := configurator.RegisterTask6(applyInput[ID])
	openTask := configurator.RegisterTask2(openDeclaring[ID])
	layOutTask := configurator.RegisterTask7(layOut[ID])
	exchangeTask := configurator.RegisterTask2(exchange[ID])
	showCursorsTask := configurator.RegisterTask3(showCursors[ID])
	tellEditedTextFieldsTask := configurator.RegisterTask6(tellEditedTextFields[ID])
	drawTask := configurator.RegisterTask5(draw[ID])
	matchInspectionTask := configurator.RegisterTask2(matchInspection[ID])
	dropInspectionTask := configurator.RegisterTask1(dropInspection[ID])
	armInspectionCallTask := configurator.RegisterTask2(armInspectionCall[ID])
	answerInspectionCallsTask := configurator.RegisterTask2(answerInspectionCalls[ID])
	configurator.InitResource(Handlers{
		Update: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event metronome.UpdateEvent) (metronome.UpdateEvent, kernel.JobHandle) {
			return update(ex, in, event, applyInputTask, openTask, layOutTask, exchangeTask, showCursorsTask, tellEditedTextFieldsTask)
		}),
		RecordFrame: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event canvas.FrameEvent) (canvas.FrameEvent, kernel.JobHandle) {
			return recordFrame(ex, in, event, drawTask)
		}),
		CollectKey: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event input.KeyEvent) (input.KeyEvent, kernel.JobHandle) {
			return collectKey(ex, in, event, collectTask)
		}),
		CollectText: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event input.TextEvent) (input.TextEvent, kernel.JobHandle) {
			return collectText(ex, in, event, collectTask)
		}),
		CollectScroll: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event input.ScrollEvent) (input.ScrollEvent, kernel.JobHandle) {
			return collectScroll(ex, in, event, collectTask)
		}),
		CollectPointerEnter: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event input.PointerEnterEvent) (input.PointerEnterEvent, kernel.JobHandle) {
			return collectWindowEvent(ex, in, event, engine.InputEventPointerEnter, event.Window, collectTask)
		}),
		CollectPointerLeave: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event input.PointerLeaveEvent) (input.PointerLeaveEvent, kernel.JobHandle) {
			return collectWindowEvent(ex, in, event, engine.InputEventPointerLeave, event.Window, collectTask)
		}),
		CollectWindowClose: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event platform.WindowClosedEvent) (platform.WindowClosedEvent, kernel.JobHandle) {
			return collectWindowEvent(ex, in, event, engine.InputEventWindowClose, event.Window, collectTask)
		}),
		DeliverInspection: configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event canvas.InspectedEvent) (canvas.InspectedEvent, kernel.JobHandle) {
			return deliverInspection(ex, in, event, matchInspectionTask)
		}),
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event inspectionDeliveryEvent) (inspectionDeliveryEvent, kernel.JobHandle) {
		return publishInspection(ex, in, event, answerInspectionCallsTask, dropInspectionTask)
	})
	configurator.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event inspectionCallEvent) (inspectionCallEvent, kernel.JobHandle) {
		return armInspectionCallOnEvent(ex, in, event, armInspectionCallTask)
	})
	configurator.BindSocketIfDeclared(capability.Func("inspection", inspectionDescription, inspect, capability.ReadOnly()))
	return nil
}

// Start does nothing.
func (*Plugin[ID]) Start(*kernel.Kernel) error { return nil }

// Stop does nothing.
func (*Plugin[ID]) Stop(*kernel.Kernel) error { return nil }

// Destroy does nothing.
func (*Plugin[ID]) Destroy() error { return nil }

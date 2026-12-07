//go:build amd64 || arm64

package appkit

import (
	"errors"

	"github.com/ebitengine/purego"
)

// The selectors of a window's state, its resizes, scale, minimize, focus and
// screen, looked up by loadWindowState.
var (
	selWindowDidResize, selWindowDidChangeBackingProperties uintptr
	selWindowDidBecomeKey, selWindowDidResignKey            uintptr
	selWindowDidMiniaturize, selWindowDidDeminiaturize      uintptr
	selWindowDidChangeScreen, selScreen                     uintptr
	selMiniaturize, selOrderFront                           uintptr
	selDefaultCenter, selAddObserverSelectorNameObject      uintptr
	selRemoveObserver, selPerformOnMainThread               uintptr
)

// windowStateSelectors pairs each selector variable of a window's state with
// its name.
var windowStateSelectors = []struct {
	selector *uintptr
	name     string
}{
	{&selWindowDidResize, "windowDidResize:"}, {&selWindowDidChangeBackingProperties, "windowDidChangeBackingProperties:"},
	{&selWindowDidBecomeKey, "windowDidBecomeKey:"}, {&selWindowDidResignKey, "windowDidResignKey:"},
	{&selWindowDidMiniaturize, "windowDidMiniaturize:"}, {&selWindowDidDeminiaturize, "windowDidDeminiaturize:"},
	{&selWindowDidChangeScreen, "windowDidChangeScreen:"}, {&selScreen, "screen"},
	{&selMiniaturize, "miniaturize:"}, {&selOrderFront, "orderFront:"},
	{&selDefaultCenter, "defaultCenter"}, {&selAddObserverSelectorNameObject, "addObserver:selector:name:object:"},
	{&selRemoveObserver, "removeObserver:"},
	{&selPerformOnMainThread, "performSelectorOnMainThread:withObject:waitUntilDone:"},
}

// classNSNotificationCenter is NSNotificationCenter, looked up by
// loadWindowState.
var classNSNotificationCenter uintptr

// screenParametersChanged is a retained NSString equal to AppKit's
// NSApplicationDidChangeScreenParametersNotification, made by
// loadWindowState: a notification center compares names by their text, as
// a run loop its modes.
var screenParametersChanged uintptr

// screenParametersChangedName is the text of
// NSApplicationDidChangeScreenParametersNotification, which NSApp posts as a
// screen is added, removed, or changes its mode or arrangement.
const screenParametersChangedName = "NSApplicationDidChangeScreenParametersNotification"

// loadWindowState looks up the selectors and the class of a window's state,
// and makes the notification's name, for Load, before the window delegates'
// class is registered with windowStateMethods.
func loadWindowState() error {
	for _, selector := range windowStateSelectors {
		startText()
		words[0] = cString(selector.name)
		*selector.selector = call(selRegisterName, 1)
	}
	startText()
	words[0] = cString("NSNotificationCenter")
	if classNSNotificationCenter = call(getClass, 1); classNSNotificationCenter == 0 {
		return errors.New("appkit: no class NSNotificationCenter")
	}
	pool := PushPool()
	defer PopPool(pool)
	startText()
	screenParametersChanged = send(nsString(screenParametersChangedName), selRetain)
	return nil
}

// windowStateMethods answers the window delegates' methods of a window's
// state, for registerWindowDelegate to add, each keeping a notice:
//
//   - windowDidResize:, windowDidMiniaturize: and windowDidDeminiaturize:
//     a NoticeResized, since a minimized window is 0x0;
//   - windowDidChangeBackingProperties: a NoticeRescaled;
//   - windowDidBecomeKey: and windowDidResignKey: a NoticeFocused and a
//     NoticeUnfocused;
//   - windowDidChangeScreen: a NoticeScreenChanged, also sent the screen
//     parameters' notification, which observeScreens observes with it, since
//     the plugin reads the screen again for either.
func windowStateMethods() []delegateMethod {
	var methods []delegateMethod
	for _, told := range []struct {
		selector uintptr
		kind     NoticeKind
	}{
		{selWindowDidResize, NoticeResized}, {selWindowDidMiniaturize, NoticeResized},
		{selWindowDidDeminiaturize, NoticeResized}, {selWindowDidChangeBackingProperties, NoticeRescaled},
		{selWindowDidBecomeKey, NoticeFocused}, {selWindowDidResignKey, NoticeUnfocused},
		{selWindowDidChangeScreen, NoticeScreenChanged},
	} {
		kind := told.kind
		methods = append(methods, delegateMethod{told.selector, purego.NewCallback(func(delegate, _, _ uintptr) { tell(kind, delegate) }), "v@:@"})
	}
	return methods
}

// observeScreens makes delegate observe the screen parameters' notification
// with windowDidChangeScreen:, from any sender.
func observeScreens(delegate uintptr) {
	send4(send(classNSNotificationCenter, selDefaultCenter), selAddObserverSelectorNameObject, delegate, selWindowDidChangeScreen, screenParametersChanged, 0)
}

// unobserveScreens ends every observation of delegate's.
func unobserveScreens(delegate uintptr) {
	send1(send(classNSNotificationCenter, selDefaultCenter), selRemoveObserver, delegate)
}

// MatchLayerScale sets the contentsScale of w's layer to w's backing scale,
// as OpenWindow and a NoticeRescaled ask.
func (w Window) MatchLayerScale() {
	invokeSetContentsScale.setFloat(w.layer, w.BackingScaleFactor())
}

// Minimized answers whether w is minimized into the Dock.
func (w Window) Minimized() bool {
	return boolResult(send(w.window, selIsMiniaturized))
}

// Screen answers the screen w is on, the one holding most of its frame: its
// size in points and its backing scale, and false where w is on none.
func (w Window) Screen() (width, height, scale float64, ok bool) {
	screen := send(w.window, selScreen)
	if screen == 0 {
		return 0, 0, 0, false
	}
	frame := invokeFrame.rectOf(screen)
	return frame.size.width, frame.size.height, invokeBackingScaleFactor.floatOf(screen), true
}

// Minimize minimizes w into the Dock, as its title bar's button does, which
// its delegate tells once done.
func (w Window) Minimize() {
	send1(w.window, selMiniaturize, 0)
}

// Restore restores w from the Dock and shows it, with orderFront:, as
// bringing it forward does, which its delegate tells before the call
// returns. It does not use deminiaturize:, a click on w's Dock tile, whose
// restore waits on the Dock's animation, which GitHub's macOS runner never
// finished in 5s for a window minimized while hidden.
func (w Window) Restore() {
	send1(w.window, selOrderFront, 0)
}

// TellFocus has w's delegate sent windowDidBecomeKey:, or
// windowDidResignKey: when focused is false, as AppKit does as w becomes the
// key window or stops being it, for a test to make a change of focus that
// AppKit makes for no application it does not activate, as one started
// unattended. It is performed on the main thread's run loop, which the pump
// runs once the events posted before it are read, so it falls in order
// after them, as AppKit tells it.
func (w Window) TellFocus(focused bool) {
	selector := selWindowDidResignKey
	if focused {
		selector = selWindowDidBecomeKey
	}
	send3(w.delegate, selPerformOnMainThread, selector, 0, 0)
}

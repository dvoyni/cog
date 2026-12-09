//go:build amd64 || arm64

package appkit

import (
	"errors"
	"fmt"
	"runtime"
	"sync"

	"github.com/ebitengine/purego"
)

// The selectors the binding sends, looked up by Load.
var (
	selAlloc, selNew, selRetain, selRelease                                       uintptr
	selStringWithUTF8String, selStringByAppendingString                           uintptr
	selProcessInfo, selProcessName                                                uintptr
	selSharedApplication, selSetActivationPolicy, selFinishLaunching              uintptr
	selMainMenu, selSetMainMenu, selAddItem, selSetSubmenu                        uintptr
	selInitWithTitleActionKeyEquivalent                                           uintptr
	selHide, selTerminate                                                         uintptr
	selDistantPast, selNextEvent, selSendEvent                                    uintptr
	selInstanceMethodSignatureForSelector, selInvocationWithMethodSignature       uintptr
	selSetSelector, selSetArgumentAtIndex, selInvokeWithTarget, selGetReturnValue uintptr
	selInitWithContentRect, selSetReleasedWhenClosed, selSetTabbingMode           uintptr
	selSetCollectionBehavior, selSetAcceptsMouseMovedEvents, selSetTitle          uintptr
	selSetDelegate, selContentView, selSetContentView, selCenter                  uintptr
	selMakeKeyAndOrderFront, selClose, selPerformClose                            uintptr
	selSetLayer, selSetWantsLayer, selFrame, selBackingScaleFactor                uintptr
	selSetContentsScale, selWindowShouldClose                                     uintptr
	selTitle, selLengthOfBytesUsingEncoding, selGetCStringMaxLengthEncoding       uintptr
	selOrderOut, selIsVisible, selIsMiniaturized, selStyleMask                    uintptr
	selActivateIgnoringOtherApps, selActivate, selInstancesRespondToSelector      uintptr
	selToggleFullScreen, selSetFrameDisplay, selFrameRectForContentRect           uintptr
	selWindowWillEnterFullScreen, selWindowDidEnterFullScreen                     uintptr
	selWindowWillExitFullScreen, selWindowDidExitFullScreen                       uintptr
	selWindowDidFailToEnterFullScreen, selWindowDidFailToExitFullScreen           uintptr
	selType, selWindow, selLocationInWindow, selDeltaX, selDeltaY                 uintptr
	selScrollingDeltaX, selScrollingDeltaY, selHasPreciseScrollingDeltas          uintptr
	selButtonNumber, selModifierFlags                                             uintptr
	selInitWithRectOptionsOwnerUserInfo, selAddTrackingArea                       uintptr
	selMethodSignatureForSelector, selWindowNumber, selPostEventAtStart           uintptr
	selCGEvent, selEventWithCGEvent                                               uintptr
	selMouseEventWithType, selEnterExitEventWithType                              uintptr
	selKeyDown, selKeyUp, selSetNextResponder                                     uintptr
)

// selectors pairs each selector variable with its name.
var selectors = []struct {
	selector *uintptr
	name     string
}{
	{&selAlloc, "alloc"}, {&selNew, "new"}, {&selRetain, "retain"}, {&selRelease, "release"},
	{&selStringWithUTF8String, "stringWithUTF8String:"}, {&selStringByAppendingString, "stringByAppendingString:"},
	{&selProcessInfo, "processInfo"}, {&selProcessName, "processName"},
	{&selSharedApplication, "sharedApplication"}, {&selSetActivationPolicy, "setActivationPolicy:"},
	{&selFinishLaunching, "finishLaunching"},
	{&selMainMenu, "mainMenu"}, {&selSetMainMenu, "setMainMenu:"}, {&selAddItem, "addItem:"},
	{&selSetSubmenu, "setSubmenu:"}, {&selInitWithTitleActionKeyEquivalent, "initWithTitle:action:keyEquivalent:"},
	{&selHide, "hide:"}, {&selTerminate, "terminate:"},
	{&selDistantPast, "distantPast"}, {&selNextEvent, "nextEventMatchingMask:untilDate:inMode:dequeue:"},
	{&selSendEvent, "sendEvent:"},
	{&selInstanceMethodSignatureForSelector, "instanceMethodSignatureForSelector:"},
	{&selInvocationWithMethodSignature, "invocationWithMethodSignature:"},
	{&selSetSelector, "setSelector:"}, {&selSetArgumentAtIndex, "setArgument:atIndex:"},
	{&selInvokeWithTarget, "invokeWithTarget:"}, {&selGetReturnValue, "getReturnValue:"},
	{&selInitWithContentRect, "initWithContentRect:styleMask:backing:defer:"},
	{&selSetReleasedWhenClosed, "setReleasedWhenClosed:"}, {&selSetTabbingMode, "setTabbingMode:"},
	{&selSetCollectionBehavior, "setCollectionBehavior:"}, {&selSetAcceptsMouseMovedEvents, "setAcceptsMouseMovedEvents:"},
	{&selSetTitle, "setTitle:"}, {&selSetDelegate, "setDelegate:"}, {&selContentView, "contentView"},
	{&selSetContentView, "setContentView:"}, {&selCenter, "center"},
	{&selMakeKeyAndOrderFront, "makeKeyAndOrderFront:"}, {&selClose, "close"}, {&selPerformClose, "performClose:"},
	{&selSetLayer, "setLayer:"}, {&selSetWantsLayer, "setWantsLayer:"}, {&selFrame, "frame"},
	{&selBackingScaleFactor, "backingScaleFactor"},
	{&selSetContentsScale, "setContentsScale:"},
	{&selWindowShouldClose, "windowShouldClose:"},
	{&selTitle, "title"}, {&selLengthOfBytesUsingEncoding, "lengthOfBytesUsingEncoding:"},
	{&selGetCStringMaxLengthEncoding, "getCString:maxLength:encoding:"},
	{&selOrderOut, "orderOut:"}, {&selIsVisible, "isVisible"}, {&selIsMiniaturized, "isMiniaturized"},
	{&selStyleMask, "styleMask"},
	{&selActivateIgnoringOtherApps, "activateIgnoringOtherApps:"}, {&selActivate, "activate"},
	{&selInstancesRespondToSelector, "instancesRespondToSelector:"},
	{&selToggleFullScreen, "toggleFullScreen:"}, {&selSetFrameDisplay, "setFrame:display:"},
	{&selFrameRectForContentRect, "frameRectForContentRect:"},
	{&selWindowWillEnterFullScreen, "windowWillEnterFullScreen:"}, {&selWindowDidEnterFullScreen, "windowDidEnterFullScreen:"},
	{&selWindowWillExitFullScreen, "windowWillExitFullScreen:"}, {&selWindowDidExitFullScreen, "windowDidExitFullScreen:"},
	{&selWindowDidFailToEnterFullScreen, "windowDidFailToEnterFullScreen:"},
	{&selWindowDidFailToExitFullScreen, "windowDidFailToExitFullScreen:"},
	{&selType, "type"}, {&selWindow, "window"}, {&selLocationInWindow, "locationInWindow"},
	{&selDeltaX, "deltaX"}, {&selDeltaY, "deltaY"},
	{&selScrollingDeltaX, "scrollingDeltaX"}, {&selScrollingDeltaY, "scrollingDeltaY"},
	{&selHasPreciseScrollingDeltas, "hasPreciseScrollingDeltas"},
	{&selButtonNumber, "buttonNumber"}, {&selModifierFlags, "modifierFlags"},
	{&selInitWithRectOptionsOwnerUserInfo, "initWithRect:options:owner:userInfo:"},
	{&selAddTrackingArea, "addTrackingArea:"},
	{&selMethodSignatureForSelector, "methodSignatureForSelector:"}, {&selWindowNumber, "windowNumber"},
	{&selPostEventAtStart, "postEvent:atStart:"}, {&selCGEvent, "CGEvent"}, {&selEventWithCGEvent, "eventWithCGEvent:"},
	{&selMouseEventWithType, "mouseEventWithType:location:modifierFlags:timestamp:windowNumber:context:eventNumber:clickCount:pressure:"},
	{&selEnterExitEventWithType, "enterExitEventWithType:location:modifierFlags:timestamp:windowNumber:context:eventNumber:trackingNumber:userData:"},
	{&selKeyDown, "keyDown:"}, {&selKeyUp, "keyUp:"}, {&selSetNextResponder, "setNextResponder:"},
}

// The classes the binding uses, looked up by Load.
var (
	classNSObject, classNSString, classNSProcessInfo, classNSApplication uintptr
	classNSDate, classNSMenu, classNSMenuItem, classNSInvocation         uintptr
	classNSWindow, classNSView, classCAMetalLayer                        uintptr
	classNSEvent, classNSTrackingArea, classNSResponder                  uintptr
)

// classes pairs each class variable with its name.
var classes = []struct {
	class *uintptr
	name  string
}{
	{&classNSObject, "NSObject"}, {&classNSString, "NSString"}, {&classNSProcessInfo, "NSProcessInfo"},
	{&classNSApplication, "NSApplication"}, {&classNSDate, "NSDate"}, {&classNSMenu, "NSMenu"},
	{&classNSMenuItem, "NSMenuItem"}, {&classNSInvocation, "NSInvocation"}, {&classNSWindow, "NSWindow"},
	{&classNSView, "NSView"}, {&classCAMetalLayer, "CAMetalLayer"},
	{&classNSEvent, "NSEvent"}, {&classNSTrackingArea, "NSTrackingArea"}, {&classNSResponder, "NSResponder"},
}

// The invocations of the messages with a float argument or result, made by
// Load.
var (
	invokeInitWithContentRect invocation
	invokeFrame               invocation
	invokeBackingScaleFactor  invocation
	invokeSetContentsScale    invocation
	invokeSetFrameDisplay     invocation
	invokeFrameRectForContent invocation

	invokeLocationInWindow                 invocation
	invokeDeltaX, invokeDeltaY             invocation
	invokeScrollingDeltaX                  invocation
	invokeScrollingDeltaY                  invocation
	invokeInitWithRectOptionsOwnerUserInfo invocation
)

// defaultRunLoopMode is a retained NSString equal to Foundation's
// NSDefaultRunLoopMode, made by Load: a run loop compares its modes by their
// text, so this one string names the mode with no data symbol read through a
// pointer.
var defaultRunLoopMode uintptr

// defaultRunLoopModeName is the text of NSDefaultRunLoopMode, Core
// Foundation's kCFRunLoopDefaultMode.
const defaultRunLoopModeName = "kCFRunLoopDefaultMode"

// windowDelegateClass is the class of the window delegates, registered by
// Load once per process, and windowDelegateTag its ivar holding the tag of
// the window a delegate is of.
var windowDelegateClass, windowDelegateTag uintptr

// windowDelegateClassName names the window delegates' class, which the
// runtime holds once per process.
const windowDelegateClassName = "CogHostWindowDelegate"

// loaded makes Load run once per process, and loadErr is what it answered.
var (
	loaded  sync.Once
	loadErr error
)

// Load loads the system's libraries, finds the runtime's functions, the
// selectors and classes, makes the invocations, and registers the Go
// methods, once per process, answering why it could not. It may run on any
// thread, before any other call of the binding's.
func Load() error {
	loaded.Do(func() { loadErr = load() })
	return loadErr
}

// load is Load's work.
func load() error {
	libObjC, err := library(libObjCPath)
	if err != nil {
		return err
	}
	for _, path := range []string{foundationPath, appKitPath, quartzCorePath} {
		if _, err := library(path); err != nil {
			return err
		}
	}
	runtimeFunctions := []struct {
		function *uintptr
		name     string
	}{
		{&msgSend, "objc_msgSend"}, {&autoreleasePoolPush, "objc_autoreleasePoolPush"},
		{&autoreleasePoolPop, "objc_autoreleasePoolPop"}, {&objectGetIvar, "object_getIvar"},
		{&objectSetIvar, "object_setIvar"}, {&selRegisterName, "sel_registerName"},
		{&getClass, "objc_getClass"}, {&allocateClassPair, "objc_allocateClassPair"},
		{&addIvar, "class_addIvar"}, {&addMethod, "class_addMethod"},
		{&registerClassPair, "objc_registerClassPair"}, {&getInstanceVariable, "class_getInstanceVariable"},
		{&getProtocol, "objc_getProtocol"}, {&addProtocol, "class_addProtocol"},
	}
	for _, function := range runtimeFunctions {
		if *function.function, err = symbol(libObjC, function.name); err != nil {
			return err
		}
	}
	startText()
	for _, selector := range selectors {
		words[0] = cString(selector.name)
		*selector.selector = call(selRegisterName, 1)
	}
	for _, class := range classes {
		words[0] = cString(class.name)
		if *class.class = call(getClass, 1); *class.class == 0 {
			return fmt.Errorf("appkit: no class %s", class.name)
		}
	}
	// An autorelease pool is popped on the thread that pushed it, and Load
	// may run on any goroutine, which may move between threads meanwhile.
	runtime.LockOSThread()
	defer runtime.UnlockOSThread()
	pool := PushPool()
	defer PopPool(pool)
	startText()
	defaultRunLoopMode = send(nsString(defaultRunLoopModeName), selRetain)
	for _, made := range []struct {
		invocation *invocation
		class      uintptr
		selector   uintptr
	}{
		{&invokeInitWithContentRect, classNSWindow, selInitWithContentRect},
		{&invokeFrame, classNSView, selFrame},
		{&invokeBackingScaleFactor, classNSWindow, selBackingScaleFactor},
		{&invokeSetContentsScale, classCAMetalLayer, selSetContentsScale},
		{&invokeSetFrameDisplay, classNSWindow, selSetFrameDisplay},
		{&invokeFrameRectForContent, classNSWindow, selFrameRectForContentRect},
		{&invokeLocationInWindow, classNSEvent, selLocationInWindow},
		{&invokeDeltaX, classNSEvent, selDeltaX}, {&invokeDeltaY, classNSEvent, selDeltaY},
		{&invokeScrollingDeltaX, classNSEvent, selScrollingDeltaX},
		{&invokeScrollingDeltaY, classNSEvent, selScrollingDeltaY},
		{&invokeInitWithRectOptionsOwnerUserInfo, classNSTrackingArea, selInitWithRectOptionsOwnerUserInfo},
	} {
		if *made.invocation = newInvocation(made.class, made.selector); *made.invocation == 0 {
			return errors.New("appkit: a method a window or the mouse needs is missing")
		}
	}
	setWindowArguments()
	setTrackingArguments()
	if err := loadKeyboard(); err != nil {
		return err
	}
	if err := loadWindowState(); err != nil {
		return err
	}
	if err := registerWindowDelegate(); err != nil {
		return err
	}
	if err := registerApplicationDelegate(); err != nil {
		return err
	}
	if err := loadText(); err != nil {
		return err
	}
	if err := loadPowerAssertions(); err != nil {
		return err
	}
	return loadCursors()
}

// The runtime's functions Load alone calls.
var (
	selRegisterName, getClass, allocateClassPair, addIvar uintptr
	addMethod, registerClassPair, getInstanceVariable     uintptr
	getProtocol, addProtocol                              uintptr
)

// delegateMethod is a Go method of the window delegates': its selector, its
// implementation, a purego callback, and its type encoding.
type delegateMethod struct {
	selector, implementation uintptr
	types                    string
}

// addMethodTo adds method to class, answering whether the runtime took it.
func addMethodTo(class uintptr, method delegateMethod) bool {
	words[0], words[1], words[2], words[3] = class, method.selector, method.implementation, cString(method.types)
	return boolResult(call(addMethod, 4))
}

// registerWindowDelegate registers the window delegates' class, of
// NSResponder with a tag ivar, and its Go methods: a delegate is also the
// end of its window's responder chain, whose keyDown: and keyUp: take a key
// no menu item and no view took, as SDL's window listener does, so that it
// reaches no noResponderFor:, which beeps.
func registerWindowDelegate() error {
	startText()
	words[0], words[1], words[2] = classNSResponder, cString(windowDelegateClassName), 0
	class := call(allocateClassPair, 3)
	if class == 0 {
		return fmt.Errorf("appkit: registering %s", windowDelegateClassName)
	}
	const wordAlignment = 3 // log2 of a word's size
	words[0], words[1], words[2], words[3], words[4] = class, cString("tag"), 8, wordAlignment, cString("Q")
	if !boolResult(call(addIvar, 5)) {
		return fmt.Errorf("appkit: adding %s's tag", windowDelegateClassName)
	}
	began, ended := purego.NewCallback(windowFullscreenBegan), purego.NewCallback(windowFullscreenEnded)
	took := purego.NewCallback(takeKey)
	for _, method := range append([]delegateMethod{
		{selWindowShouldClose, purego.NewCallback(windowShouldClose), "c@:@"},
		{selKeyDown, took, "v@:@"},
		{selKeyUp, took, "v@:@"},
		{selWindowWillEnterFullScreen, began, "v@:@"},
		{selWindowWillExitFullScreen, began, "v@:@"},
		{selWindowDidEnterFullScreen, ended, "v@:@"},
		{selWindowDidExitFullScreen, ended, "v@:@"},
		{selWindowDidFailToEnterFullScreen, ended, "v@:@"},
		{selWindowDidFailToExitFullScreen, ended, "v@:@"},
	}, windowStateMethods()...) {
		if !addMethodTo(class, method) {
			return fmt.Errorf("appkit: adding %s's methods", windowDelegateClassName)
		}
	}
	words[0] = class
	call(registerClassPair, 1)
	words[0], words[1] = class, cString("tag")
	windowDelegateClass, windowDelegateTag = class, call(getInstanceVariable, 2)
	return nil
}

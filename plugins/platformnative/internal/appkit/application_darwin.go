//go:build amd64 || arm64

package appkit

// application is NSApp, and distantPast [NSDate distantPast], both kept by
// StartApplication.
var application, distantPast uintptr

// launched is set once StartApplication has finished launching the
// application, which happens once per process.
var launched bool

// activationPolicyRegular is NSApplicationActivationPolicyRegular: an
// ordinary application, with a Dock icon and a menu bar, which a binary
// started from a terminal becomes.
const activationPolicyRegular = 0

// eventMaskAny is NSEventMaskAny.
const eventMaskAny = ^uintptr(0)

// StartApplication makes the application, run without [NSApp run]: the
// shared application, an ordinary one, given a main menu of Hide and Quit
// unless it has one and the binding's delegate, then finished launching and
// its queue read once, leaving it as it is, press-and-hold registered on, and
// the keyboard layout's notification observed, once per process: until its
// queue is read once, AppKit holds back an event posted to it. Every kernel
// the process spawns shares it.
func StartApplication() {
	pool := PushPool()
	defer PopPool(pool)
	application = send(classNSApplication, selSharedApplication)
	distantPast = send(classNSDate, selDistantPast)
	if launched {
		return
	}
	send1(application, selSetActivationPolicy, activationPolicyRegular)
	if send(application, selMainMenu) == 0 {
		send1(application, selSetMainMenu, newMainMenu())
	}
	setApplicationDelegate()
	send(application, selFinishLaunching)
	send4(application, selNextEvent, eventMaskAny, distantPast, defaultRunLoopMode, 0)
	canActivate = boolResult(send1(classNSApplication, selInstancesRespondToSelector, selActivate))
	makeCursors()
	makeTextInput()
	observeLayout()
	launched = true
}

// newMainMenu answers the main menu: a bar of one menu, the application's,
// of Hide (⌘H) and Quit (⌘Q), titled after the process, Quit sending NSApp
// terminate:.
func newMainMenu() uintptr {
	startText()
	name := send(send(classNSProcessInfo, selProcessInfo), selProcessName)
	bar := send(classNSMenu, selNew)
	item := send(classNSMenuItem, selNew)
	send1(bar, selAddItem, item)
	menu := send(classNSMenu, selNew)
	send1(menu, selAddItem, newMenuItem(send1(nsString("Hide "), selStringByAppendingString, name), selHide, "h"))
	send1(menu, selAddItem, newMenuItem(send1(nsString("Quit "), selStringByAppendingString, name), selTerminate, "q"))
	send1(item, selSetSubmenu, menu)
	return bar
}

// newMenuItem answers a menu item titled title, sending action to the first
// responder that takes it, on ⌘key.
func newMenuItem(title, action uintptr, key string) uintptr {
	item := send(classNSMenuItem, selAlloc)
	return send3(item, selInitWithTitleActionKeyEquivalent, title, action, nsString(key))
}

// NextEvent dequeues the application's next pending event, without
// waiting, and answers it, or 0 where none is pending. The event is
// autoreleased into the pool the caller pushed.
func NextEvent() uintptr {
	return send4(application, selNextEvent, eventMaskAny, distantPast, defaultRunLoopMode, 1)
}

// SendEvent hands event, which NextEvent answered, to the application, as
// [NSApp run] would.
func SendEvent(event uintptr) {
	send1(application, selSendEvent, event)
}

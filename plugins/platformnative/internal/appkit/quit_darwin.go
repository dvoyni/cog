//go:build amd64 || arm64

package appkit

import (
	"fmt"
	"slices"

	"github.com/ebitengine/purego"
)

// The selectors of a quit, looked up by registerApplicationDelegate.
var (
	selApplicationShouldTerminate, selSharedAppleEventManager uintptr
	selCurrentAppleEvent, selAttributeDescriptorForKeyword    uintptr
	selTypeCodeValue, selSuspendCurrentAppleEvent             uintptr
	selResumeWithSuspensionID                                 uintptr
)

// quitSelectors pairs each selector variable of a quit with its name.
var quitSelectors = []struct {
	selector *uintptr
	name     string
}{
	{&selApplicationShouldTerminate, "applicationShouldTerminate:"},
	{&selSharedAppleEventManager, "sharedAppleEventManager"}, {&selCurrentAppleEvent, "currentAppleEvent"},
	{&selAttributeDescriptorForKeyword, "attributeDescriptorForKeyword:"}, {&selTypeCodeValue, "typeCodeValue"},
	{&selSuspendCurrentAppleEvent, "suspendCurrentAppleEvent"}, {&selResumeWithSuspensionID, "resumeWithSuspensionID:"},
}

// classNSAppleEventManager is NSAppleEventManager, looked up by
// registerApplicationDelegate.
var classNSAppleEventManager uintptr

// applicationDelegateClass is the class of the application's delegate,
// registered by Load once per process, applicationDelegate its one instance,
// made and set by StartApplication, and appleEventManager the shared
// NSAppleEventManager, kept by StartApplication.
var applicationDelegateClass, applicationDelegate, appleEventManager uintptr

// applicationDelegateClassName names the application delegate's class,
// which the runtime holds once per process.
const applicationDelegateClassName = "CogPlatformNativeApplicationDelegate"

// AppKit's NSApplicationTerminateReply: the quit cancelled, or let through.
const (
	terminateCancel = 0
	terminateNow    = 1
)

// keyQuitReason is the Apple Event Manager's kAEQuitReason, 'why?': the
// attribute of the quit Apple event telling why the system asks it.
const keyQuitReason = 'w'<<24 | 'h'<<16 | 'y'<<8 | '?'

// reasonLogOut is kAELogOut, the quit reason of a logout.
const reasonLogOut = 'l'<<24 | 'o'<<16 | 'g'<<8 | 'o'

// sessionEndReasons are the reasons a quit Apple event tells for the end of
// the user's session: kAELogOut, kAEReallyLogOut, kAEShowRestartDialog,
// kAERestart, kAEShowShutdownDialog and kAEShutDown.
var sessionEndReasons = [...]uint32{
	reasonLogOut,
	'r'<<24 | 'l'<<16 | 'g'<<8 | 'o',
	'r'<<24 | 'r'<<16 | 's'<<8 | 't',
	'r'<<24 | 'e'<<16 | 's'<<8 | 't',
	'r'<<24 | 's'<<16 | 'd'<<8 | 'n',
	's'<<24 | 'h'<<16 | 'u'<<8 | 't',
}

// registerApplicationDelegate looks up the selectors and the class of a
// quit, and registers the application delegate's class, of NSObject, and its
// Go method, for Load.
func registerApplicationDelegate() error {
	for _, selector := range quitSelectors {
		startText()
		words[0] = cString(selector.name)
		*selector.selector = call(selRegisterName, 1)
	}
	startText()
	words[0] = cString("NSAppleEventManager")
	if classNSAppleEventManager = call(getClass, 1); classNSAppleEventManager == 0 {
		return fmt.Errorf("appkit: no class NSAppleEventManager")
	}
	startText()
	words[0], words[1], words[2] = classNSObject, cString(applicationDelegateClassName), 0
	class := call(allocateClassPair, 3)
	if class == 0 {
		return fmt.Errorf("appkit: registering %s", applicationDelegateClassName)
	}
	words[0], words[1], words[2], words[3] = class, selApplicationShouldTerminate, purego.NewCallback(applicationShouldTerminate), cString("Q@:@")
	if !boolResult(call(addMethod, 4)) {
		return fmt.Errorf("appkit: adding %s's methods", applicationDelegateClassName)
	}
	words[0] = class
	call(registerClassPair, 1)
	applicationDelegateClass = class
	return nil
}

// setApplicationDelegate makes the application's delegate and sets it, for
// StartApplication, once per process: the application keeps no reference
// to it, so the binding keeps it for good.
func setApplicationDelegate() {
	appleEventManager = send(classNSAppleEventManager, selSharedAppleEventManager)
	applicationDelegate = send(applicationDelegateClass, selNew)
	send1(application, selSetDelegate, applicationDelegate)
}

// heldSessionEnds are the suspension IDs of the quit Apple events of a
// session end the delegate suspended, which EndSession resumes, and
// endingSession is set while EndSession terminates the application.
var (
	heldSessionEnds []uintptr
	endingSession   bool
)

// applicationShouldTerminate is the application delegate's
// applicationShouldTerminate:, AppKit's question at a quit: ⌘Q, the Quit of
// the application's menu, the Dock's Quit, or the end of the user's
// session. It cancels them all but EndSession's own, and keeps a notice:
//
//   - A quit the user asks is a NoticeQuitRequested, so the game answers it
//     by closing its windows or ignores it.
//   - The end of the session is a NoticeSessionEnding, its quit Apple event
//     suspended, so the system waits for its reply until EndSession. The
//     pump runs meanwhile: answering NSTerminateLater would run AppKit's own
//     modal loop inside the pump until replyToApplicationShouldTerminate:,
//     where the game could close no window.
func applicationShouldTerminate(_, _, _ uintptr) uintptr {
	switch {
	case endingSession:
		return terminateNow
	case sessionEnding():
		heldSessionEnds = append(heldSessionEnds, send(appleEventManager, selSuspendCurrentAppleEvent))
		notices = append(notices, Notice{Kind: NoticeSessionEnding})
	default:
		notices = append(notices, Notice{Kind: NoticeQuitRequested})
	}
	return terminateCancel
}

// EndSession lets the end of the session the delegate held proceed: it
// resumes every quit Apple event it suspended, which replies to the system,
// and terminates the application, which ends the process.
func EndSession() {
	for _, held := range heldSessionEnds {
		send1(appleEventManager, selResumeWithSuspensionID, held)
	}
	heldSessionEnds = heldSessionEnds[:0]
	endingSession = true
	send1(application, selTerminate, 0)
	endingSession = false
}

// sessionEnding answers whether the Apple event AppKit is handling, if any,
// is a quit for the end of the user's session, by its kAEQuitReason: with
// no event or no reason, the messages to nil answer 0, no reason's code.
func sessionEnding() bool {
	reason := send1(send(appleEventManager, selCurrentAppleEvent), selAttributeDescriptorForKeyword, keyQuitReason)
	return slices.Contains(sessionEndReasons[:], uint32(send(reason, selTypeCodeValue)))
}

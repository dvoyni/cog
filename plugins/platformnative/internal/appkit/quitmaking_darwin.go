//go:build amd64 || arm64

package appkit

import (
	"errors"
	"fmt"
	"sync"
	"time"
	"unsafe"

	"github.com/ebitengine/purego"
)

// ⌘Q is made for platformnative's tests, as the user's keyboard makes it:
// the Q key going down and up with ⌘ held, made by NSEvent's constructor and
// posted to the application's queue with postEvent:atStart:, for the pump to
// read and hand to the application, whose main menu takes it as its Quit's
// key equivalent. Nothing reaches the window server. A key's event made from
// a CGEvent with eventWithCGEvent: is no key equivalent to the menu, so the
// constructor makes it, through an invocation for its location.

// The NSEventTypes of a key going down and up.
const (
	eventKeyDown = 10
	eventKeyUp   = 11
)

// keyCodeQ is the Q key's virtual key code, kVK_ANSI_Q.
const keyCodeQ = 0x0C

// keyEventSelectorName names NSEvent's constructor of a key's event.
const keyEventSelectorName = "keyEventWithType:location:modifierFlags:timestamp:windowNumber:context:characters:charactersIgnoringModifiers:isARepeat:keyCode:"

// invokeKeyEvent is the constructor's invocation, its arguments but the
// type set, and quitCharacters a retained NSString of "q", which it makes
// ⌘Q's events carry whatever the layout, both made by startQuitMaking.
var (
	invokeKeyEvent invocation
	quitCharacters uintptr
)

// quitMaking sets the making up once per process, and quitMakingErr is why
// it could not.
var (
	quitMaking    sync.Once
	quitMakingErr error
)

// The storage of the constructor's arguments, zeroArgument standing for
// the words zero, as for the mouse's.
var (
	keyEventType     uintptr
	keyEventLocation cgPoint
	keyEventFlags           = uintptr(FlagCommand)
	keyEventCode     uint16 = keyCodeQ
)

// startQuitMaking sets the making of ⌘Q up, once Load has loaded the
// binding, answering why it could not.
func startQuitMaking() error {
	quitMaking.Do(func() {
		if quitMakingErr = Load(); quitMakingErr != nil {
			return
		}
		pool := PushPool()
		defer PopPool(pool)
		startText()
		words[0] = cString(keyEventSelectorName)
		if invokeKeyEvent = newClassInvocation(classNSEvent, call(selRegisterName, 1)); invokeKeyEvent == 0 {
			quitMakingErr = errors.New("appkit: NSEvent's constructor of a key's event is missing")
			return
		}
		startText()
		quitCharacters = send(nsString("q"), selRetain)
		// The timestamp, the window's number, the context and the repeat are
		// zero.
		for _, index := range []int{5, 6, 7, 10} {
			invokeKeyEvent.set(index, unsafe.Pointer(&zeroArgument))
		}
		invokeKeyEvent.set(3, unsafe.Pointer(&keyEventLocation))
		invokeKeyEvent.set(4, unsafe.Pointer(&keyEventFlags))
		invokeKeyEvent.set(8, unsafe.Pointer(&quitCharacters))
		invokeKeyEvent.set(9, unsafe.Pointer(&quitCharacters))
		invokeKeyEvent.set(11, unsafe.Pointer(&keyEventCode))
	})
	return quitMakingErr
}

// PostCommandQ posts to the application's queue the Q key going down and
// up with ⌘ held, as the user's ⌘Q.
func PostCommandQ() error {
	if err := startQuitMaking(); err != nil {
		return err
	}
	pool := PushPool()
	defer PopPool(pool)
	for _, eventType := range [...]uintptr{eventKeyDown, eventKeyUp} {
		keyEventType = eventType
		invokeKeyEvent.set(2, unsafe.Pointer(&keyEventType))
		invokeKeyEvent.invoke(classNSEvent)
		invokeKeyEvent.result(unsafe.Pointer(&objectResult))
		send2(application, selPostEventAtStart, objectResult, 0)
	}
	return nil
}

// A session end is sent for platformnative's tests to another process, as
// the system's loginwindow sends it at a logout: the quit Apple event, its
// kAEQuitReason kAELogOut, sent with AESendMessage, waiting for the reply.

// The Apple Event Manager's codes of the quit Apple event and its reply.
const (
	eventClassCore     = 'a'<<24 | 'e'<<16 | 'v'<<8 | 't' // kCoreEventClass
	eventIDQuit        = 'q'<<24 | 'u'<<16 | 'i'<<8 | 't' // kAEQuitApplication
	keyErrorNumber     = 'e'<<24 | 'r'<<16 | 'r'<<8 | 'n' // keyErrorNumber
	autoGenerateReturn = ^uintptr(0)                      // kAutoGenerateReturnID, -1
	anyTransaction     = 0                                // kAnyTransactionID
	sendWaitReply      = 3                                // kAEWaitReply
	ticksPerSecond     = 60
)

// aeDesc is the Apple Event Manager's AEDesc, a descriptor's type and data.
type aeDesc struct {
	descriptorType uint32
	dataHandle     uintptr
}

// sessionEndReply is where AESendMessage writes the reply of the session
// end sent, in package storage, which never moves under a call.
var sessionEndReply aeDesc

// The selectors and the function sending a session end, found by
// SendSessionEnd once per process.
var (
	selDescriptorWithProcessIdentifier, selAppleEventWithEventClass  uintptr
	selDescriptorWithTypeCode, selSetAttributeDescriptorForKeyword   uintptr
	selAEDesc, selInitWithAEDescNoCopy, selParamDescriptorForKeyword uintptr
	selInt32Value, classNSAppleEventDescriptor, aeSendMessage        uintptr
	sending                                                          sync.Once
	sendingErr                                                       error
)

// startSending finds what SendSessionEnd needs, once Load has loaded the
// binding, answering why it could not.
func startSending() error {
	sending.Do(func() {
		if sendingErr = Load(); sendingErr != nil {
			return
		}
		for _, selector := range []struct {
			selector *uintptr
			name     string
		}{
			{&selDescriptorWithProcessIdentifier, "descriptorWithProcessIdentifier:"},
			{&selAppleEventWithEventClass, "appleEventWithEventClass:eventID:targetDescriptor:returnID:transactionID:"},
			{&selDescriptorWithTypeCode, "descriptorWithTypeCode:"},
			{&selSetAttributeDescriptorForKeyword, "setAttributeDescriptor:forKeyword:"},
			{&selAEDesc, "aeDesc"}, {&selInitWithAEDescNoCopy, "initWithAEDescNoCopy:"},
			{&selParamDescriptorForKeyword, "paramDescriptorForKeyword:"}, {&selInt32Value, "int32Value"},
		} {
			startText()
			words[0] = cString(selector.name)
			*selector.selector = call(selRegisterName, 1)
		}
		startText()
		words[0] = cString("NSAppleEventDescriptor")
		if classNSAppleEventDescriptor = call(getClass, 1); classNSAppleEventDescriptor == 0 {
			sendingErr = errors.New("appkit: no class NSAppleEventDescriptor")
			return
		}
		aeSendMessage, sendingErr = symbol(purego.RTLD_DEFAULT, "AESendMessage")
	})
	return sendingErr
}

// SendSessionEnd sends the process pid the quit Apple event of a logout,
// and waits up to timeout for its reply, answering the error the reply
// carries, 0 for none, or why it could not send it or had no reply.
func SendSessionEnd(pid int, timeout time.Duration) (int32, error) {
	if err := startSending(); err != nil {
		return 0, err
	}
	pool := PushPool()
	defer PopPool(pool)
	target := send1(classNSAppleEventDescriptor, selDescriptorWithProcessIdentifier, uintptr(pid))
	words[0], words[1], words[2], words[3] = classNSAppleEventDescriptor, selAppleEventWithEventClass, eventClassCore, eventIDQuit
	words[4], words[5], words[6] = target, autoGenerateReturn, anyTransaction
	event := call(msgSend, 7)
	send2(event, selSetAttributeDescriptorForKeyword, send1(classNSAppleEventDescriptor, selDescriptorWithTypeCode, reasonLogOut), keyQuitReason)
	sessionEndReply = aeDesc{}
	words[0], words[1], words[2], words[3] = send(event, selAEDesc), uintptr(unsafe.Pointer(&sessionEndReply)), sendWaitReply, uintptr(timeout.Seconds()*ticksPerSecond)
	if status := int16(call(aeSendMessage, 4)); status != 0 {
		return 0, fmt.Errorf("appkit: AESendMessage answered %d", status)
	}
	reply := send1(send(classNSAppleEventDescriptor, selAlloc), selInitWithAEDescNoCopy, uintptr(unsafe.Pointer(&sessionEndReply)))
	defer Release(reply)
	// With no error number, the message to nil answers 0, no error.
	return int32(send(send1(reply, selParamDescriptorForKeyword, keyErrorNumber), selInt32Value)), nil
}

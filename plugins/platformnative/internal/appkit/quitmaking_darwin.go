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
// the Q key going down and up with ⌘ held, in no window, made by PostKey
// with NSEvent's constructor and posted to the application's queue, for the
// pump to read and hand to the application, whose main menu takes it as its
// Quit's key equivalent. Nothing reaches the window server. A key's event
// made from a CGEvent with eventWithCGEvent: is no key equivalent to the
// menu, so the constructor makes it.

// keyCodeQ is the Q key's virtual key code, kVK_ANSI_Q.
const keyCodeQ = 0x0C

// PostCommandQ posts to the application's queue the Q key going down and
// up with ⌘ held, typing "q" whatever the layout, as the user's ⌘Q.
func PostCommandQ() error {
	for _, eventType := range [...]EventType{EventKeyDown, EventKeyUp} {
		if err := PostKey(Window{}, eventType, keyCodeQ, FlagCommand, false, 'q'); err != nil {
			return err
		}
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

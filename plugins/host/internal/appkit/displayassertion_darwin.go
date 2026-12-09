//go:build amd64 || arm64

package appkit

import "unsafe"

// ioKitPath is IOKit, whose power assertions keep the display awake.
const ioKitPath = "/System/Library/Frameworks/IOKit.framework/IOKit"

// The power assertion that keeps the display from sleeping, and the
// screensaver from starting, on the user's idleness, IOKit's
// kIOPMAssertPreventUserIdleDisplaySleep, and the level that turns an
// assertion on, kIOPMAssertionLevelOn.
const (
	preventUserIdleDisplaySleep = "PreventUserIdleDisplaySleep"
	assertionLevelOn            = 255
)

// IOKit's functions that make and end a power assertion, found by
// loadPowerAssertions.
var ioPMAssertionCreateWithName, ioPMAssertionRelease uintptr

// assertionResult is where IOPMAssertionCreateWithName writes the assertion
// it makes, in package storage.
var assertionResult uint32

// A DisplayAssertion is a power assertion keeping the display awake, which
// KeepDisplayAwake makes and ReleaseDisplayAssertion ends: 0 is none.
type DisplayAssertion uint32

// assertionActivity is what the assertion's name says the process does,
// after its name.
const assertionActivity = " playing a game"

// KeepDisplayAwake asserts PreventUserIdleDisplaySleep for the process,
// named for it as its menu is, by NSProcessInfo's processName, and the game
// played, as `pmset -g assertions` shows it, which keeps the display from
// sleeping and the screensaver from starting while the user is idle, as SDL
// asserts it, and answers the assertion, or 0 where IOKit refused it.
func KeepDisplayAwake() DisplayAssertion {
	pool := PushPool()
	defer PopPool(pool)
	startText()
	assertionType := nsString(preventUserIdleDisplaySleep)
	processName := send(send(classNSProcessInfo, selProcessInfo), selProcessName)
	activity := nsString(assertionActivity)
	assertionName := send1(processName, selStringByAppendingString, activity)
	words[0] = assertionType
	words[1] = assertionLevelOn
	words[2] = assertionName
	words[3] = uintptr(unsafe.Pointer(&assertionResult))
	if call(ioPMAssertionCreateWithName, 4) != 0 {
		return 0
	}
	return DisplayAssertion(assertionResult)
}

// ReleaseDisplayAssertion ends assertion, which KeepDisplayAwake made.
func ReleaseDisplayAssertion(assertion DisplayAssertion) {
	words[0] = uintptr(assertion)
	call(ioPMAssertionRelease, 1)
}

// loadPowerAssertions loads IOKit and finds its functions, answering why it
// could not.
func loadPowerAssertions() error {
	ioKit, err := library(ioKitPath)
	if err != nil {
		return err
	}
	if ioPMAssertionCreateWithName, err = symbol(ioKit, "IOPMAssertionCreateWithName"); err != nil {
		return err
	}
	ioPMAssertionRelease, err = symbol(ioKit, "IOPMAssertionRelease")
	return err
}

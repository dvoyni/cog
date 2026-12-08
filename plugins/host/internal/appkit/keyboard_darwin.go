//go:build amd64 || arm64

package appkit

import (
	"unicode/utf16"
	"unicode/utf8"
	"unsafe"

	"github.com/ebitengine/purego"
)

// The libraries of the keyboard's layout: Carbon, whose HIToolbox holds the
// Text Input Sources and the keyboard's type, CoreServices, whose
// UCKeyTranslate reads a layout, and CoreFoundation.
const (
	carbonPath         = "/System/Library/Frameworks/Carbon.framework/Carbon"
	coreServicesPath   = "/System/Library/Frameworks/CoreServices.framework/CoreServices"
	coreFoundationPath = "/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation"
)

// The NSEventTypes of the keyboard.
const (
	EventKeyDown      EventType = 10
	EventKeyUp        EventType = 11
	EventFlagsChanged EventType = 12
)

// IsKey answers whether t is one of the keyboard's types.
func (t EventType) IsKey() bool { return t >= EventKeyDown && t <= EventFlagsChanged }

// The device-dependent NSEventModifierFlags, IOKit's NX_DEVICE*KEYMASK,
// which tell the left and right modifier keys apart.
const (
	FlagDeviceLeftControl  ModifierFlags = 0x0001
	FlagDeviceLeftShift    ModifierFlags = 0x0002
	FlagDeviceRightShift   ModifierFlags = 0x0004
	FlagDeviceLeftCommand  ModifierFlags = 0x0008
	FlagDeviceRightCommand ModifierFlags = 0x0010
	FlagDeviceLeftOption   ModifierFlags = 0x0020
	FlagDeviceRightOption  ModifierFlags = 0x0040
	FlagDeviceRightControl ModifierFlags = 0x2000
)

// KeyCodeCount is how many key codes AppKit gives the keyboard's keys, the
// codes of its virtual keys, kVK_ANSI_A to kVK_UpArrow.
const KeyCodeCount = 128

// keyboardISO is HIToolbox's kKeyboardISO, the PhysicalKeyboardLayoutType
// of an ISO keyboard.
const keyboardISO = 'I'<<24 | 'S'<<16 | 'O'<<8 | ' '

// The UCKeyTranslate arguments the labels take: a key going down, with no
// dead key pending.
const (
	keyActionDown          = 0 // kUCKeyActionDown
	keyTranslateNoDeadKeys = 1 // kUCKeyTranslateNoDeadKeysMask
)

// notificationDeliverImmediately is CFNotificationSuspensionBehavior's
// DeliverImmediately: the layout's notification arrives while the
// application is hidden too.
const notificationDeliverImmediately = 4

// The selectors of the keyboard, looked up by loadKeyboard.
var (
	selKeyCode, selStringWithCharactersLength, selKeyEventWithType uintptr
	selIsHidden, selUnhide                                         uintptr
)

// keyboardSelectors pairs each selector variable of the keyboard with its
// name.
var keyboardSelectors = []struct {
	selector *uintptr
	name     string
}{
	{&selKeyCode, "keyCode"}, {&selStringWithCharactersLength, "stringWithCharacters:length:"},
	{&selKeyEventWithType, "keyEventWithType:location:modifierFlags:timestamp:windowNumber:context:characters:charactersIgnoringModifiers:isARepeat:keyCode:"},
	{&selIsHidden, "isHidden"}, {&selUnhide, "unhide:"},
}

// The functions of the layout and the layout's notification, found by
// loadKeyboard.
var (
	tisCopyCurrentKeyboardLayoutInputSource uintptr
	tisCopyCurrentKeyboardInputSource       uintptr
	tisCreateInputSourceList                uintptr
	tisGetInputSourceProperty               uintptr
	tisSelectInputSource                    uintptr
	tisEnableInputSource                    uintptr
	tisDisableInputSource                   uintptr
	lmGetKbdType, kbGetLayoutType           uintptr
	ucKeyTranslate                          uintptr
	cfRelease, cfEqual, cfDataGetBytePtr    uintptr
	cfArrayGetCount, cfArrayGetValueAtIndex uintptr
	cfBooleanGetValue                       uintptr
	cfNotificationCenterGetDistributed      uintptr
	cfNotificationCenterAddObserver         uintptr
	memoryCopy                              uintptr
)

// The CFStrings HIToolbox names its properties and its notification by,
// read from its data symbols by loadKeyboard.
var (
	propertyUnicodeKeyLayoutData uintptr
	propertyInputSourceID        uintptr
	propertyInputSourceIsEnabled uintptr
	inputSourceChanged           uintptr
)

// loadKeyboard loads the libraries of the layout and finds their functions,
// their data and the keyboard's selectors, for Load.
func loadKeyboard() error {
	carbon, err := library(carbonPath)
	if err != nil {
		return err
	}
	coreServices, err := library(coreServicesPath)
	if err != nil {
		return err
	}
	coreFoundation, err := library(coreFoundationPath)
	if err != nil {
		return err
	}
	for _, function := range []struct {
		function *uintptr
		library  uintptr
		name     string
	}{
		{&tisCopyCurrentKeyboardLayoutInputSource, carbon, "TISCopyCurrentKeyboardLayoutInputSource"},
		{&tisCopyCurrentKeyboardInputSource, carbon, "TISCopyCurrentKeyboardInputSource"},
		{&tisCreateInputSourceList, carbon, "TISCreateInputSourceList"},
		{&tisGetInputSourceProperty, carbon, "TISGetInputSourceProperty"},
		{&tisSelectInputSource, carbon, "TISSelectInputSource"},
		{&tisEnableInputSource, carbon, "TISEnableInputSource"},
		{&tisDisableInputSource, carbon, "TISDisableInputSource"},
		{&lmGetKbdType, carbon, "LMGetKbdType"}, {&kbGetLayoutType, carbon, "KBGetLayoutType"},
		{&ucKeyTranslate, coreServices, "UCKeyTranslate"},
		{&cfRelease, coreFoundation, "CFRelease"}, {&cfEqual, coreFoundation, "CFEqual"},
		{&cfDataGetBytePtr, coreFoundation, "CFDataGetBytePtr"},
		{&cfArrayGetCount, coreFoundation, "CFArrayGetCount"},
		{&cfArrayGetValueAtIndex, coreFoundation, "CFArrayGetValueAtIndex"},
		{&cfBooleanGetValue, coreFoundation, "CFBooleanGetValue"},
		{&cfNotificationCenterGetDistributed, coreFoundation, "CFNotificationCenterGetDistributedCenter"},
		{&cfNotificationCenterAddObserver, coreFoundation, "CFNotificationCenterAddObserver"},
		{&memoryCopy, purego.RTLD_DEFAULT, "memcpy"},
	} {
		if *function.function, err = symbol(function.library, function.name); err != nil {
			return err
		}
	}
	for _, data := range []struct {
		value *uintptr
		name  string
	}{
		{&propertyUnicodeKeyLayoutData, "kTISPropertyUnicodeKeyLayoutData"},
		{&propertyInputSourceID, "kTISPropertyInputSourceID"},
		{&propertyInputSourceIsEnabled, "kTISPropertyInputSourceIsEnabled"},
		{&inputSourceChanged, "kTISNotifySelectedKeyboardInputSourceChanged"},
		{&enabledSourcesChanged, "kTISNotifyEnabledKeyboardInputSourcesChanged"},
	} {
		address, err := symbol(carbon, data.name)
		if err != nil {
			return err
		}
		*data.value = readWord(address)
	}
	startText()
	for _, selector := range keyboardSelectors {
		words[0] = cString(selector.name)
		*selector.selector = call(selRegisterName, 1)
	}
	return nil
}

// wordRead is where readWord copies a word into.
var wordRead uintptr

// readWord answers the word at address, a data symbol's, copied through C's
// memcpy, since Go converts no address it did not make into a pointer.
func readWord(address uintptr) uintptr {
	words[0], words[1], words[2] = uintptr(unsafe.Pointer(&wordRead)), address, unsafe.Sizeof(wordRead)
	call(memoryCopy, 3)
	return wordRead
}

// layoutObserver is the observer of the layout's notification, its address
// the token CFNotificationCenterAddObserver keeps.
var layoutObserver byte

// layoutChanged is set by the layout's notification, and cleared by
// TakeLayoutChange.
var layoutChanged bool

// layoutNotices counts the layout's notifications, which a switch of the
// layout made for a test waits on.
var layoutNotices uint64

// observeLayout observes the selected keyboard input source's distributed
// notification, which arrives through the main run loop as the pump polls
// for events, delivered while the application is hidden too, once per
// process, from StartApplication.
func observeLayout() {
	addDistributedObserver(&layoutObserver, purego.NewCallback(func(_, _, _, _, _ uintptr) {
		layoutChanged = true
		layoutNotices++
	}), inputSourceChanged)
}

// addDistributedObserver has callback called for the distributed
// notification named name, delivered immediately, observer's address the
// token CFNotificationCenterAddObserver keeps.
func addDistributedObserver(observer *byte, callback, name uintptr) {
	words[0] = call(cfNotificationCenterGetDistributed, 0)
	words[1] = uintptr(unsafe.Pointer(observer))
	words[2] = callback
	words[3] = name
	words[4] = 0
	words[5] = notificationDeliverImmediately
	call(cfNotificationCenterAddObserver, 6)
}

// TakeLayoutChange answers whether the selected keyboard input source
// changed since the last call, as its notification told, which may tell one
// change twice.
func TakeLayoutChange() bool {
	changed := layoutChanged
	layoutChanged = false
	return changed
}

// KeyCode answers the key code of event, one of the keyboard's, its low 16
// bits, as SDL reads it.
func KeyCode(event uintptr) uint16 { return uint16(send(event, selKeyCode)) }

// IsISOKeyboard answers whether the keyboard typed on last is an ISO one, on
// which AppKit gives the key left of 1 the code of the key right of left
// Shift on an ANSI keyboard, and that key the other's, as SDL tells.
func IsISOKeyboard() bool {
	words[0] = call(lmGetKbdType, 0) & 0xFF
	return uint32(call(kbGetLayoutType, 1)) == keyboardISO
}

// translateWords is the argument slice of UCKeyTranslate, of ten arguments,
// more than words holds, reused: its last four go on the stack, where
// purego puts every argument in a word, as the four, pointers and a count,
// take.
var translateWords [10]uintptr

// The storage UCKeyTranslate writes into.
var (
	deadKeyState uint32
	typedLength  uintptr
	typedUnits   [4]uint16
)

// ReadLayout writes into typed, by key code, the character the current
// keyboard layout types on each key going down, with no modifier and no
// dead key pending, or 0 where it types none, every one where no layout
// gives Unicode data. A character beyond the Basic Multilingual Plane is
// decoded, and of several the first is kept.
func ReadLayout(typed *[KeyCodeCount]rune) {
	*typed = [KeyCodeCount]rune{}
	source := call(tisCopyCurrentKeyboardLayoutInputSource, 0)
	if source == 0 {
		return
	}
	defer cfCall1(cfRelease, source)
	words[0], words[1] = source, propertyUnicodeKeyLayoutData
	data := call(tisGetInputSourceProperty, 2)
	if data == 0 {
		return
	}
	layout := cfCall1(cfDataGetBytePtr, data)
	keyboardType := call(lmGetKbdType, 0) & 0xFF
	for code := range typed {
		deadKeyState, typedLength = 0, 0
		translateWords = [10]uintptr{
			layout, uintptr(code), keyActionDown, 0, keyboardType, keyTranslateNoDeadKeys,
			uintptr(unsafe.Pointer(&deadKeyState)), uintptr(len(typedUnits)),
			uintptr(unsafe.Pointer(&typedLength)), uintptr(unsafe.Pointer(&typedUnits[0])),
		}
		status, _, _ := purego.SyscallN(ucKeyTranslate, translateWords[:]...)
		if int32(status) != 0 || typedLength == 0 {
			continue
		}
		typed[code] = firstRune(typedUnits[:min(int(typedLength), len(typedUnits))])
	}
}

// firstRune answers the first character of units, UTF-16, or the
// replacement character where it is none.
func firstRune(units []uint16) rune {
	first := rune(units[0])
	if !utf16.IsSurrogate(first) {
		return first
	}
	if len(units) < 2 {
		return utf8.RuneError
	}
	return utf16.DecodeRune(first, rune(units[1]))
}

// cfCall1 calls fn, a Core Foundation function of one argument, with a, and
// answers its result.
func cfCall1(fn, a uintptr) uintptr {
	words[0] = a
	return call(fn, 1)
}

// takeKey is the window delegates' keyDown: and keyUp:, the end of a
// window's responder chain: it takes the key, a ⌘ chord no menu item and no
// view took, which the pump reported already, so that AppKit does not beep
// for it at noResponderFor:, as SDL's window listener takes it.
func takeKey(_, _, _ uintptr) {}

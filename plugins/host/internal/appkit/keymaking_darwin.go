//go:build amd64 || arm64

package appkit

import (
	"errors"
	"sync"
	"time"
	"unicode/utf16"
	"unsafe"

	"github.com/ebitengine/purego"
)

// The keyboard's events are made for host's tests, as the user's
// keyboard makes them, with NSEvent's constructor, given the characters they
// type through their CGEvent, which keeps them as the event is posted, and
// posted to the application's queue with postEvent:atStart:, for the pump to
// read: nothing reaches the window server, so the modifiers in force there
// stay as they are. A switch of the layout is the system's own, through the
// Text Input Sources.

// invokeKeyEvent is the constructor's invocation making the keyboard's
// events, and cgEventKeyboardSetUnicodeString Core Graphics' function giving
// an event the characters it types, set up by startKeyMaking: a posted
// event's characters are those of its CGEvent, which AppKit reads again from
// its key's code on the layout where they are none, and keeps but their
// first otherwise.
var (
	invokeKeyEvent                  invocation
	cgEventKeyboardSetUnicodeString uintptr
)

// keyMaking sets the making of keys up once per process, and keyMakingErr is
// why it could not.
var (
	keyMaking    sync.Once
	keyMakingErr error
)

// The storage of the constructor's arguments the keys' events take beside
// the mouse's: their characters, whether they repeat and their key code.
var (
	madeCharacters uintptr
	madeRepeat     byte
	madeKeyCode    uint16
	madeUnits      [2]uint16
)

// startKeyMaking sets the making of keys up, once Load has loaded the
// binding: the constructor's invocation, its timestamp and context always
// zero, answering why it could not.
func startKeyMaking() error {
	keyMaking.Do(func() {
		if keyMakingErr = Load(); keyMakingErr != nil {
			return
		}
		if cgEventKeyboardSetUnicodeString, keyMakingErr = symbol(purego.RTLD_DEFAULT, "CGEventKeyboardSetUnicodeString"); keyMakingErr != nil {
			return
		}
		if invokeKeyEvent = newClassInvocation(classNSEvent, selKeyEventWithType); invokeKeyEvent == 0 {
			keyMakingErr = errors.New("appkit: NSEvent's constructor of keys is missing")
			return
		}
		invokeKeyEvent.set(5, unsafe.Pointer(&zeroArgument))
		invokeKeyEvent.set(7, unsafe.Pointer(&zeroArgument))
	})
	return keyMakingErr
}

// errNoKeyEvent is what PostKey answers where NSEvent made no event.
var errNoKeyEvent = errors.New("appkit: NSEvent made no key's event")

// TypesNothing is NSF35FunctionKey, the character of a function key no
// keyboard has and no key binding names, which the text input system types
// nothing for: a key PostKey posts typing it reaches a field edited as no
// text.
const TypesNothing = 0xF726

// PostKey posts to the application's queue an event of eventType, a key
// going down, up, or a change of the modifiers, in w, or in no window where
// w is the zero Window, of the key of code, with flags, typing char, or
// nothing where char is 0, and repeating a key held where repeat.
func PostKey(w Window, eventType EventType, code uint16, flags ModifierFlags, repeat bool, char rune) error {
	if err := startKeyMaking(); err != nil {
		return err
	}
	if char == 0 {
		char = TypesNothing
	}
	return postKeyEvent(w, eventType, code, flags, repeat, utf16.AppendRune(madeUnits[:0], char))
}

// postKeyEvent posts to the application's queue an event of eventType in w,
// of the key of code, with flags, typing typed, UTF-16, at least one code
// unit, and repeating where repeat.
func postKeyEvent(w Window, eventType EventType, code uint16, flags ModifierFlags, repeat bool, typed []uint16) error {
	pool := PushPool()
	defer PopPool(pool)
	madeRepeat = 0
	if repeat {
		madeRepeat = 1
	}
	madeCharacters = send2(classNSString, selStringWithCharactersLength, uintptr(unsafe.Pointer(&typed[0])), uintptr(len(typed)))
	madeKeyCode = code
	setMadeArguments(invokeKeyEvent, eventType, send(w.window, selWindowNumber), cgPoint{}, flags)
	invokeKeyEvent.set(8, unsafe.Pointer(&madeCharacters))
	invokeKeyEvent.set(9, unsafe.Pointer(&madeCharacters))
	invokeKeyEvent.set(10, unsafe.Pointer(&madeRepeat))
	invokeKeyEvent.set(11, unsafe.Pointer(&madeKeyCode))
	invokeKeyEvent.invoke(classNSEvent)
	invokeKeyEvent.result(unsafe.Pointer(&objectResult))
	if objectResult == 0 {
		return errNoKeyEvent
	}
	cg := send(objectResult, selCGEvent)
	words[0], words[1], words[2] = cg, uintptr(len(typed)), uintptr(unsafe.Pointer(&typed[0]))
	call(cgEventKeyboardSetUnicodeString, 3)
	send2(application, selPostEventAtStart, send1(classNSEvent, selEventWithCGEvent, cg), 0)
	return nil
}

// ErrNoLayout is what SwitchLayout answers where no keyboard layout of the
// ID asked is installed.
var ErrNoLayout = errors.New("appkit: no keyboard layout of that ID is installed")

// LayoutSwitch is a switch of the keyboard's input source SwitchLayout made,
// which Restore takes back.
type LayoutSwitch struct {
	// previous is the input source selected before, retained, and selected
	// the one selected.
	previous, selected uintptr
	// enabled is set where the switch enabled selected, which Restore
	// disables again.
	enabled bool
}

// SwitchLayout selects the keyboard layout installed whose input source ID
// is id, such as "com.apple.keylayout.German", as the user does from the
// input menu, enabling it first where the user has not, and answers the
// switch, which Restore takes back, once the system told every application
// of what it enabled and selected, the application included, as
// observeSwitches says. It answers ErrNoLayout where none is installed, and
// an error where the system refused it or did not tell it. The layout is
// selected for every application, until Restore.
func SwitchLayout(id string) (LayoutSwitch, error) {
	pool := PushPool()
	defer PopPool(pool)
	startText()
	wanted := nsString(id)
	words[0], words[1] = 0, 1
	installed := call(tisCreateInputSourceList, 2)
	defer cfCall1(cfRelease, installed)
	var found uintptr
	for index := range cfCall1(cfArrayGetCount, installed) {
		words[0], words[1] = installed, index
		source := call(cfArrayGetValueAtIndex, 2)
		words[0], words[1] = source, propertyInputSourceID
		sourceID := call(tisGetInputSourceProperty, 2)
		words[0], words[1] = sourceID, wanted
		if boolResult(call(cfEqual, 2)) {
			found = source
			break
		}
	}
	if found == 0 {
		return LayoutSwitch{}, ErrNoLayout
	}
	observeSwitches()
	switched := LayoutSwitch{previous: call(tisCopyCurrentKeyboardInputSource, 0), selected: found}
	enabledBefore := enabledNotices
	words[0], words[1] = found, propertyInputSourceIsEnabled
	if !boolResult(cfCall1(cfBooleanGetValue, call(tisGetInputSourceProperty, 2))) {
		if int32(cfCall1(tisEnableInputSource, found)) != 0 {
			cfCall1(cfRelease, switched.previous)
			return LayoutSwitch{}, errors.New("appkit: the system would not enable the keyboard layout")
		}
		switched.enabled = true
	}
	send(found, selRetain)
	if switched.enabled {
		if err := awaitTold(&enabledNotices, enabledBefore); err != nil {
			switched.Restore()
			return LayoutSwitch{}, err
		}
	}
	if err := selectTold(found); err != nil {
		switched.Restore()
		return LayoutSwitch{}, err
	}
	return switched, nil
}

// Restore selects the input source selected before s, and disables the
// layout s selected where s enabled it, each once the system told every
// application of it, answering an error where the system refused to select
// it or did not tell it. Where the source before is selected already, the
// system tells nothing of it, and Restore waits for nothing.
func (s LayoutSwitch) Restore() error {
	err := selectTold(s.previous)
	if s.enabled {
		enabledBefore := enabledNotices
		cfCall1(tisDisableInputSource, s.selected)
		err = errors.Join(err, awaitTold(&enabledNotices, enabledBefore))
	}
	cfCall1(cfRelease, s.previous)
	cfCall1(cfRelease, s.selected)
	return err
}

// errNotSelected is what selectTold answers where the system would not
// select the input source.
var errNotSelected = errors.New("appkit: the system would not select the input source")

// selectTold selects source, where it is not selected, and runs the main
// run loop until the application was told of it, by the layout's
// notification, with source selected: where the system selected another
// meanwhile, as it does for a source it had not enabled yet as it was
// selected, it selects source again. It answers an error where the system
// refused it, or did not tell it within switchTimeout.
func selectTold(source uintptr) error {
	for deadline := time.Now().Add(switchTimeout); !isCurrent(source); {
		notices := layoutNotices
		if int32(cfCall1(tisSelectInputSource, source)) != 0 {
			return errNotSelected
		}
		if err := awaitTold(&layoutNotices, notices); err != nil {
			return err
		}
		if time.Now().After(deadline) {
			return errSwitchNotTold
		}
	}
	return nil
}

// isCurrent answers whether source is the keyboard input source selected.
func isCurrent(source uintptr) bool {
	current := call(tisCopyCurrentKeyboardInputSource, 0)
	if current == 0 {
		return false
	}
	defer cfCall1(cfRelease, current)
	words[0] = current
	words[1] = source
	return boolResult(call(cfEqual, 2))
}

// switchTimeout is how long a switch of the layout, or its restore, waits
// for the system to tell every application of what it did.
const switchTimeout = 30 * time.Second

// errSwitchNotTold is what a switch of the layout answers where the system
// did not tell every application of it within switchTimeout.
var errSwitchNotTold = errors.New("appkit: the system did not tell the change of the keyboard's input sources within 30s")

// enabledNotices counts the notifications of the input sources enabled,
// which a switch waits on as it enables or disables one.
var enabledNotices uint64

// enabledObserver is the observer of the notification of the input sources
// enabled, its address the token CFNotificationCenterAddObserver keeps, and
// enabledSourcesChanged its name, HIToolbox's
// kTISNotifyEnabledKeyboardInputSourcesChanged, read by loadKeyboard.
var (
	enabledObserver       byte
	enabledSourcesChanged uintptr
)

// enabledObserving observes the notification of the input sources enabled
// once per process.
var enabledObserving sync.Once

// observeSwitches observes the distributed notification of the input
// sources enabled, which a switch of the layout waits on beside the
// layout's notification the application observes: the system serves the
// input sources in a process of its own, which tells every application of
// a change some time after the call making it returns, the later the busier
// the machine, and a source disabled while selected has the system select
// another. A switch waiting on them enables a source and selects it, and
// selects the one before and disables it, each once the change before was
// told, and returns once the application was told of the source selected,
// its pump reading the layout anew at its next run.
func observeSwitches() {
	enabledObserving.Do(func() {
		addDistributedObserver(&enabledObserver, purego.NewCallback(func(_, _, _, _, _ uintptr) { enabledNotices++ }), enabledSourcesChanged)
	})
}

// awaitTold runs the main run loop until the count notices has moved from
// before, by peeking, which leaves every event queued, answering
// errSwitchNotTold where it has not within switchTimeout.
func awaitTold(notices *uint64, before uint64) error {
	for deadline := time.Now().Add(switchTimeout); *notices == before; time.Sleep(time.Millisecond) {
		if time.Now().After(deadline) {
			return errSwitchNotTold
		}
		send4(application, selNextEvent, eventMaskAny, distantPast, defaultRunLoopMode, 0)
	}
	return nil
}

// ApplicationHidden answers whether the application is hidden, as Hide
// (⌘H) in its menu hides it.
func ApplicationHidden() bool { return boolResult(send(application, selIsHidden)) }

// UnhideApplication shows the application again where it is hidden.
func UnhideApplication() { send1(application, selUnhide, 0) }

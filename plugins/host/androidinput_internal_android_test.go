//go:build amd64 || arm64

package host

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// isolateDecodedActivity has the test begin as though no activity had told
// host anything, once the activity's launch has settled, the test binary
// being the game cogship -test launched: the activity as the pump knows it
// is blank, and the labels of the input thread's keyboard none, until the
// test ends, when both are as before it again.
func isolateDecodedActivity(t *testing.T) {
	SettleActivity()
	saved := decodedActivity
	decodedActivity = decodedActivityState{records: saved.records}
	keyboardLabels.mutex.Lock()
	savedLabels := keyboardLabels.labels
	keyboardLabels.labels = [input.KeyMouseLeft]rune{}
	keyboardLabels.mutex.Unlock()
	t.Cleanup(func() {
		saved.records = decodedActivity.records
		decodedActivity = saved
		keyboardLabels.mutex.Lock()
		keyboardLabels.labels = savedLabels
		keyboardLabels.mutex.Unlock()
	})
}

// openAndroidWindow opens a window in a new plugin's window system, at a
// scale of 2, pumps it and collects its input source's changes once, as
// input's first ProcessInput does, and answers the window system, its input
// source and the window, the activity as the pump knows it isolated for the
// test.
func openAndroidWindow(t *testing.T) (androidWindows, androidInput, platform.Window) {
	t.Helper()
	isolateDecodedActivity(t)
	p := NewPlugin()
	windows := androidWindows{unbuiltWindows: newUnbuiltWindows("Android"), plugin: p}
	source := androidInput{plugin: p}
	var manager platform.WindowManager
	window := manager.Open(platform.WindowEntry{})
	if err := windows.Open(window, platform.WindowEntry{}); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { stopSystem(p) })
	receivedRecords.Push(androidRecord{kind: androidRecordResize, sizes: androidSizes{scale: 2}})
	windows.Pump(nil)
	source.AppendChanges(nil)
	return windows, source, window
}

// pushTouch pushes the records the input thread pushes for a touch down at
// down, moved to each of moves, and lifted at the last, all in pixels.
func pushTouch(down platform.Point, moves ...platform.Point) {
	receivedRecords.Push(androidRecord{kind: androidRecordTouchDown, position: down})
	for _, move := range moves {
		receivedRecords.Push(androidRecord{kind: androidRecordTouchMove, position: move})
	}
	receivedRecords.Push(androidRecord{kind: androidRecordTouchUp, position: moves[len(moves)-1]})
}

// makeTouchChange makes a touch's change of kind in window at position, a
// press or release of KeyMouseLeft for a key change.
func makeTouchChange(kind input.ChangeKind, window platform.Window, position platform.Point, pressed bool) input.Change {
	return input.Change{Kind: kind, Window: window, Key: input.KeyMouseLeft, Pressed: pressed, Position: position, PointerKind: input.PointerKindTouch}
}

func TestATouchDrivesThePointerAsTouchInWindowSpace(t *testing.T) {
	windows, source, window := openAndroidWindow(t)

	pushTouch(platform.Point{X: 100, Y: 60}, platform.Point{X: 120, Y: 80})
	windows.Pump(nil)
	changes := source.AppendChanges(nil)

	want := []input.Change{
		makeTouchChange(input.ChangePointerEnter, window, platform.Point{X: 50, Y: 30}, false),
		makeTouchChange(input.ChangeKey, window, platform.Point{X: 50, Y: 30}, true),
		makeTouchChange(input.ChangePointerMove, window, platform.Point{X: 60, Y: 40}, false),
		makeTouchChange(input.ChangeKey, window, platform.Point{X: 60, Y: 40}, false),
		makeTouchChange(input.ChangePointerLeave, window, platform.Point{X: 60, Y: 40}, false),
	}
	if !slices.Equal(changes, want) {
		t.Errorf("a touch reported\n%+v\nwant\n%+v", changes, want)
	}
}

func TestACancelledTouchIsItsLeaveAlone(t *testing.T) {
	windows, source, window := openAndroidWindow(t)

	receivedRecords.Push(androidRecord{kind: androidRecordTouchDown, position: platform.Point{X: 40, Y: 20}})
	receivedRecords.Push(androidRecord{kind: androidRecordTouchCancel})
	windows.Pump(nil)
	changes := source.AppendChanges(nil)

	want := []input.Change{
		makeTouchChange(input.ChangePointerEnter, window, platform.Point{X: 20, Y: 10}, false),
		makeTouchChange(input.ChangeKey, window, platform.Point{X: 20, Y: 10}, true),
		makeTouchChange(input.ChangePointerLeave, window, platform.Point{}, false),
	}
	if !slices.Equal(changes, want) {
		t.Errorf("a cancelled touch reported\n%+v\nwant\n%+v", changes, want)
	}
}

func TestBackIsKeyBrowserBack(t *testing.T) {
	windows, source, window := openAndroidWindow(t)

	receivedRecords.Push(androidRecord{kind: androidRecordKey, key: input.KeyBrowserBack, pressed: true})
	receivedRecords.Push(androidRecord{kind: androidRecordKey, key: input.KeyBrowserBack})
	windows.Pump(nil)
	changes := source.AppendChanges(nil)

	want := []input.Change{
		{Kind: input.ChangeKey, Window: window, Key: input.KeyBrowserBack, Pressed: true},
		{Kind: input.ChangeKey, Window: window, Key: input.KeyBrowserBack},
	}
	if !slices.Equal(changes, want) {
		t.Errorf("back reported\n%+v\nwant\n%+v", changes, want)
	}
}

func TestInputBeforeTheSourceIsAskedIsDropped(t *testing.T) {
	isolateDecodedActivity(t)
	p := NewPlugin()
	windows := androidWindows{unbuiltWindows: newUnbuiltWindows("Android"), plugin: p}
	var manager platform.WindowManager
	if err := windows.Open(manager.Open(platform.WindowEntry{}), platform.WindowEntry{}); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { stopSystem(p) })
	windows.Pump(nil)

	pushTouch(platform.Point{X: 100, Y: 60}, platform.Point{X: 120, Y: 80})
	windows.Pump(nil)

	if changes := (androidInput{plugin: p}).AppendChanges(nil); len(changes) != 0 {
		t.Errorf("a touch before the input source was first asked reported %+v, want nothing", changes)
	}
}

func TestAKeyIsPlacedByItsScanCodeElseByItsKeyCodeAtItsUSPlace(t *testing.T) {
	for _, test := range []struct {
		name              string
		scanCode, keyCode int32
		want              input.Key
	}{
		{"a German keyboard's Z, typing y", 44, 53, input.KeyZ},
		{"adb's A", 0, 29, input.KeyA},
		{"adb's Escape", 0, 111, input.KeyEscape},
		{"adb's up arrow", 0, 19, input.KeyUp},
		{"a scan code cog names no key for, with a key code it does", 240, 62, input.KeySpace},
		{"the navigation bar's back", 0, 4, input.KeyBrowserBack},
		{"the volume up key", 115, 24, input.KeyUnknown},
		{"a key code past the table", 0, 300, input.KeyUnknown},
	} {
		if got := findAndroidKey(test.scanCode, test.keyCode); got != test.want {
			t.Errorf("%s, scan code %d and key code %d, is %v, want %v", test.name, test.scanCode, test.keyCode, got, test.want)
		}
	}
}

// pushKey pushes the record the input thread pushes for key's press, or
// release where pressed is false, its meta state metaState.
func pushKey(key input.Key, pressed bool, metaState int32) {
	receivedRecords.Push(androidRecord{kind: androidRecordKey, key: key, pressed: pressed, metaState: metaState})
}

func TestModifiersComeFromTheModifierKeysHeldAndTheLockStates(t *testing.T) {
	windows, source, window := openAndroidWindow(t)

	pushKey(input.KeyLeftShift, true, metaShiftOn)
	pushKey(input.KeyRightControl, true, 0)
	pushKey(input.KeyA, true, metaCapsLockOn)
	pushKey(input.KeyLeftShift, false, 0)
	pushKey(input.KeyA, false, 0)
	windows.Pump(nil)
	changes := source.AppendChanges(nil)

	want := []input.Change{
		{Kind: input.ChangeKey, Window: window, Key: input.KeyLeftShift, Pressed: true, Modifiers: input.ModifierShift},
		{Kind: input.ChangeKey, Window: window, Key: input.KeyRightControl, Pressed: true, Modifiers: input.ModifierShift | input.ModifierControl},
		{Kind: input.ChangeKey, Window: window, Key: input.KeyA, Pressed: true, Modifiers: input.ModifierShift | input.ModifierControl | input.ModifierCapsLock},
		{Kind: input.ChangeKey, Window: window, Key: input.KeyLeftShift, Modifiers: input.ModifierControl},
		{Kind: input.ChangeKey, Window: window, Key: input.KeyA, Modifiers: input.ModifierControl},
	}
	if !slices.Equal(changes, want) {
		t.Errorf("the keys reported\n%+v\nwant\n%+v", changes, want)
	}
}

func TestAFocusGainTakesTheModifiersHeldBeforeItFromTheNextKeysMetaState(t *testing.T) {
	windows, source, window := openAndroidWindow(t)

	receivedRecords.Push(androidRecord{kind: androidRecordFocus, focused: true})
	pushKey(input.KeyA, true, metaShiftOn|metaAltOn)
	pushKey(input.KeyLeftAlt, false, metaShiftOn)
	pushKey(input.KeyB, true, 0)
	receivedRecords.Push(androidRecord{kind: androidRecordFocus})
	pushKey(input.KeyC, true, metaShiftOn)
	changes := windows.Pump(nil)
	inputChanges := source.AppendChanges(nil)

	wantChanges := []platform.WindowChange{
		{Kind: platform.WindowChangeFocus, Window: window, Focused: true},
		{Kind: platform.WindowChangeFocus, Window: window},
	}
	if !slices.Equal(changes, wantChanges) {
		t.Errorf("the pump reported\n%+v\nwant\n%+v", changes, wantChanges)
	}
	want := []input.Change{
		{Kind: input.ChangeFocus, Window: window, Focused: true},
		{Kind: input.ChangeKey, Window: window, Key: input.KeyA, Pressed: true, Modifiers: input.ModifierShift | input.ModifierAlt},
		{Kind: input.ChangeKey, Window: window, Key: input.KeyLeftAlt, Modifiers: input.ModifierShift},
		{Kind: input.ChangeKey, Window: window, Key: input.KeyB, Pressed: true, Modifiers: input.ModifierShift},
		{Kind: input.ChangeFocus, Window: window},
		{Kind: input.ChangeKey, Window: window, Key: input.KeyC, Pressed: true},
	}
	if !slices.Equal(inputChanges, want) {
		t.Errorf("the input source reported\n%+v\nwant\n%+v", inputChanges, want)
	}
}

func TestAWindowOpenedWhileTheActivityHasTheFocusReportsItsGain(t *testing.T) {
	isolateDecodedActivity(t)
	p := NewPlugin()
	windows := androidWindows{unbuiltWindows: newUnbuiltWindows("Android"), plugin: p}
	t.Cleanup(func() { stopSystem(p) })
	receivedRecords.Push(androidRecord{kind: androidRecordFocus, focused: true})
	windows.Pump(nil)

	var manager platform.WindowManager
	window := manager.Open(platform.WindowEntry{})
	if err := windows.Open(window, platform.WindowEntry{}); err != nil {
		t.Fatal(err)
	}
	changes := windows.Pump(nil)

	gain := platform.WindowChange{Kind: platform.WindowChangeFocus, Window: window, Focused: true}
	if !slices.Contains(changes, gain) {
		t.Errorf("the open reported\n%+v\nwant it to hold %+v", changes, gain)
	}
}

func TestTextTypedIsReportedInOrderWithTheKeys(t *testing.T) {
	windows, source, window := openAndroidWindow(t)

	pushKey(input.KeyE, true, 0)
	receivedRecords.Push(androidRecord{kind: androidRecordText, character: 'é'})
	windows.Pump(nil)
	changes := source.AppendChanges(nil)

	want := []input.Change{
		{Kind: input.ChangeKey, Window: window, Key: input.KeyE, Pressed: true},
		{Kind: input.ChangeText, Window: window, Char: 'é'},
	}
	if !slices.Equal(changes, want) {
		t.Errorf("a key typing é reported\n%+v\nwant\n%+v", changes, want)
	}
}

func TestALayoutChangeReportsItAndTheLabelsReadLast(t *testing.T) {
	windows, source, _ := openAndroidWindow(t)

	keyboardLabels.mutex.Lock()
	keyboardLabels.labels[input.KeyY] = 'z'
	keyboardLabels.labels[input.KeyZ] = 'y'
	keyboardLabels.mutex.Unlock()
	receivedRecords.Push(androidRecord{kind: androidRecordLayoutChanged})
	windows.Pump(nil)
	changes := source.AppendChanges(nil)

	if want := []input.Change{{Kind: input.ChangeLayout}}; !slices.Equal(changes, want) {
		t.Errorf("a layout change reported\n%+v\nwant\n%+v", changes, want)
	}
	if label := source.Label(input.KeyY); label != 'z' {
		t.Errorf("KeyY's label is %q, want 'z'", label)
	}
	if label := source.Label(input.KeyMouseLeft); label != 0 {
		t.Errorf("KeyMouseLeft's label is %q, want none", label)
	}
}

// TestEachLabelIsReadThroughTheKeyCodeTheLayoutGivesItsPlace feeds the
// labels a German layout's places, which give Y's place KEYCODE_Z, Z's
// KEYCODE_Y and minus's KEYCODE_SLASH, typing ß, and none for the rest, as
// Android answers below API 33: each place is labelled by its layout's key
// code, the rest by their US key codes, a dead key by its accent, Enter and
// a key code past the table by none, and a layout change is reported once.
func TestEachLabelIsReadThroughTheKeyCodeTheLayoutGivesItsPlace(t *testing.T) {
	windows, source, _ := openAndroidWindow(t)
	var layout [input.KeyMouseLeft]int32
	layout[input.KeyY] = int32(keyAndroidCodes[input.KeyZ])
	layout[input.KeyZ] = int32(keyAndroidCodes[input.KeyY])
	layout[input.KeyMinus] = int32(keyAndroidCodes[input.KeySlash])
	layout[input.KeyA] = 300
	var characters [len(androidCodeKeys)]int32
	characters[keyAndroidCodes[input.KeyQ]] = 'q'
	characters[keyAndroidCodes[input.KeyY]] = 'y'
	characters[keyAndroidCodes[input.KeyZ]] = 'z'
	characters[keyAndroidCodes[input.KeyEnter]] = '\n'
	characters[keyAndroidCodes[input.KeyMinus]] = '-'
	characters[keyAndroidCodes[input.KeyEqual]] = '´' | combiningAccent
	characters[keyAndroidCodes[input.KeySlash]] = 'ß'

	recordLabels(&layout, &characters)
	recordLabels(&layout, &characters)
	windows.Pump(nil)
	changes := source.AppendChanges(nil)

	if want := []input.Change{{Kind: input.ChangeLayout}}; !slices.Equal(changes, want) {
		t.Errorf("the labels written twice reported\n%+v\nwant\n%+v", changes, want)
	}
	want := map[input.Key]rune{
		input.KeyY: 'z', input.KeyZ: 'y', input.KeyMinus: 'ß', input.KeyQ: 'q',
		input.KeyEqual: '´', input.KeyEnter: 0, input.KeyA: 0,
	}
	for key, label := range want {
		if got := source.Label(key); got != label {
			t.Errorf("%v is labelled %q, want %q", key, got, label)
		}
	}
}

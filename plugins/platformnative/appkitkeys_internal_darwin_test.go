//go:build amd64 || arm64

package platformnative

import (
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative/internal/appkit"
)

// TestCommandHReachesTheMenusHide posts ⌘H to a window and pumps it through
// the window socket as platform does: a key with ⌘ reaches sendEvent:, and
// so the menu, whose Hide hides the application, shown again after.
func TestCommandHReachesTheMenusHide(t *testing.T) {
	if err := appkit.Load(); err != nil {
		t.Fatal(err)
	}
	p := NewPlugin()
	windows := appKitWindows{unbuiltWindows: newUnbuiltWindows("macOS"), plugin: p}
	hidden := false
	var errs []error
	platformtest.RunOnMainThread(func() {
		if err := startSystem(p); err != nil {
			errs = append(errs, err)
			return
		}
		defer stopSystem(p)
		if err := windows.Open(platform.Window{}, platform.WindowEntry{Title: "platformnative keys", Size: platform.Size{Width: 160, Height: 120}, Hidden: true}); err != nil {
			errs = append(errs, err)
			return
		}
		native := p.native.windows[0].native
		const codeH = 0x04
		errs = append(errs,
			appkit.PostKey(native, appkit.EventKeyDown, codeH, appkit.FlagCommand, false, 'h'),
			appkit.PostKey(native, appkit.EventKeyUp, codeH, appkit.FlagCommand, false, 'h'))
		for deadline := time.Now().Add(time.Second); !hidden && time.Now().Before(deadline); time.Sleep(10 * time.Millisecond) {
			windows.Pump(nil)
			hidden = appkit.ApplicationHidden()
		}
		appkit.UnhideApplication()
		windows.Pump(nil)
	})

	for _, err := range errs {
		if err != nil {
			t.Fatal(err)
		}
	}
	if !hidden {
		t.Error("⌘H left the application shown 1s after it was pumped, want it to reach the menu's Hide")
	}
}

func TestAModifierKeyIsHeldByItsOwnFlagUnlessTheSharedFlagSaysOtherwise(t *testing.T) {
	for _, test := range []struct {
		name              string
		key               input.Key
		flags             appkit.ModifierFlags
		held, isAModifier bool
	}{
		{"left Shift down", input.KeyLeftShift, appkit.FlagShift | appkit.FlagDeviceLeftShift, true, true},
		{"left Shift up", input.KeyLeftShift, 0, false, true},
		{"left Shift up, right Shift held", input.KeyLeftShift, appkit.FlagShift | appkit.FlagDeviceRightShift, false, true},
		{"right Shift down, left Shift held", input.KeyRightShift, appkit.FlagShift | appkit.FlagDeviceLeftShift | appkit.FlagDeviceRightShift, true, true},
		{"left Option with no device flag", input.KeyLeftAlt, appkit.FlagOption, true, true},
		{"right Command up with its device flag left", input.KeyRightSuper, appkit.FlagDeviceRightCommand, false, true},
		{"right Control down", input.KeyRightControl, appkit.FlagControl | appkit.FlagDeviceRightControl, true, true},
		{"Caps Lock", input.KeyCapsLock, appkit.FlagCapsLock, false, false},
		{"A", input.KeyA, appkit.FlagShift, false, false},
	} {
		if held, isAModifier := modifierHeld(test.key, test.flags); held != test.held || isAModifier != test.isAModifier {
			t.Errorf("%s: %v is held %v, a modifier %v, want %v and %v", test.name, test.key, held, isAModifier, test.held, test.isAModifier)
		}
	}
}

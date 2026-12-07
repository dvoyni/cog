//go:build windows || linux || darwin

package storefrontsteam

import (
	"testing"

	"github.com/dvoyni/cog/plugins/platform"
)

func TestTheKeyboardOpensSteamsSingleLineFloatingKeyboardBesideTheField(t *testing.T) {
	for _, opens := range []bool{true, false} {
		steam := &fakeSteam{opensTextInput: opens}
		steam.open(t, Config{AppID: 480})
		if got := NewOnScreenKeyboard(nil, false, true).Show(platform.Window{}, platform.Rect{X: 10, Y: 20, Width: 300, Height: 40}); got != opens {
			t.Errorf("Show answered %t when Steam answered %t", got, opens)
		}
		steam.wantCalls(t, "ShowFloatingGamepadTextInput 4 0 10 20 300 40")
	}
}

func TestHidingTheKeyboardDismissesTheFloatingKeyboard(t *testing.T) {
	steam := &fakeSteam{}
	steam.open(t, Config{AppID: 480})
	NewOnScreenKeyboard(nil, false, true).Hide(platform.Window{})
	steam.wantCalls(t, "DismissFloatingGamepadTextInput 4")
}

func TestTheKeyboardCoversNothing(t *testing.T) {
	steam := &fakeSteam{opensTextInput: true}
	steam.open(t, Config{AppID: 480})
	keyboard := NewOnScreenKeyboard(nil, false, true)
	keyboard.Show(platform.Window{}, platform.Rect{X: 10, Y: 20, Width: 300, Height: 40})
	if covered := keyboard.CoveredArea(platform.Window{}); covered != (platform.Rect{}) {
		t.Errorf("CoveredArea answered %v, want it empty", covered)
	}
}

func TestWithoutSteamTheKeyboardOpensNothingAndCallsNothing(t *testing.T) {
	forgetProcessSteam(t)
	steam := &fakeSteam{initResult: 2, initMessage: "no Steam client", opensTextInput: true}
	mustOpenBackend(t, Config{AppID: 480}, steam)
	steam.callList = nil
	keyboard := NewOnScreenKeyboard(nil, false, true)
	if keyboard.Show(platform.Window{}, platform.Rect{Width: 300, Height: 40}) {
		t.Error("Show answered true with no Steam open")
	}
	keyboard.Hide(platform.Window{})
	steam.wantCalls(t)
}

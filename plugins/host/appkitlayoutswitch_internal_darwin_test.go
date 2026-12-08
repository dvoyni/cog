//go:build amd64 || arm64

package host

import (
	"errors"
	"testing"

	"github.com/dvoyni/cog/plugins/host/internal/appkit"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
)

// TestASwitchOfTheLayoutIsToldToTheApplicationByTheTimeItReturns switches
// the system's layout to German and back as the driver does: the
// application was told of each, by the layout's notification the pump reads
// it anew at, by the time the switch returns, so that a test pumping after
// it never races the system telling it, however busy the machine. It runs
// in this package, beside the suite's switch, one test at a time, since the
// layout selected is the system's, which a test of another package would
// switch beside it.
func TestASwitchOfTheLayoutIsToldToTheApplicationByTheTimeItReturns(t *testing.T) {
	if err := appkit.Load(); err != nil {
		t.Fatal(err)
	}
	p := NewPlugin()
	var toldSwitch, toldBack bool
	var errs []error
	platformtest.RunOnMainThread(func() {
		if err := startSystem(p); err != nil {
			errs = append(errs, err)
			return
		}
		defer stopSystem(p)
		appkit.TakeLayoutChange()
		made, err := appkit.SwitchLayout("com.apple.keylayout.German")
		if err != nil {
			errs = append(errs, err)
			return
		}
		toldSwitch = appkit.TakeLayoutChange()
		errs = append(errs, made.Restore())
		toldBack = appkit.TakeLayoutChange()
	})
	for _, err := range errs {
		if errors.Is(err, appkit.ErrNoLayout) {
			t.Skip("this macOS has no German keyboard layout installed")
		}
		if err != nil {
			t.Fatal(err)
		}
	}

	if !toldSwitch {
		t.Error("the switch to German returned before the application was told of it")
	}
	if !toldBack {
		t.Error("the switch back returned before the application was told of it")
	}
}

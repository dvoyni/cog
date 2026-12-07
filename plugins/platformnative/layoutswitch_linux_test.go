//go:build amd64 || arm64

package platformnative_test

import (
	"os"
	"os/exec"
	"slices"
	"strings"
	"testing"

	"github.com/dvoyni/cog/plugins/platformnative"
	"github.com/dvoyni/cog/plugins/platformnative/internal/xvfb"
)

// TestLabelsFollowTheLayoutOnAnXServerOfItsOwn starts Xvfb, whose layout is
// the one switched, since an X server's layout is every client's, and runs
// platformtest's LabelsFollowTheLayoutBeforeAndAfterASwitch and the plugin's
// TestANewKeymapIsALayoutChangeWhereItsLabelsDiffer and
// TestAnX11KeyTypesInTheGroupItsStateNames again in a process of its own on
// it, on X11, and reports what that process did. It skips where
// there is no Xvfb or setxkbmap, and in the process it starts.
func TestLabelsFollowTheLayoutOnAnXServerOfItsOwn(t *testing.T) {
	if os.Getenv(platformnative.OwnXServerVariable) != "" {
		t.Skip("this process runs on the X server of its own")
	}
	if _, err := exec.LookPath("setxkbmap"); err != nil {
		t.Skip("no setxkbmap to switch an X server's layout with")
	}
	display := xvfb.Start(t)
	test := exec.Command(os.Args[0], "-test.run=^(TestPlatformSuite|TestANewKeymapIsALayoutChangeWhereItsLabelsDiffer|TestAnX11KeyTypesInTheGroupItsStateNames)$/^LabelsFollowTheLayoutBeforeAndAfterASwitch$", "-test.count=1", "-test.v")
	environment := slices.DeleteFunc(os.Environ(), func(variable string) bool { return strings.HasPrefix(variable, "WAYLAND_DISPLAY=") })
	test.Env = append(environment, "DISPLAY="+display, platformnative.OwnXServerVariable+"=1")
	output, err := test.CombinedOutput()
	switch {
	case err != nil:
		t.Errorf("the tests on an X server of its own failed: %v\n%s", err, output)
	case strings.Contains(string(output), "--- SKIP"):
		t.Skipf("a test on an X server of its own skipped:\n%s", output)
	case !strings.Contains(string(output), "--- PASS: TestPlatformSuite/LabelsFollowTheLayoutBeforeAndAfterASwitch") ||
		!strings.Contains(string(output), "--- PASS: TestANewKeymapIsALayoutChangeWhereItsLabelsDiffer") ||
		!strings.Contains(string(output), "--- PASS: TestAnX11KeyTypesInTheGroupItsStateNames"):
		t.Errorf("the process on an X server of its own ran not every test:\n%s", output)
	default:
		t.Logf("the tests on an X server of its own passed:\n%s", output)
	}
}

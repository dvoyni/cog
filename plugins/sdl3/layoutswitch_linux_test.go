//go:build amd64 || arm64

package sdl3_test

import (
	"bufio"
	"fmt"
	"os"
	"os/exec"
	"slices"
	"strings"
	"testing"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/sdl3"
)

// layoutDisplayVariable names the environment variable set in the test
// process that TestLabelsFollowTheLayoutOnAnXServerOfItsOwn runs on an X
// server of its own.
const layoutDisplayVariable = "COG_SDL3_TEST_OWN_X_SERVER"

// errSharedXServer is what switchLayout answers on an X server the test
// process does not have to itself.
var errSharedXServer = platformtest.Unsupported("an X server's layout is every client's: sdl3's TestLabelsFollowTheLayoutOnAnXServerOfItsOwn runs this test on an X server of its own")

// switchLayout switches the layout of the X server the test process runs on
// to German, or back to US, Xvfb's own, when german is false, where the
// process runs on an X server of its own, and answers errSharedXServer
// elsewhere.
func switchLayout(_ *sdl3.Plugin, _ platform.Window, german bool) error {
	if os.Getenv(layoutDisplayVariable) == "" {
		return errSharedXServer
	}
	layout := "us"
	if german {
		layout = "de"
	}
	if output, err := exec.Command("setxkbmap", "-display", os.Getenv("DISPLAY"), layout).CombinedOutput(); err != nil {
		return fmt.Errorf("setxkbmap %s: %w\n%s", layout, err, output)
	}
	return nil
}

// TestLabelsFollowTheLayoutOnAnXServerOfItsOwn starts Xvfb, whose layout is
// the one switched, since an X server's layout is every client's, runs
// platformtest's LabelsFollowTheLayoutBeforeAndAfterASwitch again in a
// process of its own on it, under SDL's X11 driver, and reports what that
// process did. It skips where there is no Xvfb or setxkbmap, and in the
// process it starts.
func TestLabelsFollowTheLayoutOnAnXServerOfItsOwn(t *testing.T) {
	if os.Getenv(layoutDisplayVariable) != "" {
		t.Skip("this process runs on the X server of its own")
	}
	xvfb, err := exec.LookPath("Xvfb")
	if err != nil {
		t.Skip("no Xvfb to switch the layout of an X server of the test's own")
	}
	if _, err := exec.LookPath("setxkbmap"); err != nil {
		t.Skip("no setxkbmap to switch an X server's layout with")
	}
	displayNumber, displayWriter, err := os.Pipe()
	if err != nil {
		t.Fatal(err)
	}
	defer displayNumber.Close()
	server := exec.Command(xvfb, "-displayfd", "3", "-nolisten", "tcp", "-screen", "0", "1024x768x24")
	server.ExtraFiles = []*os.File{displayWriter}
	if err := server.Start(); err != nil {
		t.Fatal(err)
	}
	displayWriter.Close()
	t.Cleanup(func() {
		server.Process.Kill()
		server.Wait()
	})
	display, err := bufio.NewReader(displayNumber).ReadString('\n')
	if err != nil {
		t.Fatalf("Xvfb told no display: %v", err)
	}
	test := exec.Command(os.Args[0], "-test.run=^TestPlatformSuite$/^LabelsFollowTheLayoutBeforeAndAfterASwitch$", "-test.count=1", "-test.v")
	environment := slices.DeleteFunc(os.Environ(), func(variable string) bool { return strings.HasPrefix(variable, "WAYLAND_DISPLAY=") })
	test.Env = append(environment, "DISPLAY=:"+strings.TrimSpace(display), "SDL_VIDEO_DRIVER=x11", layoutDisplayVariable+"=1")
	output, err := test.CombinedOutput()
	switch {
	case err != nil:
		t.Errorf("the test on an X server of its own failed: %v\n%s", err, output)
	case strings.Contains(string(output), "--- SKIP"):
		t.Skipf("the test on an X server of its own skipped:\n%s", output)
	case !strings.Contains(string(output), "--- PASS: TestPlatformSuite/LabelsFollowTheLayoutBeforeAndAfterASwitch"):
		t.Errorf("the process on an X server of its own ran no LabelsFollowTheLayoutBeforeAndAfterASwitch:\n%s", output)
	default:
		t.Logf("the test on an X server of its own passed:\n%s", output)
	}
}

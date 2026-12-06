//go:build amd64 || arm64

package sdl3_test

import (
	"bufio"
	"os"
	"os/exec"
	"slices"
	"strings"
	"testing"

	"github.com/dvoyni/cog/plugins/platform"
)

// layoutDisplayVariable names the environment variable set in the test
// process that onASwitchableLayout runs on an X server of its own.
const layoutDisplayVariable = "COG_SDL3_TEST_OWN_X_SERVER"

// onASwitchableLayout answers true in a test process started on an X server
// of its own. Elsewhere it starts Xvfb, whose layout is the one switched,
// since an X server's layout is every client's, runs the test again in a
// process of its own on it, under SDL's X11 driver, reports what that
// process did, and answers false. It skips the test where there is no Xvfb
// or setxkbmap.
func onASwitchableLayout(t *testing.T) bool {
	t.Helper()
	if os.Getenv(layoutDisplayVariable) != "" {
		return true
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
	test := exec.Command(os.Args[0], "-test.run=^"+t.Name()+"$", "-test.count=1", "-test.v")
	environment := slices.DeleteFunc(os.Environ(), func(variable string) bool { return strings.HasPrefix(variable, "WAYLAND_DISPLAY=") })
	test.Env = append(environment, "DISPLAY=:"+strings.TrimSpace(display), "SDL_VIDEO_DRIVER=x11", layoutDisplayVariable+"=1")
	output, err := test.CombinedOutput()
	switch {
	case err != nil:
		t.Errorf("the test on an X server of its own failed: %v\n%s", err, output)
	case strings.Contains(string(output), "--- SKIP"):
		t.Skipf("the test on an X server of its own skipped:\n%s", output)
	default:
		t.Logf("the test on an X server of its own passed:\n%s", output)
	}
	return false
}

// switchToGermanLayout switches the layout of the X server the test process
// runs on, its own, to German, and answers the function that switches it
// back to US, Xvfb's own.
func switchToGermanLayout(t *testing.T, _ platform.NativeHandle) func() {
	t.Helper()
	setLayout(t, "de")
	return func() { setLayout(t, "us") }
}

// setLayout sets the layout of the X server the test process runs on.
func setLayout(t *testing.T, layout string) {
	t.Helper()
	if output, err := exec.Command("setxkbmap", "-display", os.Getenv("DISPLAY"), layout).CombinedOutput(); err != nil {
		t.Fatalf("setxkbmap %s: %v\n%s", layout, err, output)
	}
}

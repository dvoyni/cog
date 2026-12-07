// Package xvfb starts an X server of a test's own, Xvfb, for platformnative's
// tests that change what every client of a server shares, as its keymap,
// which on the server the test process runs on would change it under the
// tests of every other package running beside it.
package xvfb

import (
	"bufio"
	"os"
	"os/exec"
	"runtime"
	"strings"
	"syscall"
	"testing"
)

// Start starts Xvfb on a display it finds free, stopped as tb ends, and
// answers the display's name, such as ":3". It listens on Linux's abstract
// socket alone, which every client tries first, and on neither TCP nor a
// socket file: WSLg mounts the directory of those read-only. It never
// resets as its last client leaves, which would refuse a client connecting
// meanwhile, as a test's next connection does after the one that checked
// for a window manager. It skips tb on a system other than Linux and where
// Xvfb is not installed.
func Start(tb testing.TB) string {
	tb.Helper()
	if runtime.GOOS != "linux" {
		tb.Skip("Xvfb runs on Linux")
	}
	xvfb, err := exec.LookPath("Xvfb")
	if err != nil {
		tb.Skip("Xvfb is not installed")
	}
	displayNumber, displayWriter, err := os.Pipe()
	if err != nil {
		tb.Fatal(err)
	}
	defer displayNumber.Close()
	// -noreset keeps the server up as its last client goes: one resetting
	// refuses the next client's connection while it does.
	server := exec.Command(xvfb, "-displayfd", "3", "-nolisten", "tcp", "-nolisten", "unix", "-noreset", "-screen", "0", "1024x768x24")
	server.ExtraFiles = []*os.File{displayWriter}
	if err := server.Start(); err != nil {
		tb.Fatal(err)
	}
	displayWriter.Close()
	tb.Cleanup(func() {
		// Stopped rather than killed, Xvfb removes its lock file.
		server.Process.Signal(syscall.SIGTERM)
		server.Wait()
	})
	display, err := bufio.NewReader(displayNumber).ReadString('\n')
	if err != nil {
		tb.Fatalf("Xvfb told no display: %v", err)
	}
	return ":" + strings.TrimSpace(display)
}

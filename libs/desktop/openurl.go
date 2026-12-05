// Package desktop asks a desktop system, Windows, macOS or Linux, for what it
// does through its own commands, such as opening a URL. It imports the
// standard library alone.
package desktop

import (
	"errors"
	"os/exec"
	"runtime"
)

// OpenURL asks the system to open url with what it has registered for the
// scheme, the default browser for https://, the Steam client for steam://,
// through its own command: rundll32 on Windows, open on macOS and xdg-open on
// Linux. Elsewhere it answers errors.ErrUnsupported. The command is started
// and waited for on a goroutine of its own, so its error is only one that
// could not start it: a URL nothing takes is not told. It may be called from
// any goroutine.
func OpenURL(url string) error {
	command, err := newOpenURLCommand(runtime.GOOS, url)
	if err != nil {
		return err
	}
	if err := command.Start(); err != nil {
		return err
	}
	go func() { _ = command.Wait() }()
	return nil
}

// newOpenURLCommand answers the command that opens url on system, a
// runtime.GOOS, or errors.ErrUnsupported for a system with none.
func newOpenURLCommand(system, url string) (*exec.Cmd, error) {
	switch system {
	case "windows":
		return exec.Command("rundll32", "url.dll,FileProtocolHandler", url), nil
	case "darwin":
		return exec.Command("open", url), nil
	case "linux":
		return exec.Command("xdg-open", url), nil
	default:
		return nil, errors.ErrUnsupported
	}
}

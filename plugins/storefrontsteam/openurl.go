//go:build windows || linux || darwin

package storefrontsteam

import (
	"os/exec"
	"runtime"
)

// openURL asks the system to open url with what it has registered for the
// scheme: the Steam client for steam://, the default browser for https://.
// The command is started and waited for on a goroutine of its own, so its
// error is only one that could not start it.
func openURL(url string) error {
	var command *exec.Cmd
	switch runtime.GOOS {
	case "windows":
		command = exec.Command("rundll32", "url.dll,FileProtocolHandler", url)
	case "darwin":
		command = exec.Command("open", url)
	default:
		command = exec.Command("xdg-open", url)
	}
	if err := command.Start(); err != nil {
		return err
	}
	go func() { _ = command.Wait() }()
	return nil
}

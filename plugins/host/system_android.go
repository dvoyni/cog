//go:build amd64 || arm64

package host

import (
	"errors"

	"github.com/dvoyni/cog/kernel"
)

// errAndroidUnbuilt is what Init fails the spawn with on Android, whose
// window system and input source the plugin has yet to implement.
var errAndroidUnbuilt = errors.New("host: Android's window system is not built yet")

// nativeState is what Android's window system shares with its input source:
// nothing yet, as neither is built.
type nativeState struct{}

// bindSystem binds nothing and answers errAndroidUnbuilt, which fails the
// spawn.
func bindSystem(*kernel.Configurator, *Plugin, *Config) error {
	return errAndroidUnbuilt
}

// startSystem does nothing: the spawn failed in bindSystem.
func startSystem(*Plugin) error { return nil }

// stopSystem does nothing: the spawn failed in bindSystem.
func stopSystem(*Plugin) {}

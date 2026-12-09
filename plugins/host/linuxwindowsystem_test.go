//go:build (windows || linux || darwin) && (amd64 || arm64)

package host_test

import (
	"testing"

	"github.com/dvoyni/cog/plugins/host"
)

func TestLinuxWindowSystemUnmarshalsItsName(t *testing.T) {
	for name, want := range map[string]host.LinuxWindowSystem{
		"auto":    host.LinuxWindowSystemAuto,
		"x11":     host.LinuxWindowSystemX11,
		"wayland": host.LinuxWindowSystemWayland,
	} {
		system := host.LinuxWindowSystemWayland + 1
		if err := system.UnmarshalText([]byte(name)); err != nil || system != want {
			t.Errorf("%s unmarshalled to %v, %v, want %v", name, system, err, want)
		}
	}
	system := host.LinuxWindowSystemX11
	if err := system.UnmarshalText([]byte("xwayland")); err == nil || system != host.LinuxWindowSystemX11 {
		t.Errorf("xwayland unmarshalled to %v, %v, want it refused and the system kept", system, err)
	}
}

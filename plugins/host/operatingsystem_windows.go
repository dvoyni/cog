//go:build amd64 || arm64

package host

import (
	"fmt"

	"github.com/dvoyni/cog/plugins/platform"
	"golang.org/x/sys/windows"
)

// operatingSystemName is the name the plugin answers on Windows.
const operatingSystemName = platform.OperatingSystemWindows

// makeOperatingSystem answers Windows's version and build from ntdll's
// RtlGetVersion, which tells the true version where GetVersionEx tells the
// one the manifest declares, as 10.0.26100, and no device.
func makeOperatingSystem() operatingSystem {
	info := windows.RtlGetVersion()
	return operatingSystem{version: fmt.Sprintf("%d.%d.%d", info.MajorVersion, info.MinorVersion, info.BuildNumber)}
}

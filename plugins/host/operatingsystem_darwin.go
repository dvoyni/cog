//go:build !ios && (amd64 || arm64)

package host

import (
	"github.com/dvoyni/cog/plugins/platform"
	"golang.org/x/sys/unix"
)

// operatingSystemName is the name the plugin answers on macOS. Go builds
// _darwin files for iOS too, which the build constraint keeps this one out
// of, so that iOS never answers macOS.
const operatingSystemName = platform.OperatingSystemMacOS

// makeOperatingSystem answers macOS's product version from the sysctl
// kern.osproductversion, as 14.5, "" where it cannot be read, and no device.
func makeOperatingSystem() operatingSystem {
	version, _ := unix.Sysctl("kern.osproductversion")
	return operatingSystem{version: version}
}

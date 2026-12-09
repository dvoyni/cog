//go:build !android && (amd64 || arm64)

package host

import (
	"github.com/dvoyni/cog/plugins/platform"
	"golang.org/x/sys/unix"
)

// operatingSystemName is the name the plugin answers on Linux. Go builds
// _linux files for Android too, which the build constraint keeps this one
// out of, so that Android never answers Linux.
const operatingSystemName = platform.OperatingSystemLinux

// makeOperatingSystem answers the kernel's release from uname, as
// 6.8.0-45-generic, since Linux distributions share no version of their
// own, "" where it cannot be read, and no device.
func makeOperatingSystem() operatingSystem {
	var name unix.Utsname
	if err := unix.Uname(&name); err != nil {
		return operatingSystem{}
	}
	return operatingSystem{version: unix.ByteSliceToString(name.Release[:])}
}

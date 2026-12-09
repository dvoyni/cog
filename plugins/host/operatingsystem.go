//go:build (windows || linux || darwin) && (amd64 || arm64)

package host

// operatingSystem is the plugin's platform.OperatingSystemSocket: it answers
// the system the plugin is built for, operatingSystemName of the system's
// own file, and the version and the device makeOperatingSystem, of that file
// too, read as the plugin initialized, which last the run. It shares nothing
// with the plugin, so platform may call it from any job, and it holds no
// reference to the plugin.
type operatingSystem struct {
	version, deviceModel, deviceManufacturer string
}

// Name answers operatingSystemName, one of platform's OperatingSystem…
// constants, chosen by the build's tags.
func (operatingSystem) Name() string { return operatingSystemName }

// Version answers the system's version as makeOperatingSystem read it, ""
// where it could not.
func (s operatingSystem) Version() string { return s.version }

// DeviceModel answers the device's model as makeOperatingSystem read it: ""
// on a desktop.
func (s operatingSystem) DeviceModel() string { return s.deviceModel }

// DeviceManufacturer answers the device's maker as makeOperatingSystem read
// it: "" on a desktop.
func (s operatingSystem) DeviceManufacturer() string { return s.deviceManufacturer }

package headless

// operatingSystem is the plugin's platform.OperatingSystemSocket: it answers
// the system Config names, which a test sets to pretend to be another, such
// as Android on a desktop.
type operatingSystem struct {
	name, version, deviceModel, deviceManufacturer string
}

// Name answers Config.OperatingSystem.
func (s operatingSystem) Name() string { return s.name }

// Version answers Config.OperatingSystemVersion.
func (s operatingSystem) Version() string { return s.version }

// DeviceModel answers Config.DeviceModel.
func (s operatingSystem) DeviceModel() string { return s.deviceModel }

// DeviceManufacturer answers Config.DeviceManufacturer.
func (s operatingSystem) DeviceManufacturer() string { return s.deviceManufacturer }

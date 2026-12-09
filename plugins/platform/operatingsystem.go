package platform

import "github.com/dvoyni/cog/kernel"

// The names of the operating systems platform knows, which
// OperatingSystem.Name answers: the player's names for them, not Go's GOOS,
// so macOS is "macos", not "darwin", and the browser "web", not "js". They
// are plain strings, so a binding answers a name platform does not know as
// well.
const (
	// OperatingSystemUnknown is the name answered when no system is told,
	// as with no OperatingSystemSocket bound.
	OperatingSystemUnknown = ""
	// OperatingSystemWindows is Microsoft Windows.
	OperatingSystemWindows = "windows"
	// OperatingSystemMacOS is Apple's macOS.
	OperatingSystemMacOS = "macos"
	// OperatingSystemLinux is a Linux desktop.
	OperatingSystemLinux = "linux"
	// OperatingSystemAndroid is Android.
	OperatingSystemAndroid = "android"
	// OperatingSystemIOS is Apple's iOS.
	OperatingSystemIOS = "ios"
	// OperatingSystemWeb is a web browser.
	OperatingSystemWeb = "web"
)

// operatingSystem is the OperatingSystem resource: it asks the
// OperatingSystemSocket bound each answer.
type operatingSystem struct {
	// socket is the OperatingSystemSocket, bound or not.
	socket kernel.ExclusiveSocket[OperatingSystemSocket]
}

// Name answers the operating system the game runs on: one of the
// OperatingSystem… constants, or a name of the binding's own, and
// OperatingSystemUnknown when nothing is bound.
func (o operatingSystem) Name() string {
	if socket := o.socket.Get(); socket != nil {
		return socket.Name()
	}
	return OperatingSystemUnknown
}

// Version answers the system's version as the system tells it, such as
// 10.0.26100 on Windows or 15 on Android, and "" where it is not known or
// nothing is bound.
func (o operatingSystem) Version() string {
	if socket := o.socket.Get(); socket != nil {
		return socket.Version()
	}
	return ""
}

// DeviceModel answers the model of the device the game runs on as its system
// tells it, such as moto g06, and "" where the system tells none, as on a
// desktop, or nothing is bound.
func (o operatingSystem) DeviceModel() string {
	if socket := o.socket.Get(); socket != nil {
		return socket.DeviceModel()
	}
	return ""
}

// DeviceManufacturer answers who made the device the game runs on as its
// system tells it, such as motorola, and "" where the system tells none, as
// on a desktop, or nothing is bound.
func (o operatingSystem) DeviceManufacturer() string {
	if socket := o.socket.Get(); socket != nil {
		return socket.DeviceManufacturer()
	}
	return ""
}

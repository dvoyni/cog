//go:build !android && (amd64 || arm64)

package host

import "github.com/dvoyni/cog/plugins/host/internal/dbus"

// linuxScreenSaverReason is why the plugin inhibits the session's
// screensaver, as SDL tells it.
const linuxScreenSaverReason = "Playing a game"

// linuxScreenSaver is what X11 and Wayland alike keep of the device kept
// awake: whether the plugin keeps it awake, and the session's screensaver
// inhibited over D-Bus meanwhile, which KDE, GNOME, Xfce and others heed
// whatever the window system, beside the window system's own way, which
// keeps a session with no such service awake.
type linuxScreenSaver struct {
	keptAwake  bool
	inhibition dbus.ScreenSaverInhibition
}

// keepAwake keeps whether the plugin keeps the device awake, inhibiting the
// session's screensaver for the app's ID while it does, where the session has
// a bus, and releasing the inhibition otherwise.
func (s *linuxScreenSaver) keepAwake(keptAwake bool) {
	s.keptAwake = keptAwake
	if keptAwake {
		_ = s.inhibition.Inhibit(readAppID(), linuxScreenSaverReason)
		return
	}
	s.inhibition.Release()
}

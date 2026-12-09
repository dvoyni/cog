package x11

// The requests that keep the server's screensaver off: the core request
// resetting it, and MIT-SCREEN-SAVER's suspending it, its minor opcode.
const (
	opcodeForceScreenSaver = 115
	screenSaverSuspend     = 5
)

// ResetScreenSaver sends the core ForceScreenSaver request in its Reset
// mode, as Xlib's XResetScreenSaver does, which restarts the server's idle
// timer as a key pressed would, ending the screensaver where it shows.
func (c *Conn) ResetScreenSaver() error {
	c.Begin(opcodeForceScreenSaver, 0)
	_, err := c.Send()
	return err
}

// CanSuspendScreenSaver answers whether the server's MIT-SCREEN-SAVER, at
// 1.1 or later, suspends the screensaver, which SuspendScreenSaver needs.
func (c *Conn) CanSuspendScreenSaver() bool {
	extension := &c.extensions.ScreenSaver
	return extension.Present && (extension.Major > 1 || extension.Major == 1 && extension.Minor >= 1)
}

// SuspendScreenSaver sends MIT-SCREEN-SAVER's Suspend, as Xlib's
// XScreenSaverSuspend does: while suspended is true the server's
// screensaver and its display power management stay off for the
// connection, until it asks otherwise or closes. It does nothing where the
// server cannot suspend it.
func (c *Conn) SuspendScreenSaver(suspended bool) error {
	if !c.CanSuspendScreenSaver() {
		return nil
	}
	var value uint32
	if suspended {
		value = 1
	}
	c.Begin(c.extensions.ScreenSaver.Opcode, screenSaverSuspend).Uint32(value)
	_, err := c.Send()
	return err
}

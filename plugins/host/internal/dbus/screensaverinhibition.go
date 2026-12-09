package dbus

// The screensaver's service on the session bus, as KDE, GNOME, Xfce and
// others serve it: its name, object and interface.
const (
	screenSaverName      = "org.freedesktop.ScreenSaver"
	screenSaverPath      = "/org/freedesktop/ScreenSaver"
	screenSaverInterface = "org.freedesktop.ScreenSaver"
)

// unInhibit is the screensaver's UnInhibit, which hands an inhibition back
// by its cookie, prepared once.
var unInhibit = NewMethod(screenSaverName, screenSaverPath, screenSaverInterface, "UnInhibit", "u", nil)

// A ScreenSaverInhibition keeps the session's screensaver off, and the
// display awake with it, through org.freedesktop.ScreenSaver's Inhibit on the
// session bus, as SDL does: it keeps the cookie Inhibit answers until Release
// hands it back with UnInhibit. The session also ends an inhibition as the
// connection that asked it closes, as a process's end closes it. A session
// with no such service refuses Inhibit, and then nothing is kept off.
//
// A ScreenSaverInhibition is used from one goroutine, the main thread, with
// no lock. Its zero value inhibits nothing.
type ScreenSaverInhibition struct {
	// conn is the connection Inhibit was asked over, nil while none was;
	// answered is whether the session answered it, and cookie the
	// inhibition's, zero until it answers or where it refused.
	conn     *Conn
	answered bool
	cookie   uint32
}

// Inhibit asks the session's screensaver to stay off for application,
// reason saying why, as "Playing a game", over a connection of its own to
// the session bus, unless it asked already. The answer comes from a later
// Poll. It answers why it could not ask, such as where the session has no
// bus.
func (s *ScreenSaverInhibition) Inhibit(application, reason string) error {
	if s.conn != nil {
		return nil
	}
	conn, err := Dial(SessionBusAddress())
	if err != nil {
		return err
	}
	return s.inhibitOver(conn, application, reason)
}

// Poll reads the session's answer to Inhibit, keeping the cookie it answers,
// until it has. A connection broken is left as it is: the session ended the
// inhibition with it.
func (s *ScreenSaverInhibition) Poll() {
	if s.conn != nil && !s.answered {
		_ = s.conn.Poll()
	}
}

// Release hands the inhibition back with UnInhibit, where the session
// answered Inhibit with a cookie, and closes the connection, which ends an
// inhibition the session has yet to answer. It does nothing where Inhibit
// was not asked.
func (s *ScreenSaverInhibition) Release() {
	if s.conn == nil {
		return
	}
	if s.cookie != 0 {
		s.conn.Begin(unInhibit).Uint32(s.cookie)
		_, _ = s.conn.Send(0)
	}
	_ = s.conn.Close()
	*s = ScreenSaverInhibition{}
}

// inhibitOver asks Inhibit over conn, which it keeps, closing it where the
// call could not be sent.
func (s *ScreenSaverInhibition) inhibitOver(conn *Conn, application, reason string) error {
	s.conn = conn
	encoder := conn.Begin(NewMethod(screenSaverName, screenSaverPath, screenSaverInterface, "Inhibit", "ss", s.answerInhibit))
	encoder.String(application)
	encoder.String(reason)
	if _, err := conn.Send(0); err != nil {
		s.Release()
		return err
	}
	return nil
}

// answerInhibit keeps that Inhibit was answered, and the cookie of its
// reply, nothing of an error.
func (s *ScreenSaverInhibition) answerInhibit(_ uint64, m *Message) {
	s.answered = true
	if m.Type() != TypeMethodReturn {
		return
	}
	body := m.Body()
	s.cookie = body.Uint32()
}

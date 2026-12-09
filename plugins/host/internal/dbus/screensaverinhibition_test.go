package dbus

import (
	"slices"
	"strconv"
	"testing"
)

// screenSaverCalls answers each call the connection wrote as its member and
// its arguments, for a test to compare.
func screenSaverCalls(t *testing.T, transport *memoryTransport) []string {
	t.Helper()
	var calls []string
	for _, m := range sentMessages(t, transport.written) {
		call := string(m.Destination()) + " " + string(m.Path()) + " " + string(m.Interface()) + "." + string(m.Member())
		body := m.Body()
		switch string(m.Signature()) {
		case "ss":
			call += " " + string(body.String())
			call += " " + string(body.String())
		case "u":
			call += " " + strconv.FormatUint(uint64(body.Uint32()), 10)
		}
		calls = append(calls, call)
	}
	transport.written = transport.written[:0]
	return calls
}

func TestAnInhibitionAnsweredIsHandedBackWithItsCookie(t *testing.T) {
	conn, transport := connected(t)
	var inhibition ScreenSaverInhibition
	if err := inhibition.inhibitOver(conn, "Feuds", "Playing a game"); err != nil {
		t.Fatal(err)
	}
	inhibited := screenSaverCalls(t, transport)
	transport.incoming = reply(2, "u", func(encoder *Encoder) { encoder.Uint32(7) })
	inhibition.Poll()
	inhibition.Release()

	if want := []string{"org.freedesktop.ScreenSaver /org/freedesktop/ScreenSaver org.freedesktop.ScreenSaver.Inhibit Feuds Playing a game"}; !slices.Equal(inhibited, want) {
		t.Errorf("Inhibit wrote %q, want %q", inhibited, want)
	}
	if calls, want := screenSaverCalls(t, transport), []string{"org.freedesktop.ScreenSaver /org/freedesktop/ScreenSaver org.freedesktop.ScreenSaver.UnInhibit 7"}; !slices.Equal(calls, want) {
		t.Errorf("Release wrote %q, want %q", calls, want)
	}
	if !transport.closed {
		t.Error("Release left the connection open")
	}
}

func TestAnInhibitionRefusedOrUnansweredIsEndedByClosingTheConnection(t *testing.T) {
	for _, test := range []struct {
		name   string
		answer []byte
	}{
		{"refused", encodeMessage(TypeError, 1002, headerFields{destination: ":1.42", sender: busName, errorName: "org.freedesktop.DBus.Error.ServiceUnknown", replySerial: 2}, nil)},
		{"unanswered", nil},
	} {
		t.Run(test.name, func(t *testing.T) {
			conn, transport := connected(t)
			var inhibition ScreenSaverInhibition
			if err := inhibition.inhibitOver(conn, "Feuds", "Playing a game"); err != nil {
				t.Fatal(err)
			}
			screenSaverCalls(t, transport)
			transport.incoming = test.answer
			inhibition.Poll()
			inhibition.Release()

			if calls := screenSaverCalls(t, transport); len(calls) != 0 {
				t.Errorf("Release wrote %q, want nothing", calls)
			}
			if !transport.closed {
				t.Error("Release left the connection open")
			}
		})
	}
}

func TestAnInhibitionNeverAskedReleasesNothing(t *testing.T) {
	var inhibition ScreenSaverInhibition
	inhibition.Poll()
	inhibition.Release()
}

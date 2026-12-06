package dbus

import (
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"testing"
	"time"
)

// onBusEnv marks a test run again under dbus-run-session, its bus the
// session's.
const onBusEnv = "COG_DBUS_TEST_ON_BUS"

// sessionConfig is a session bus of the test's own, its socket under /tmp,
// whose path stays inside a unix socket's limit where $TMPDIR's would not, as
// on macOS. dbus-run-session is given it since a system's own session.conf
// may listen only where the test cannot, as Homebrew's listens on launchd.
const sessionConfig = `<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN"
 "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig>
  <type>session</type>
  <listen>unix:tmpdir=/tmp</listen>
  <auth>EXTERNAL</auth>
  <policy context="default">
    <allow send_destination="*" eavesdrop="true"/>
    <allow eavesdrop="true"/>
    <allow own="*"/>
  </policy>
</busconfig>
`

// onSessionBus runs test against a session bus of its own: it runs the test
// again under dbus-run-session, and skips where there is none.
func onSessionBus(t *testing.T, test func(t *testing.T, address string)) {
	if os.Getenv(onBusEnv) != "" {
		test(t, SessionBusAddress())
		return
	}
	runSession, err := exec.LookPath("dbus-run-session")
	if err != nil {
		t.Skip("no dbus-run-session, so no session bus to test against")
	}
	config := filepath.Join(t.TempDir(), "session.conf")
	if err := os.WriteFile(config, []byte(sessionConfig), 0o600); err != nil {
		t.Fatal(err)
	}
	command := exec.Command(runSession, "--config-file="+config, "--",
		os.Args[0], "-test.run=^"+t.Name()+"$", "-test.count=1", "-test.v")
	command.Env = append(os.Environ(), onBusEnv+"=1")
	output, err := command.CombinedOutput()
	if err != nil {
		t.Fatalf("under dbus-run-session: %v\n%s", err, output)
	}
	t.Logf("under dbus-run-session:\n%s", output)
}

// pollUntil polls every connection until done answers true, failing the test
// after a while. It allocates nothing.
func pollUntil(t *testing.T, done func() bool, conns ...*Conn) {
	t.Helper()
	deadline := time.Now().Add(5 * time.Second)
	for !done() {
		for _, c := range conns {
			if err := c.Poll(); err != nil {
				t.Fatal(err)
			}
		}
		if time.Now().After(deadline) {
			t.Fatal("the bus did not answer in 5 s")
		}
		runtime.Gosched()
	}
}

func TestACallIsAnsweredAndASignalReceivedOverARealSessionBus(t *testing.T) {
	onSessionBus(t, func(t *testing.T, address string) {
		const emitterName = "org.cogtest.Emitter"
		caller, err := Dial(address)
		if err != nil {
			t.Fatal(err)
		}
		defer caller.Close()
		emitter, err := Dial(address)
		if err != nil {
			t.Fatal(err)
		}
		defer emitter.Close()

		var owner string
		ownerChanged := false
		if _, err := caller.Subscribe(Match{Sender: busName, Interface: busInterface, Member: "NameOwnerChanged"}, 1, func(tag uint64, m *Message) {
			body := m.Body()
			name, _, newOwner := body.String(), body.String(), body.String()
			if tag == 1 && string(name) == emitterName && body.Err() == nil {
				owner, ownerChanged = string(newOwner), true
			}
		}); err != nil {
			t.Fatal(err)
		}
		committed := 0
		if _, err := caller.Subscribe(Match{Path: inputContextPath, Interface: inputContextInterface, Member: "CommitText"}, 2, func(tag uint64, m *Message) {
			if tag == 2 && string(readCommitText(m)) == "日本" {
				committed++
			}
		}); err != nil {
			t.Fatal(err)
		}
		answered, answeredTag, answeredOwner := 0, uint64(0), ""
		getNameOwner := NewMethod(busName, busPath, busInterface, "GetNameOwner", "s", func(tag uint64, m *Message) {
			body := m.Body()
			name := body.String()
			if m.Type() == TypeMethodReturn && body.Err() == nil {
				if answeredOwner == "" {
					answeredOwner = string(name)
				}
				answered++
				answeredTag = tag
			}
		})
		acquired := false
		requestName := NewMethod(busName, busPath, busInterface, "RequestName", "su", func(_ uint64, m *Message) {
			body := m.Body()
			acquired = m.Type() == TypeMethodReturn && body.Uint32() == 1
		})

		pollUntil(t, func() bool { return caller.UniqueName() != "" && emitter.UniqueName() != "" }, caller, emitter)

		e := emitter.Begin(requestName)
		e.String(emitterName)
		e.Uint32(4) // DBUS_NAME_FLAG_DO_NOT_QUEUE
		if _, err := emitter.Send(0); err != nil {
			t.Fatal(err)
		}
		pollUntil(t, func() bool { return acquired && ownerChanged }, caller, emitter)
		if owner != emitter.UniqueName() {
			t.Fatalf("NameOwnerChanged's new owner = %q, want %q", owner, emitter.UniqueName())
		}

		caller.Begin(getNameOwner).String(emitterName)
		if _, err := caller.Send(9); err != nil {
			t.Fatal(err)
		}
		if answered != 0 {
			t.Fatal("the reply was told before Poll")
		}
		pollUntil(t, func() bool { return answered == 1 }, caller, emitter)
		if answeredOwner != emitter.UniqueName() || answeredTag != 9 {
			t.Fatalf("GetNameOwner answered %q with tag %d, want %q and 9", answeredOwner, answeredTag, emitter.UniqueName())
		}

		commitSignal := newSignal(caller.UniqueName(), inputContextPath, inputContextInterface, "CommitText", "v")
		round := func() {
			caller.Begin(getNameOwner).String(emitterName)
			if _, err := caller.Send(9); err != nil {
				t.Fatal(err)
			}
			commitText(emitter.Begin(commitSignal), "日本")
			if _, err := emitter.Send(0); err != nil {
				t.Fatal(err)
			}
			wantAnswered, wantCommitted := answered+1, committed+1
			pollUntil(t, func() bool { return answered == wantAnswered && committed == wantCommitted }, caller, emitter)
		}
		round()
		if allocs := testing.AllocsPerRun(100, round); allocs != 0 {
			t.Errorf("a call, its reply and a signal over the bus allocate %v times, want 0", allocs)
		}
	})
}

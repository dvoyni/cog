package dbus

import (
	"bufio"
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"slices"
	"strings"
	"testing"
	"time"
)

// standInEnv names the IBus services a run of the test binary stands in
// for, on the session bus, instead of running the tests.
const standInEnv = "COG_DBUS_TEST_IBUS_STAND_IN"

// standInContextPath is the input context the stand-in creates.
const standInContextPath = "/org/freedesktop/IBus/InputContext_1"

func TestMain(m *testing.M) {
	if names := os.Getenv(standInEnv); names != "" {
		if err := serveStandIn(strings.Split(names, ",")); err != nil {
			fmt.Fprintln(os.Stderr, "stand-in IBus:", err)
			os.Exit(1)
		}
		os.Exit(0)
	}
	os.Exit(m.Run())
}

// standIn is an IBus service on the session bus, owning the names it was
// given, its input context answering ProcessKeyEvent by the keyval:
//
//	a  consumed, committing "あ" first
//	b  not consumed
//	c  consumed, committing its capabilities, whether it has the focus and
//	   the candidates' place
//	f  consumed, forwarding F with the same keycode and state first
//	q  consumed, then giving up its names
//	s  never answered
//	w  not consumed, answered after the next key, or as the next w comes
type standIn struct {
	conn     *Conn
	names    []string
	client   string
	caps     uint32
	focused  bool
	area     string // the candidates' place, "none" until set
	deferred uint32 // the serial of a w's call, answered after the next key
}

// serveStandIn serves as a stand-in IBus owning names, telling "ready" on
// its output once it owns them, until its input closes.
func serveStandIn(names []string) error {
	conn, err := Dial(SessionBusAddress())
	if err != nil {
		return err
	}
	s := &standIn{conn: conn, names: names, area: "none"}
	conn.calls = s.called
	owned := 0
	var refused error
	requestName := NewMethod(busName, busPath, busInterface, "RequestName", "su", func(_ uint64, m *Message) {
		body := m.Body()
		if m.Type() != TypeMethodReturn || body.Uint32() != 1 {
			refused = fmt.Errorf("a name was refused: %s", m.ErrorName())
		}
		owned++
	})
	for _, name := range names {
		e := conn.Begin(requestName)
		e.String(name)
		e.Uint32(4) // DBUS_NAME_FLAG_DO_NOT_QUEUE
		if _, err := conn.Send(0); err != nil {
			return err
		}
	}
	go func() {
		_, _ = io.Copy(io.Discard, os.Stdin)
		os.Exit(0)
	}()
	told := false
	for {
		if err := conn.Poll(); err != nil {
			return err
		}
		if refused != nil {
			return refused
		}
		if !told && owned == len(names) {
			fmt.Println("ready")
			told = true
		}
		time.Sleep(100 * time.Microsecond)
	}
}

// called answers a call made of the stand-in.
func (s *standIn) called(_ uint64, m *Message) {
	body := m.Body()
	switch string(m.Member()) {
	case "CreateInputContext":
		s.client = string(m.Sender())
		s.reply(m.Serial(), "o", func(e *Encoder) { e.ObjectPath(standInContextPath) })
	case "SetCapabilities":
		s.caps = body.Uint32()
	case "FocusIn":
		s.focused = true
	case "FocusOut":
		s.focused = false
	case "SetCursorLocation", "SetCursorLocationRelative":
		x, y, w, h := body.Int32(), body.Int32(), body.Int32(), body.Int32()
		s.area = fmt.Sprintf("%s(%d,%d,%d,%d)", m.Member(), x, y, w, h)
	case "ProcessKeyEvent":
		keyval, keycode, state := body.Uint32(), body.Uint32(), body.Uint32()
		s.processKeyEvent(m.Serial(), keyval, keycode, state)
	}
}

func (s *standIn) processKeyEvent(serial, keyval, keycode, state uint32) {
	consumed := false
	switch keyval {
	case 'a':
		s.commit("あ")
		consumed = true
	case 'c':
		s.commit(fmt.Sprintf("caps=%d focused=%t area=%s", s.caps, s.focused, s.area))
		consumed = true
	case 'f':
		s.signal("ForwardKeyEvent", "uuu", func(e *Encoder) { keyEvent(e, 'F', keycode, state) })
		consumed = true
	case 'q':
		s.answer(serial, true)
		releaseName := NewMethod(busName, busPath, busInterface, "ReleaseName", "s", nil)
		for _, name := range s.names {
			s.conn.Begin(releaseName).String(name)
			_, _ = s.conn.Send(0)
		}
		return
	case 's':
		return
	case 'w':
		if s.deferred != 0 {
			s.answer(s.deferred, false)
		}
		s.deferred = serial
		return
	}
	s.answer(serial, consumed)
	if s.deferred != 0 {
		s.answer(s.deferred, false)
		s.deferred = 0
	}
}

func (s *standIn) answer(serial uint32, consumed bool) {
	s.reply(serial, "b", func(e *Encoder) { e.Bool(consumed) })
}

func (s *standIn) commit(text string) {
	s.signal("CommitText", "v", func(e *Encoder) { commitText(e, text) })
}

// reply sends the client the reply to the call of serial.
func (s *standIn) reply(serial uint32, signature string, body func(e *Encoder)) {
	m := &Method{header: encodeHeader(TypeMethodReturn, flagNoReplyExpected, headerFields{
		destination: s.client, replySerial: serial, signature: signature,
	})}
	body(s.conn.Begin(m))
	_, _ = s.conn.Send(0)
}

// signal sends the client a signal of the input context.
func (s *standIn) signal(member, signature string, body func(e *Encoder)) {
	body(s.conn.Begin(newSignal(s.client, standInContextPath, ibusInputContext, member, signature)))
	_, _ = s.conn.Send(0)
}

// startStandIn runs a stand-in IBus owning names on the session bus, in a
// process of its own, so that what it allocates is not the test's, until
// the test ends.
func startStandIn(t *testing.T, names ...string) {
	t.Helper()
	command := exec.Command(os.Args[0], "-test.run=^$")
	command.Env = append(os.Environ(), standInEnv+"="+strings.Join(names, ","))
	command.Stderr = os.Stderr
	stdin, err := command.StdinPipe()
	if err != nil {
		t.Fatal(err)
	}
	stdout, err := command.StdoutPipe()
	if err != nil {
		t.Fatal(err)
	}
	if err := command.Start(); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() {
		_ = stdin.Close()
		_ = command.Wait()
	})
	if line, err := bufio.NewReader(stdout).ReadString('\n'); line != "ready\n" {
		t.Fatalf("the stand-in IBus said %q, %v, want ready", line, err)
	}
}

// recorder logs what an input context tells it, or, quiet, counts it alone.
type recorder struct {
	log           []string
	quiet         bool
	keys, commits int
}

func (r *recorder) Key(tag uint64) {
	r.keys++
	if !r.quiet {
		r.log = append(r.log, fmt.Sprintf("key %d", tag))
	}
}

func (r *recorder) ForwardKey(keyval, keycode, state uint32) {
	r.log = append(r.log, fmt.Sprintf("forward %c %d %#x", rune(keyval), keycode, state))
}

func (r *recorder) CommitText(text []byte) {
	r.commits++
	if !r.quiet {
		r.log = append(r.log, "commit "+string(text))
	}
}

// newTestInputContext answers an input context looking for the IME in env.
func newTestInputContext(t *testing.T, env environment, timeout time.Duration, handler InputHandler) *InputContext {
	c := NewInputContext(timeout, handler)
	c.environment = func() environment { return env }
	t.Cleanup(c.Close)
	return c
}

// pollDrainedIC polls c until it holds nothing, failing the test after a
// while. It allocates nothing.
func pollDrainedIC(t *testing.T, c *InputContext) {
	t.Helper()
	pollUntil(t, func() bool {
		c.Poll()
		return c.head == len(c.queue)
	})
}

// press hands c the key keyval, its keycode 30, failing the test where it is
// not held.
func press(t *testing.T, c *InputContext, tag uint64, keyval rune, state uint32) {
	t.Helper()
	if !c.ProcessKeyEvent(tag, uint32(keyval), 30, state) {
		t.Fatalf("key %d (%c) is not held", tag, keyval)
	}
}

func checkLog(t *testing.T, r *recorder, want ...string) {
	t.Helper()
	if !slices.Equal(r.log, want) {
		t.Fatalf("told %q, want %q", r.log, want)
	}
}

func TestAStandInIBusConsumesCommitsAndForwardsKeysTheirOrderKept(t *testing.T) {
	onSessionBus(t, func(t *testing.T, address string) {
		startStandIn(t, ibusPortalService)
		r := &recorder{}
		c := newTestInputContext(t, environment{sessionBus: address}, 5*time.Second, r)
		c.FocusIn()
		press(t, c, 1, 'b', 0)
		press(t, c, 2, 'a', 0)
		press(t, c, 3, 'f', 0)
		press(t, c, 4, 'w', 0)
		press(t, c, 5, 'b', 0)
		press(t, c, 6, 'b', ReleaseMask)
		press(t, c, 7, 'c', 0)
		pollDrainedIC(t, c)
		checkLog(t, r, "key 1", "commit あ", "forward F 30 0x0", "key 4", "key 5", "key 6",
			fmt.Sprintf("commit caps=%d focused=true area=none", ibusCapFocus))
		if !c.Found() || c.Gone() {
			t.Errorf("with the stand-in answering Found() = %v and Gone() = %v, want it found", c.Found(), c.Gone())
		}

		r.quiet = true
		round := func() {
			c.ProcessKeyEvent(8, 'a', 30, 0)
			c.ProcessKeyEvent(9, 'b', 30, 0)
			pollDrainedIC(t, c)
		}
		round()
		keys, commits := r.keys, r.commits
		if allocs := testing.AllocsPerRun(100, round); allocs != 0 {
			t.Errorf("a consumed key with its commit and a key let through allocate %v times, want 0", allocs)
		}
		if r.keys-keys != 101 || r.commits-commits != 101 {
			t.Errorf("told %d keys and %d commits, want 101 each", r.keys-keys, r.commits-commits)
		}

		// Each w is answered as the next comes, so one key is always held.
		press(t, c, 10, 'w', 0)
		want := r.keys
		toldOne := func() bool {
			c.Poll()
			return r.keys == want
		}
		pipelined := func() {
			c.ProcessKeyEvent(11, 'w', 30, 0)
			want++
			pollUntil(t, toldOne)
		}
		pipelined()
		if allocs := testing.AllocsPerRun(1000, pipelined); allocs != 0 {
			t.Errorf("keys held while an earlier one is still held allocate %v times, want 0", allocs)
		}
		if len(c.queue) != 1 {
			t.Errorf("the queue holds %d events, want the one key still held", len(c.queue))
		}
	})
}

func TestAKeyASilentStandInIBusNeverAnswersGoesThroughOnceItsTimeIsUp(t *testing.T) {
	onSessionBus(t, func(t *testing.T, address string) {
		startStandIn(t, ibusPortalService)
		const timeout = 100 * time.Millisecond
		r := &recorder{}
		c := newTestInputContext(t, environment{sessionBus: address}, timeout, r)
		c.FocusIn()
		press(t, c, 1, 'b', 0)
		pollDrainedIC(t, c)
		start := time.Now()
		press(t, c, 2, 's', 0)
		pollDrainedIC(t, c)
		if waited := time.Since(start); waited < timeout {
			t.Errorf("the unanswered key went through after %v, want at least %v", waited, timeout)
		}
		checkLog(t, r, "key 1", "key 2")
		if c.ProcessKeyEvent(3, 'b', 30, 0) {
			t.Fatal("a key is held while the IME that timed out counts as gone")
		}

		c.FocusOut()
		c.FocusIn()
		press(t, c, 4, 'a', 0)
		pollDrainedIC(t, c)
		checkLog(t, r, "key 1", "key 2", "commit あ")
	})
}

func TestTheIMEIsDroppedWhenItsNameChangesOwner(t *testing.T) {
	onSessionBus(t, func(t *testing.T, address string) {
		startStandIn(t, ibusPortalService)
		r := &recorder{}
		c := newTestInputContext(t, environment{sessionBus: address}, 5*time.Second, r)
		c.FocusIn()
		press(t, c, 1, 'q', 0)
		press(t, c, 2, 'w', 0)
		start := time.Now()
		pollDrainedIC(t, c)
		if waited := time.Since(start); waited > 2*time.Second {
			t.Errorf("the held key went through after %v, its timeout and not the name's new owner", waited)
		}
		checkLog(t, r, "key 2")
		if c.ProcessKeyEvent(3, 'b', 30, 0) {
			t.Fatal("a key is held after the IME's name lost its owner")
		}
		if c.Found() || !c.Gone() {
			t.Errorf("after the IME's name lost its owner Found() = %v and Gone() = %v, want it gone", c.Found(), c.Gone())
		}

		c.FocusOut()
		c.FocusIn()
		press(t, c, 4, 'a', 0)
		pollDrainedIC(t, c)
		checkLog(t, r, "key 2", "key 4")
		if c.ProcessKeyEvent(5, 'b', 30, 0) {
			t.Fatal("a key is held while no IME answers")
		}
	})
}

func TestTheIMEIsFoundThroughItsAddressFileWhereThePortalDoesNotAnswer(t *testing.T) {
	onSessionBus(t, func(t *testing.T, address string) {
		startStandIn(t, ibusService)
		config := t.TempDir()
		file := filepath.Join(config, "ibus", "bus", "cafe-unix-3")
		if err := os.MkdirAll(filepath.Dir(file), 0o700); err != nil {
			t.Fatal(err)
		}
		content := "# written by a test\nIBUS_ADDRESS=" + address + "\r\nIBUS_DAEMON_PID=1\n"
		if err := os.WriteFile(file, []byte(content), 0o600); err != nil {
			t.Fatal(err)
		}
		r := &recorder{}
		env := environment{sessionBus: address, configDir: config, machineID: "cafe", waylandDisplay: "wayland-9", display: ":3.0"}
		c := newTestInputContext(t, env, 5*time.Second, r)
		c.SetCursorLocation(10, 20, 1, 16, false)
		c.FocusIn()
		press(t, c, 1, 'c', 0)
		pollDrainedIC(t, c)
		c.SetCursorLocation(30, 40, 1, 18, true)
		press(t, c, 2, 'c', 0)
		pollDrainedIC(t, c)
		checkLog(t, r, fmt.Sprintf("commit caps=%d focused=true area=SetCursorLocation(10,20,1,16)", ibusCapFocus),
			fmt.Sprintf("commit caps=%d focused=true area=SetCursorLocationRelative(30,40,1,18)", ibusCapFocus))
	})
}

func TestNoKeyIsHeldWhileNoFieldIsEditedOrNoIMEIsFound(t *testing.T) {
	c := newTestInputContext(t, environment{}, 0, &recorder{})
	if c.timeout != DefaultInputMethodTimeout {
		t.Errorf("timeout = %v, want %v for zero", c.timeout, DefaultInputMethodTimeout)
	}
	if c.ProcessKeyEvent(1, 'a', 30, 0) {
		t.Error("a key is held while no field is edited")
	}
	if c.Found() || c.Gone() {
		t.Errorf("before a field is edited Found() = %v and Gone() = %v, want neither", c.Found(), c.Gone())
	}
	c.FocusIn()
	if c.ProcessKeyEvent(2, 'a', 30, 0) {
		t.Error("a key is held while no IME is found")
	}
	if c.Found() || !c.Gone() {
		t.Errorf("with no IME to find Found() = %v and Gone() = %v, want it gone", c.Found(), c.Gone())
	}
}

func TestTheIMEIsLookedForAtThePortalThenIBUSADDRESSThenTheAddressFiles(t *testing.T) {
	config := t.TempDir()
	dir := filepath.Join(config, "ibus", "bus")
	if err := os.MkdirAll(dir, 0o700); err != nil {
		t.Fatal(err)
	}
	for name, address := range map[string]string{"cafe-unix-wayland-1": "unix:path=/w", "cafe-unix-0": "unix:path=/x"} {
		if err := os.WriteFile(filepath.Join(dir, name), []byte("IBUS_ADDRESS="+address+"\n"), 0o600); err != nil {
			t.Fatal(err)
		}
	}
	env := environment{
		sessionBus: "unix:path=/s", ibusAddress: "unix:path=/i",
		configDir: config, machineID: "cafe", waylandDisplay: "wayland-1", display: ":0",
	}
	want := []candidate{
		{address: "unix:path=/s", service: ibusPortalService, iface: ibusPortalInterface},
		{address: "unix:path=/i", service: ibusService, iface: ibusInterface},
		{address: "unix:path=/w", service: ibusService, iface: ibusInterface},
		{address: "unix:path=/x", service: ibusService, iface: ibusInterface},
	}
	if got := env.candidates(); !slices.Equal(got, want) {
		t.Errorf("candidates = %+v, want %+v", got, want)
	}
}

func TestTheAddressFileIsNamedAsIBusNamesIt(t *testing.T) {
	for _, test := range []struct {
		wayland, display, want string
	}{
		{"wayland-0", ":1", "id-unix-wayland-0 id-unix-1"},
		{"", ":0.0", "id-unix-0"},
		{"", "host:2.1", "id-host-2"},
		{"", "host", "id-host-0"},
		{"", "", ""},
	} {
		env := environment{configDir: "/c", machineID: "id", waylandDisplay: test.wayland, display: test.display}
		var got []string
		for _, name := range env.addressFiles() {
			got = append(got, strings.TrimPrefix(name, filepath.Join("/c", "ibus", "bus")+string(filepath.Separator)))
		}
		if strings.Join(got, " ") != test.want {
			t.Errorf("WAYLAND_DISPLAY %q and DISPLAY %q name %q, want %q", test.wayland, test.display, got, test.want)
		}
	}
}

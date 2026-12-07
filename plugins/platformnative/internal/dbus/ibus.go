package dbus

import (
	"os"
	"path/filepath"
	"slices"
	"strings"
	"time"
)

// IBus's names, objects and interfaces, on its portal and on its own bus.
const (
	ibusPortalService   = "org.freedesktop.portal.IBus"
	ibusPortalInterface = "org.freedesktop.IBus.Portal"
	ibusService         = "org.freedesktop.IBus"
	ibusInterface       = "org.freedesktop.IBus"
	ibusPath            = "/org/freedesktop/IBus"
	ibusInputContext    = "org.freedesktop.IBus.InputContext"
)

// ibusClientName is the client name an input context is created with.
const ibusClientName = "cog"

// ibusCapFocus is IBUS_CAP_FOCUS, the one capability an input context is
// given: IBUS_CAP_PREEDIT_TEXT left off, the IME draws its own preedit.
const ibusCapFocus = 1 << 3

// ReleaseMask is IBUS_RELEASE_MASK, set in a key's state for a release.
const ReleaseMask = 1 << 30

// DefaultInputMethodTimeout is how long a held key waits for the IME's
// answer where NewInputContext is given zero.
const DefaultInputMethodTimeout = 200 * time.Millisecond

// An InputHandler is told, from InputContext.Poll, what the IME made of the
// keys, in the order the keys were held. It may not call the input context
// back.
type InputHandler interface {
	// Key is told a key ProcessKeyEvent held, by its tag, that goes through
	// as not consumed: the IME answered so, did not answer in time, or
	// went. A consumed key is told nothing.
	Key(tag uint64)
	// ForwardKey is told a key the IME hands back, as ProcessKeyEvent takes
	// one, to be reported as if it had not consumed it.
	ForwardKey(keyval, keycode, state uint32)
	// CommitText is told text the IME commits. text aliases the context's
	// buffer, valid until CommitText returns.
	CommitText(text []byte)
}

// An InputContext is an input context of IBus's, or of Fcitx 5's, which
// serves IBus's protocol, over D-Bus. It finds the IME as a field starts
// being edited, through IBus's portal on the session bus, then
// $IBUS_ADDRESS, then the address file named after WAYLAND_DISPLAY and then
// DISPLAY, and keeps the connection and the input context while the IME's
// name keeps its owner. Nothing waits: keys are sent and held until the IME
// answers, the lookup goes on from Poll, and Poll tells the handler what is
// settled.
//
// An InputContext is used from one goroutine, the main thread, with no lock.
// Finding the IME allocates; once found, the key path allocates nothing
// once its buffers have grown.
type InputContext struct {
	timeout     time.Duration
	handler     InputHandler
	environment func() environment // where the IME is looked for

	conn    *Conn
	service string     // the IME's well-known name on conn
	owner   string     // the unique name answering for service, once the context is created
	path    string     // the input context's object, "" until created
	methods icMethods  // the input context's calls, prepared once it is created
	area    cursorArea // the place given to the candidates

	candidates []candidate // the places the IME is still to be looked for, in order, while looking
	deadline   time.Time   // when the current candidate's CreateInputContext is given up on
	createCall uint32      // its serial, zero while not looking
	created    bool        // its reply has come, path and owner set
	refused    bool        // its error has come
	ownerLost  bool        // the IME's name changed owner

	editing bool // a field is edited
	gone    bool // the IME counts as gone until the next field

	queue []imeEvent // what the handler is told, in order, from head on
	head  int
	text  []byte // the commits' text in queue
}

// icMethods are an input context's calls, their headers written once.
type icMethods struct {
	processKeyEvent, setCapabilities, focusIn, focusOut, reset *Method
	setCursorLocation, setCursorLocationRelative               *Method
}

// cursorArea is the place SetCursorLocation gave.
type cursorArea struct {
	x, y, w, h int32
	relative   bool
	set        bool
}

// imeEventKind is what an imeEvent tells.
type imeEventKind uint8

const (
	imeKey imeEventKind = iota
	imeForward
	imeCommit
)

// imeEvent is a held key, a forwarded key or a commit, waiting its turn.
type imeEvent struct {
	kind                   imeEventKind
	tag                    uint64 // a key's, ProcessKeyEvent's
	keyval, keycode, state uint32
	serial                 uint32    // a sent key's call, zero while unsent
	held                   time.Time // when the key was held
	settled                bool      // told once it reaches the head: a key's answer is known, a signal's at once
	consumed               bool
	textStart, textEnd     int // a commit's, in text
}

// candidate is a bus the IME may answer on, and the name and interface it
// creates input contexts through.
type candidate struct {
	address, service, iface string
}

// environment is what the places the IME is looked for are found from.
type environment struct {
	sessionBus, ibusAddress, configDir, machineID, waylandDisplay, display string
}

// NewInputContext answers an input context that tells handler what the IME
// made of the keys, a held key going through as not consumed once timeout
// has passed without an answer, zero meaning DefaultInputMethodTimeout. It
// connects to nothing until FocusIn.
func NewInputContext(timeout time.Duration, handler InputHandler) *InputContext {
	if timeout == 0 {
		timeout = DefaultInputMethodTimeout
	}
	return &InputContext{timeout: timeout, handler: handler, environment: systemEnvironment}
}

// FocusIn tells the IME a field starts being edited, looking for it where no
// IME is kept.
func (c *InputContext) FocusIn() {
	c.editing, c.gone = true, false
	switch {
	case c.path != "":
		c.focus()
	case c.createCall == 0:
		c.candidates = c.environment().candidates()
		c.tryNext()
	}
}

// FocusOut tells the IME the field stops being edited. Keys held and not
// yet sent go through as not consumed; keys sent are still held until
// answered.
func (c *InputContext) FocusOut() {
	c.editing = false
	if c.path != "" {
		c.call(c.methods.focusOut)
		c.call(c.methods.reset)
	}
	c.releaseUnsent()
}

// SetCursorLocation places the IME's candidates at the rectangle x, y, w, h:
// in root coordinates, or relative to the window where relative is set. The
// place is kept and given again to an IME found later.
func (c *InputContext) SetCursorLocation(x, y, w, h int32, relative bool) {
	c.area = cursorArea{x: x, y: y, w: w, h: h, relative: relative, set: true}
	if c.path != "" {
		c.sendArea()
	}
}

// ProcessKeyEvent hands the IME a key, its keyval the keysym, its keycode
// the evdev code (the X keycode less 8), and its state the modifiers with
// ReleaseMask for a release, answering whether the key is held. A held key
// is told to the handler, by tag, from Poll, unless the IME consumes it. A
// key not held, while no field is edited or the IME is gone and nothing is
// held, is the caller's to report at once.
func (c *InputContext) ProcessKeyEvent(tag uint64, keyval, keycode, state uint32) bool {
	active := c.active()
	if !active && c.head == len(c.queue) {
		return false
	}
	e := imeEvent{kind: imeKey, tag: tag, keyval: keyval, keycode: keycode, state: state, held: time.Now(), settled: !active}
	c.queue = append(c.queue, e)
	if active && c.path != "" {
		c.sendKey(len(c.queue) - 1)
	}
	return true
}

// Poll reads what the IME sent, goes on looking for it, lets held keys go
// through once their time is up, and tells the handler what is settled, in
// order, without waiting.
func (c *InputContext) Poll() {
	if c.conn != nil {
		if err := c.conn.Poll(); err != nil {
			c.lost()
		}
	}
	now := time.Now()
	switch {
	case c.created:
		c.ready()
	case c.refused, c.createCall != 0 && now.After(c.deadline):
		c.tryNext()
	case c.ownerLost:
		c.lost()
	}
	c.deliver(now)
}

// Found answers whether an IME answered and its input context is kept.
func (c *InputContext) Found() bool { return c.path != "" }

// Gone answers whether no IME answers for the field edited: none was found
// as it started being edited, the IME went, or a key's answer did not come
// in time. It holds until the next FocusIn, and is the caller's cue to take
// text from elsewhere, as from the compositor's own text input.
func (c *InputContext) Gone() bool { return c.gone }

// Close closes the connection to the IME. Nothing held is told.
func (c *InputContext) Close() {
	c.drop()
	c.queue, c.head, c.text = c.queue[:0], 0, c.text[:0]
	c.editing, c.gone = false, false
}

// active answers whether keys go to the IME: a field is edited and the IME
// is kept or looked for.
func (c *InputContext) active() bool {
	return c.editing && !c.gone && (c.path != "" || c.createCall != 0)
}

// tryNext connects to the next candidate and asks it for an input context,
// or, with none left, lets what is held go through and counts the IME as
// gone until the next field.
func (c *InputContext) tryNext() {
	c.drop()
	for len(c.candidates) > 0 {
		cand := c.candidates[0]
		c.candidates = c.candidates[1:]
		conn, err := Dial(cand.address)
		if err != nil {
			continue
		}
		create := NewMethod(cand.service, ibusPath, cand.iface, "CreateInputContext", "s", c.contextCreated)
		conn.Begin(create).String(ibusClientName)
		serial, err := conn.Send(0)
		if err != nil {
			_ = conn.Close()
			continue
		}
		c.conn, c.service, c.createCall, c.deadline = conn, cand.service, serial, time.Now().Add(c.timeout)
		return
	}
	c.goneForField()
}

// ready sets the input context up once it is created: its signals and its
// name's owner watched, its capabilities, the focus and the place where a
// field is edited, and the keys held meanwhile sent. A send that fails has
// stopped the connection, which the next Poll finds.
func (c *InputContext) ready() {
	c.created, c.createCall, c.candidates = false, 0, nil
	c.methods = newICMethods(c.service, c.path, c.keyAnswered)
	_, _ = c.conn.Subscribe(Match{Path: c.path, Interface: ibusInputContext}, 0, c.signalled)
	_, _ = c.conn.Subscribe(Match{Sender: busName, Interface: busInterface, Member: "NameOwnerChanged", Arg0: c.service}, 0, c.ownerChanged)
	c.conn.Begin(c.methods.setCapabilities).Uint32(ibusCapFocus)
	_, _ = c.conn.Send(0)
	if !c.active() {
		return
	}
	c.focus()
	for i := c.head; i < len(c.queue); i++ {
		if e := &c.queue[i]; !e.settled && e.serial == 0 {
			c.sendKey(i)
		}
	}
}

// newICMethods prepares the calls of the input context at path of service.
func newICMethods(service, path string, keyAnswered Handler) icMethods {
	method := func(member, signature string, handler Handler) *Method {
		return NewMethod(service, path, ibusInputContext, member, signature, handler)
	}
	return icMethods{
		processKeyEvent:           method("ProcessKeyEvent", "uuu", keyAnswered),
		setCapabilities:           method("SetCapabilities", "u", nil),
		focusIn:                   method("FocusIn", "", nil),
		focusOut:                  method("FocusOut", "", nil),
		reset:                     method("Reset", "", nil),
		setCursorLocation:         method("SetCursorLocation", "iiii", nil),
		setCursorLocationRelative: method("SetCursorLocationRelative", "iiii", nil),
	}
}

// focus sends FocusIn, and the candidates' place where one is set.
func (c *InputContext) focus() {
	c.call(c.methods.focusIn)
	if c.area.set {
		c.sendArea()
	}
}

// sendArea sends the candidates' place.
func (c *InputContext) sendArea() {
	m := c.methods.setCursorLocation
	if c.area.relative {
		m = c.methods.setCursorLocationRelative
	}
	e := c.conn.Begin(m)
	e.Int32(c.area.x)
	e.Int32(c.area.y)
	e.Int32(c.area.w)
	e.Int32(c.area.h)
	_, _ = c.conn.Send(0)
}

// call sends m, a call with no body.
func (c *InputContext) call(m *Method) {
	c.conn.Begin(m)
	_, _ = c.conn.Send(0)
}

// sendKey sends the held key at queue[i] as ProcessKeyEvent, its answer
// found by its call's serial. A key whose send fails stays held until the
// next Poll finds the connection stopped and lets it go through.
func (c *InputContext) sendKey(i int) {
	e := &c.queue[i]
	keyEvent(c.conn.Begin(c.methods.processKeyEvent), e.keyval, e.keycode, e.state)
	e.serial, _ = c.conn.Send(0)
}

// keyEvent writes a key as ProcessKeyEvent and ForwardKeyEvent carry it.
func keyEvent(e *Encoder, keyval, keycode, state uint32) {
	e.Uint32(keyval)
	e.Uint32(keycode)
	e.Uint32(state)
}

// keyAnswered is told ProcessKeyEvent's answer. Keys sent on an earlier
// connection were all settled before this one sent any, and a signal's
// serial is zero, which no reply answers.
func (c *InputContext) keyAnswered(_ uint64, m *Message) {
	i := c.head
	for i < len(c.queue) && c.queue[i].serial != m.replySerial {
		i++
	}
	if i == len(c.queue) || c.queue[i].settled {
		return
	}
	e := &c.queue[i]
	body := m.Body()
	consumed := m.Type() == TypeMethodReturn && body.Bool()
	e.settled, e.consumed = true, consumed && body.Err() == nil
}

// contextCreated is told CreateInputContext's answer.
func (c *InputContext) contextCreated(_ uint64, m *Message) {
	body := m.Body()
	path := body.ObjectPath()
	if m.Type() != TypeMethodReturn || body.Err() != nil {
		c.refused = true
		return
	}
	c.path, c.owner, c.created = string(path), string(m.Sender()), true
}

// signalled is told the input context's signals: CommitText and
// ForwardKeyEvent are queued while a field is edited and the IME is not
// gone, each before the first key still held, since the IME sends what a
// key makes before it answers the key.
func (c *InputContext) signalled(_ uint64, m *Message) {
	if !c.editing || c.gone {
		return
	}
	switch string(m.member) {
	case "CommitText":
		text := ibusText(m)
		if text == nil {
			return
		}
		start := len(c.text)
		c.text = append(c.text, text...)
		c.queueSignal(imeEvent{kind: imeCommit, settled: true, textStart: start, textEnd: len(c.text)})
	case "ForwardKeyEvent":
		body := m.Body()
		keyval, keycode, state := body.Uint32(), body.Uint32(), body.Uint32()
		if body.Err() != nil {
			return
		}
		c.queueSignal(imeEvent{kind: imeForward, keyval: keyval, keycode: keycode, state: state, settled: true})
	}
}

// queueSignal queues what a signal tells before the first key still held.
func (c *InputContext) queueSignal(e imeEvent) {
	i := c.head
	for i < len(c.queue) && c.queue[i].settled {
		i++
	}
	c.queue = slices.Insert(c.queue, i, e)
}

// ibusText reads the text of CommitText's body, an IBusText in a variant,
// the text its third field, in place, or answers nil.
func ibusText(m *Message) []byte {
	d := m.Body()
	d.Variant()
	d.Struct()
	d.String()
	d.Skip("a{sv}")
	text := d.String()
	if d.Err() != nil {
		return nil
	}
	return text
}

// ownerChanged is told NameOwnerChanged for the IME's name.
func (c *InputContext) ownerChanged(_ uint64, m *Message) {
	body := m.Body()
	body.String()
	body.String()
	newOwner := body.String()
	if body.Err() == nil && string(newOwner) != c.owner {
		c.ownerLost = true
	}
}

// lost drops the IME whose connection stopped or whose name changed owner,
// going on to the next candidate while looking. What is held goes through,
// and the IME counts as gone until the next field.
func (c *InputContext) lost() {
	if c.createCall != 0 && !c.created {
		c.tryNext()
		return
	}
	c.drop()
	c.goneForField()
}

// drop closes the connection and forgets the input context.
func (c *InputContext) drop() {
	if c.conn != nil {
		_ = c.conn.Close()
	}
	c.conn, c.service, c.owner, c.path, c.methods = nil, "", "", "", icMethods{}
	c.createCall, c.created, c.refused, c.ownerLost = 0, false, false, false
}

// goneForField lets every held key go through as not consumed, forgetting
// their calls, and counts the IME as gone until the next field.
func (c *InputContext) goneForField() {
	c.gone = c.editing
	for i := c.head; i < len(c.queue); i++ {
		e := &c.queue[i]
		if e.settled {
			continue
		}
		if c.conn != nil {
			c.conn.Cancel(e.serial)
		}
		e.settled = true
	}
}

// releaseUnsent lets the held keys not yet sent go through as not consumed.
func (c *InputContext) releaseUnsent() {
	for i := c.head; i < len(c.queue); i++ {
		if e := &c.queue[i]; !e.settled && e.serial == 0 {
			e.settled = true
		}
	}
}

// deliver tells the handler each event from the queue's head up to the
// first key still held, letting every held key go through once that key's
// time is up at now, and moves what is left to the queue's start.
func (c *InputContext) deliver(now time.Time) {
	for c.head < len(c.queue) {
		e := &c.queue[c.head]
		if !e.settled && now.Sub(e.held) < c.timeout {
			break
		}
		if !e.settled {
			c.goneForField()
		}
		c.head++
		switch e.kind {
		case imeKey:
			if !e.consumed {
				c.handler.Key(e.tag)
			}
		case imeForward:
			c.handler.ForwardKey(e.keyval, e.keycode, e.state)
		case imeCommit:
			c.handler.CommitText(c.text[e.textStart:e.textEnd])
		}
	}
	c.queue, c.head = c.queue[:copy(c.queue, c.queue[c.head:])], 0
	if !slices.ContainsFunc(c.queue, isCommit) {
		c.text = c.text[:0]
	}
}

// isCommit answers whether e is a commit.
func isCommit(e imeEvent) bool { return e.kind == imeCommit }

// systemEnvironment answers the environment the IME is looked for from.
func systemEnvironment() environment {
	configDir, _ := os.UserConfigDir()
	return environment{
		sessionBus:     SessionBusAddress(),
		ibusAddress:    os.Getenv("IBUS_ADDRESS"),
		configDir:      configDir,
		machineID:      machineID(),
		waylandDisplay: os.Getenv("WAYLAND_DISPLAY"),
		display:        os.Getenv("DISPLAY"),
	}
}

// machineID answers the machine's D-Bus id, as IBus reads it, or
// "machine-id" without one.
func machineID() string {
	for _, name := range [...]string{"/var/lib/dbus/machine-id", "/etc/machine-id"} {
		if id, err := os.ReadFile(name); err == nil {
			return strings.TrimSpace(string(id))
		}
	}
	return "machine-id"
}

// candidates answers the places the IME is looked for, in order: IBus's
// portal on the session bus, $IBUS_ADDRESS, then the address in the file
// named after WAYLAND_DISPLAY and in the one named after DISPLAY.
func (env environment) candidates() []candidate {
	var cands []candidate
	if env.sessionBus != "" {
		cands = append(cands, candidate{address: env.sessionBus, service: ibusPortalService, iface: ibusPortalInterface})
	}
	if env.ibusAddress != "" {
		cands = append(cands, candidate{address: env.ibusAddress, service: ibusService, iface: ibusInterface})
	}
	for _, name := range env.addressFiles() {
		if address := readAddressFile(name); address != "" {
			cands = append(cands, candidate{address: address, service: ibusService, iface: ibusInterface})
		}
	}
	return cands
}

// addressFiles answers the files IBus writes its address to, as it names
// them: one named after WAYLAND_DISPLAY, then one after DISPLAY, its host
// "unix" where it names none.
func (env environment) addressFiles() []string {
	if env.configDir == "" {
		return nil
	}
	dir := filepath.Join(env.configDir, "ibus", "bus")
	var names []string
	if env.waylandDisplay != "" {
		names = append(names, filepath.Join(dir, env.machineID+"-unix-"+env.waylandDisplay))
	}
	if env.display != "" {
		host, number, found := strings.Cut(env.display, ":")
		number, _, _ = strings.Cut(number, ".")
		if !found {
			number = "0"
		}
		if host == "" {
			host = "unix"
		}
		names = append(names, filepath.Join(dir, env.machineID+"-"+host+"-"+number))
	}
	return names
}

// readAddressFile answers the IBUS_ADDRESS an address file holds, or "".
func readAddressFile(name string) string {
	content, err := os.ReadFile(name)
	if err != nil {
		return ""
	}
	for line := range strings.Lines(string(content)) {
		if address, ok := strings.CutPrefix(strings.TrimRight(line, "\r\n"), "IBUS_ADDRESS="); ok {
			return address
		}
	}
	return ""
}

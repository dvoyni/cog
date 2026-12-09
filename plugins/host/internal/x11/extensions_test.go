package x11

import (
	"bytes"
	"encoding/binary"
	"slices"
	"testing"
)

// fakeServer is a transport that answers as an X server would: the setup,
// QueryExtension for the extensions it has, each extension's version,
// InternAtom and GetInputFocus.
type fakeServer struct {
	memoryTransport
	extensions   map[string][3]byte // the major opcode, the first event and the first error
	versions     map[uint8]version  // each extension's version reply, by major opcode
	unsupported  uint8              // a major opcode answering its version with an error
	atoms        map[string]uint32
	pending      []byte
	setupRead    bool
	seq          uint16
	seqsAtReads  []uint16 // the requests read by each read of the client's that found a reply
	majorsLogged []uint8
}

func (s *fakeServer) read(p []byte) (int, error) {
	if len(s.incoming) > 0 {
		s.seqsAtReads = append(s.seqsAtReads, s.seq)
	}
	return s.memoryTransport.read(p)
}

func (s *fakeServer) write(p []byte) (int, error) {
	s.memoryTransport.write(p)
	s.pending = append(s.pending, p...)
	if !s.setupRead {
		if len(s.pending) < 12 {
			return len(p), nil
		}
		le := binary.LittleEndian
		size := 12 + padded(int(le.Uint16(s.pending[6:]))) + padded(int(le.Uint16(s.pending[8:])))
		s.pending = s.pending[size:]
		s.setupRead = true
		s.incoming = append(s.incoming, setupReply()...)
	}
	for len(s.pending) >= 4 {
		size := 4 * int(binary.LittleEndian.Uint16(s.pending[2:]))
		if len(s.pending) < size {
			break
		}
		s.seq++
		s.answer(s.pending[:size])
		s.pending = s.pending[size:]
	}
	return len(p), nil
}

func (s *fakeServer) answer(request []byte) {
	s.majorsLogged = append(s.majorsLogged, request[0])
	body := make([]byte, 24)
	switch major := request[0]; {
	case major == opcodeQueryExtension:
		name := string(request[8 : 8+binary.LittleEndian.Uint16(request[4:])])
		if e, ok := s.extensions[name]; ok {
			body[0] = 1
			copy(body[1:], e[:])
		}
	case major == opcodeInternAtom:
		name := string(request[8 : 8+binary.LittleEndian.Uint16(request[4:])])
		atom, ok := s.atoms[name]
		if !ok {
			s.incoming = append(s.incoming, errorPacket(s.seq, 11)...)
			return
		}
		binary.LittleEndian.PutUint32(body, atom)
	case major == s.unsupported:
		s.incoming = append(s.incoming, errorPacket(s.seq, 1)...)
		return
	case s.versions[major].body != nil:
		v := s.versions[major]
		reply := replyPacket(s.seq, v.detail, nil)
		copy(reply[8:], v.body)
		s.incoming = append(s.incoming, reply...)
		return
	case major != opcodeGetInputFocus:
		return
	}
	reply := replyPacket(s.seq, 0, nil)
	copy(reply[8:], body)
	s.incoming = append(s.incoming, reply...)
}

// version is a version reply: its second byte, and its bytes from the eighth.
type version struct {
	detail byte
	body   []byte
}

func padded(n int) int { return (n + 3) &^ 3 }

// xvfbLike answers a fake server with every extension Xvfb has, at its
// versions, and XWAYLAND missing.
func xvfbLike() *fakeServer {
	le := binary.LittleEndian
	u16s := func(a, b uint16) []byte { return le.AppendUint16(le.AppendUint16(nil, a), b) }
	u32s := func(a, b uint32) []byte { return le.AppendUint32(le.AppendUint32(nil, a), b) }
	return &fakeServer{
		memoryTransport: memoryTransport{waiting: true},
		extensions: map[string][3]byte{
			"Generic Event Extension": {128, 0, 0},
			"XKEYBOARD":               {135, 85, 137},
			"XInputExtension":         {131, 66, 129},
			"RANDR":                   {140, 89, 147},
			"XFIXES":                  {138, 87, 140},
			"RENDER":                  {139, 0, 142},
			"XTEST":                   {132, 0, 0},
			"MIT-SCREEN-SAVER":        {144, 91, 0},
		},
		versions: map[uint8]version{
			128: {0, u16s(1, 0)},
			135: {1, u16s(1, 0)}, // XKB's second byte says it is supported
			131: {0, u16s(2, 4)},
			140: {0, u32s(1, 6)},
			138: {0, u32s(6, 0)},
			139: {0, u32s(0, 11)},
			132: {2, u16s(2, 0)}, // XTEST's second byte is its major version
			144: {0, u16s(1, 1)},
		},
	}
}

func TestStartingSendsEachBatchTogetherAndNegotiatesEachExtension(t *testing.T) {
	server := xvfbLike()
	c, err := start(server, 1, nil)
	if err != nil {
		t.Fatal(err)
	}
	if c.Setup().Screen.Root != 0x600 {
		t.Errorf("the root = %#x, want the screen DISPLAY names, 0x600", c.Setup().Screen.Root)
	}
	if want := []uint16{0, 0, 9, 17}; !slices.Equal(server.seqsAtReads, want) {
		t.Errorf("requests sent at each read = %v, want %v: the setup's header and the rest, then the 9 queries together, then the 8 versions", server.seqsAtReads, want)
	}
	want := Extensions{
		GenericEvent: Extension{Present: true, Opcode: 128, Major: 1},
		XKB:          Extension{Present: true, Opcode: 135, FirstEvent: 85, FirstError: 137, Major: 1},
		XInput:       Extension{Present: true, Opcode: 131, FirstEvent: 66, FirstError: 129, Major: 2, Minor: 4},
		RandR:        Extension{Present: true, Opcode: 140, FirstEvent: 89, FirstError: 147, Major: 1, Minor: 6},
		XFixes:       Extension{Present: true, Opcode: 138, FirstEvent: 87, FirstError: 140, Major: 6},
		Render:       Extension{Present: true, Opcode: 139, FirstError: 142, Minor: 11},
		XTest:        Extension{Present: true, Opcode: 132, Major: 2, Minor: 2},
		ScreenSaver:  Extension{Present: true, Opcode: 144, FirstEvent: 91, Major: 1, Minor: 1},
	}
	if got := *c.Extensions(); got != want {
		t.Errorf("extensions =\n%+v,\nwant\n%+v", got, want)
	}
	if server.waiting {
		t.Error("the socket is left waiting once started")
	}
}

func TestTheVersionsAskedAreTheOnesTheDesignNeeds(t *testing.T) {
	server := xvfbLike()
	if _, err := start(server, 0, nil); err != nil {
		t.Fatal(err)
	}
	asked := map[uint8][]byte{}
	for _, r := range requests(server.written[12:]) {
		if r[0] != opcodeQueryExtension {
			asked[r[0]] = r[1:]
		}
	}
	le := binary.LittleEndian
	for name, want := range map[string][]byte{
		"Generic Event Extension": append([]byte{0, 2, 0}, le.AppendUint16(le.AppendUint16(nil, 1), 0)...),
		"XKEYBOARD":               append([]byte{0, 2, 0}, le.AppendUint16(le.AppendUint16(nil, 1), 0)...),
		"XInputExtension":         append([]byte{47, 2, 0}, le.AppendUint16(le.AppendUint16(nil, 2), 4)...),
		"RANDR":                   append([]byte{0, 3, 0}, le.AppendUint32(le.AppendUint32(nil, 1), 6)...),
		"XFIXES":                  append([]byte{0, 3, 0}, le.AppendUint32(le.AppendUint32(nil, 6), 0)...),
		"RENDER":                  append([]byte{0, 3, 0}, le.AppendUint32(le.AppendUint32(nil, 0), 11)...),
		"XTEST":                   {0, 2, 0, 2, 0, 2, 0},
		"MIT-SCREEN-SAVER":        {0, 2, 0, 1, 1, 0, 0},
	} {
		if got := asked[server.extensions[name][0]]; !bytes.Equal(got, want) {
			t.Errorf("%s's version request after its opcode = %v, want %v", name, got, want)
		}
	}
}

func TestAnExtensionMissingRefusedOrUnsupportedIsAbsent(t *testing.T) {
	server := xvfbLike()
	delete(server.extensions, "RENDER")
	// XKB unsupported, and XInput's version failing.
	server.versions[135] = version{0, server.versions[135].body}
	server.unsupported = 131
	c, err := start(server, 0, nil)
	if err != nil {
		t.Fatal(err)
	}
	e := c.Extensions()
	if e.Render.Present || e.XKB.Present || e.XInput.Present || e.XWayland.Present || !e.RandR.Present {
		t.Errorf("extensions = %+v, want RENDER, XKB, XInput and XWAYLAND absent, RandR present", *e)
	}
}

func TestAtomsAreInternedTogether(t *testing.T) {
	server := xvfbLike()
	server.atoms = map[string]uint32{"WM_PROTOCOLS": 300, "WM_DELETE_WINDOW": 301, "_NET_WM_NAME": 302}
	c, err := start(server, 0, nil)
	if err != nil {
		t.Fatal(err)
	}
	reads := len(server.seqsAtReads)
	atoms := make([]Atom, 3)
	if err := c.InternAtoms([]string{"_NET_WM_NAME", "WM_PROTOCOLS", "WM_DELETE_WINDOW"}, atoms); err != nil {
		t.Fatal(err)
	}
	if want := []Atom{302, 300, 301}; !slices.Equal(atoms, want) {
		t.Errorf("atoms = %v, want %v", atoms, want)
	}
	if got := server.seqsAtReads[reads:]; len(got) != 1 {
		t.Errorf("the atoms' replies took %d reads, want one, after the three sent together", len(got))
	}
	if err := c.InternAtoms([]string{"WM_PROTOCOLS", "NO_SUCH"}, atoms[:2]); err == nil {
		t.Error("InternAtoms of an atom the server refuses answers no error")
	}
}

package x11

import (
	"bytes"
	"encoding/binary"
	"strings"
	"testing"
)

// setupReply answers a server's successful setup with two screens, the
// second's root 0x600 and the first's 0x500, each with a depth of one visual.
func setupReply() []byte {
	le := binary.LittleEndian
	var b []byte
	b = append(b, 1, 0)
	b = le.AppendUint16(b, 11)
	b = le.AppendUint16(b, 0)
	b = le.AppendUint16(b, 0) // the length, set below
	b = le.AppendUint32(b, 12101022)
	b = le.AppendUint32(b, 0x00400000) // resource ID base
	b = le.AppendUint32(b, 0x001fffff) // and mask
	b = le.AppendUint32(b, 256)        // motion buffer
	b = le.AppendUint16(b, 5)          // vendor's length
	b = le.AppendUint16(b, 0xffff)     // maximum request length
	b = append(b, 2, 1, 0, 0, 32, 32, 8, 255)
	b = append(b, 0, 0, 0, 0)
	b = append(b, "Xvfb!\x00\x00\x00"...)
	b = append(b, 24, 32, 32, 0, 0, 0, 0, 0) // a pixmap format
	for i, root := range []uint32{0x500, 0x600} {
		b = le.AppendUint32(b, root)
		b = le.AppendUint32(b, root+1)   // colormap
		b = le.AppendUint32(b, 0xffffff) // white
		b = le.AppendUint32(b, 0)        // black
		b = le.AppendUint32(b, 0)        // input masks
		b = le.AppendUint16(b, uint16(1280+i))
		b = le.AppendUint16(b, uint16(720+i))
		b = le.AppendUint16(b, uint16(339+i))
		b = le.AppendUint16(b, uint16(190+i))
		b = le.AppendUint16(b, 1)
		b = le.AppendUint16(b, 1)
		b = le.AppendUint32(b, root+0x21) // root visual
		b = append(b, 0, 0, 24, 1)
		b = append(b, 24, 0)
		b = le.AppendUint16(b, 1)
		b = append(b, 0, 0, 0, 0)
		b = le.AppendUint32(b, root+0x21)
		b = append(b, 4, 8)
		b = le.AppendUint16(b, 256)
		b = le.AppendUint32(b, 0xff0000)
		b = le.AppendUint32(b, 0x00ff00)
		b = le.AppendUint32(b, 0x0000ff)
		b = append(b, 0, 0, 0, 0)
	}
	le.PutUint16(b[6:], uint16((len(b)-8)/4))
	return b
}

func TestTheSetupRequestIsLittleEndianWithTheCookie(t *testing.T) {
	cookie := bytes.Repeat([]byte{0xab}, 16)
	got := setupRequest(cookie)
	want := []byte{'l', 0, 11, 0, 0, 0, 18, 0, 16, 0, 0, 0}
	want = append(want, "MIT-MAGIC-COOKIE-1\x00\x00"...)
	want = append(want, cookie...)
	if !bytes.Equal(got, want) {
		t.Errorf("setupRequest = %q, want %q", got, want)
	}
	if got, want := setupRequest(nil), []byte{'l', 0, 11, 0, 0, 0, 0, 0, 0, 0, 0, 0}; !bytes.Equal(got, want) {
		t.Errorf("setupRequest with no cookie = %v, want %v", got, want)
	}
}

func TestTheSetupIsReadForTheScreenDISPLAYNames(t *testing.T) {
	var setup Setup
	if err := setup.parse(setupReply(), 1); err != nil {
		t.Fatal(err)
	}
	want := Setup{
		Release:          12101022,
		ResourceIDBase:   0x00400000,
		ResourceIDMask:   0x001fffff,
		MaxRequestLength: 0xffff,
		MinKeycode:       8,
		MaxKeycode:       255,
		Screen: Screen{
			Number: 1, Root: 0x600, DefaultColormap: 0x601, WhitePixel: 0xffffff,
			Width: 1281, Height: 721, WidthMillimeters: 340, HeightMillimeters: 191,
			RootVisual: 0x621, RootDepth: 24,
		},
	}
	if setup != want {
		t.Errorf("setup = %+v,\nwant %+v", setup, want)
	}
	if err := setup.parse(setupReply(), 2); err == nil || !strings.Contains(err.Error(), "screen 2") {
		t.Errorf("parse for screen 2 of 2 = %v, want an error naming it", err)
	}
}

func TestASetupRefusedOrCutShortNamesWhy(t *testing.T) {
	failed := []byte{0, 12, 11, 0, 0, 0, 4, 0}
	failed = append(failed, "No protocol!\x00\x00\x00\x00"...)
	authenticate := []byte{2, 0, 0, 0, 0, 0, 2, 0}
	authenticate = append(authenticate, "Nope\x00\x00\x00\x00"...)
	for name, tc := range map[string]struct {
		reply []byte
		want  string
	}{
		"failed":       {failed, "refused the connection: No protocol!"},
		"authenticate": {authenticate, "asks for more authentication: Nope"},
		"cut short":    {setupReply()[:60], "setup cut short"},
	} {
		var setup Setup
		if err := setup.parse(tc.reply, 0); err == nil || !strings.Contains(err.Error(), tc.want) {
			t.Errorf("%s: parse = %v, want an error saying %q", name, err, tc.want)
		}
	}
}

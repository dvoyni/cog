package x11

import (
	"bytes"
	"encoding/binary"
	"path/filepath"
	"testing"
)

// authEntry answers an authority file's entry.
func authEntry(family uint16, address, number, name string, data []byte) []byte {
	var b []byte
	b = binary.BigEndian.AppendUint16(b, family)
	for _, field := range [][]byte{[]byte(address), []byte(number), []byte(name), data} {
		b = binary.BigEndian.AppendUint16(b, uint16(len(field)))
		b = append(b, field...)
	}
	return b
}

func TestTheCookieIsTheFirstEntryForTheHostAndDisplay(t *testing.T) {
	cookie := bytes.Repeat([]byte{0xc0}, 16)
	other := bytes.Repeat([]byte{0x07}, 16)
	for _, tc := range []struct {
		name string
		file []byte
		want []byte
	}{
		{"local, this host and display", authEntry(familyLocal, "box", "1", cookieName, cookie), cookie},
		{"local, any display", authEntry(familyLocal, "box", "", cookieName, cookie), cookie},
		{"wild, this display", authEntry(familyWild, "", "1", cookieName, cookie), cookie},
		{"another host", authEntry(familyLocal, "other", "1", cookieName, cookie), nil},
		{"another display", authEntry(familyLocal, "box", "2", cookieName, cookie), nil},
		{"another protocol", authEntry(familyLocal, "box", "1", "XDM-AUTHORIZATION-1", cookie), nil},
		{"internet", authEntry(0, "\x7f\x00\x00\x01", "1", cookieName, cookie), nil},
		{"the first that matches", append(append(
			authEntry(familyLocal, "box", "2", cookieName, other),
			authEntry(familyLocal, "box", "1", cookieName, cookie)...),
			authEntry(familyWild, "", "1", cookieName, other)...), cookie},
		{"cut short", authEntry(familyLocal, "box", "1", cookieName, cookie)[:20], nil},
		{"none", nil, nil},
	} {
		if got := findCookie(tc.file, "box", "1"); !bytes.Equal(got, tc.want) {
			t.Errorf("%s: cookie = %x, want %x", tc.name, got, tc.want)
		}
	}
}

func TestTheAuthorityFileIsXAUTHORITYElseInHome(t *testing.T) {
	t.Setenv("XAUTHORITY", "/run/user/1000/auth")
	t.Setenv("HOME", "/home/player")
	if got := authorityPath(); got != "/run/user/1000/auth" {
		t.Errorf("authorityPath = %q, want XAUTHORITY's", got)
	}
	t.Setenv("XAUTHORITY", "")
	if got, want := authorityPath(), filepath.Join("/home/player", ".Xauthority"); got != want {
		t.Errorf("authorityPath = %q, want %q", got, want)
	}
	t.Setenv("HOME", "")
	if got := authorityPath(); got != "" {
		t.Errorf("authorityPath with neither = %q, want none", got)
	}
}

package dbus

import (
	"slices"
	"testing"
)

func TestTheUnixSocketsOfAnAddressAreFoundInOrder(t *testing.T) {
	for _, c := range []struct {
		address  string
		abstract bool
		want     []string
	}{
		{"unix:path=/run/user/1000/bus", true, []string{"/run/user/1000/bus"}},
		{"unix:abstract=/tmp/dbus-x,guid=0f", true, []string{"@/tmp/dbus-x"}},
		{"unix:abstract=/tmp/dbus-x,guid=0f;unix:path=/tmp/b", false, []string{"/tmp/b"}},
		{"tcp:host=localhost,port=1;unix:guid=1,path=/tmp/a%2cb", true, []string{"/tmp/a,b"}},
		{"launchd:env=X;unix:path=/a;unix:path=/b", true, []string{"/a", "/b"}},
	} {
		got, err := socketNames(c.address, c.abstract)
		if err != nil || !slices.Equal(got, c.want) {
			t.Errorf("socketNames(%q, %v) = %q, %v, want %q", c.address, c.abstract, got, err, c.want)
		}
	}
}

func TestAnAddressWithNoReachableSocketIsRefused(t *testing.T) {
	for _, address := range []string{"", "tcp:host=h,port=1", "unix:abstract=/x", "unix:tmpdir=/tmp", "unix:path=/a%zz"} {
		if got, err := socketNames(address, false); err == nil {
			t.Errorf("socketNames(%q) = %q, want an error", address, got)
		}
	}
}

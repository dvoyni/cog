package x11

import (
	"slices"
	"strings"
	"testing"
)

func TestDisplayNamesALocalDisplayAndItsScreen(t *testing.T) {
	for _, tc := range []struct {
		display string
		want    display
	}{
		{":0", display{number: "0"}},
		{":12.1", display{number: "12", screen: 1}},
		{"unix:3", display{number: "3"}},
	} {
		got, err := parseDisplay(tc.display)
		if err != nil || got != tc.want {
			t.Errorf("parseDisplay(%q) = %+v, %v; want %+v", tc.display, got, err, tc.want)
		}
	}
}

func TestADisplayThatIsNoneOrRemoteIsRefusedNamingIt(t *testing.T) {
	for display, want := range map[string]string{
		"":            "DISPLAY is not set",
		"host:0":      "TCP",
		"localhost:0": "TCP",
		":":           `":"`,
		":x":          `":x"`,
		":0.y":        `":0.y"`,
	} {
		if _, err := parseDisplay(display); err == nil || !strings.Contains(err.Error(), want) {
			t.Errorf("parseDisplay(%q) = %v, want an error naming %s", display, err, want)
		}
	}
}

func TestTheAbstractSocketIsTriedBeforeThePath(t *testing.T) {
	d := display{number: "7"}
	if got, want := d.socketNames(true), []string{"@/tmp/.X11-unix/X7", "/tmp/.X11-unix/X7"}; !slices.Equal(got, want) {
		t.Errorf("socketNames with abstract sockets = %q, want %q", got, want)
	}
	if got, want := d.socketNames(false), []string{"/tmp/.X11-unix/X7"}; !slices.Equal(got, want) {
		t.Errorf("socketNames without = %q, want %q", got, want)
	}
}

//go:build (windows || linux || darwin) && (amd64 || arm64) && !android

package host

import (
	"errors"
	"slices"
	"testing"
)

func TestEachSystemOpensAURLWithItsOwnCommand(t *testing.T) {
	const url = "https://example.com/a?b=c&d=e"
	for system, want := range map[string][]string{
		"windows": {"rundll32", "url.dll,FileProtocolHandler", url},
		"darwin":  {"open", url},
		"linux":   {"xdg-open", url},
	} {
		command, err := newOpenURLCommand(system, url)
		if err != nil {
			t.Errorf("%s: answered %v", system, err)
			continue
		}
		if !slices.Equal(command.Args, want) {
			t.Errorf("%s: runs %q, want %q", system, command.Args, want)
		}
	}
}

func TestASystemWithNoCommandAnswersUnsupported(t *testing.T) {
	for _, system := range []string{"android", "ios", "js", "freebsd"} {
		if _, err := newOpenURLCommand(system, "https://example.com"); !errors.Is(err, errors.ErrUnsupported) {
			t.Errorf("%s: answered %v, want errors.ErrUnsupported", system, err)
		}
	}
}

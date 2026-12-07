package platform_test

import (
	"errors"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/headless"
)

// recordingURLSocket is a URLSocket that records the URLs it is asked to
// open and answers err for each.
type recordingURLSocket struct {
	opened []string
	err    error
}

func (s *recordingURLSocket) Open(url string) error {
	s.opened = append(s.opened, url)
	return s.err
}

// spawnOverHeadlessWindows spawns platform and the harness beside a game's
// plugin binding headless windows and, unless it is nil, socket. The
// supervisor quits when the test ends.
func spawnOverHeadlessWindows(t *testing.T, socket platform.URLSocket) *harness {
	t.Helper()
	h := &harness{t: t}
	h.supervisor = kernel.NewSupervisor(h)
	t.Cleanup(h.supervisor.Quit)
	game := &secondInstaller{func(c *kernel.Configurator) {
		c.BindSocket(kernel.Fill[platform.WindowsSocket](headless.NewWindows(headless.WindowsOptions{})))
		if socket != nil {
			c.BindSocket(kernel.Fill(socket))
		}
	}}
	id, err := h.supervisor.Spawn(nil, 2, game, platform.NewPlugin(), h)
	if err != nil {
		t.Fatal(err)
	}
	h.kernel = h.supervisor.GetKernel(id)
	return h
}

// openURL opens url through h's URLOpener, and answers what Open answered.
func openURL(h *harness, url string) error {
	var err error
	h.openingURL(func(opener platform.URLOpener) { err = opener.Open(url) })
	return err
}

func TestAURLOpensThroughTheBoundSocket(t *testing.T) {
	socket := &recordingURLSocket{}
	if err := openURL(spawnOverHeadlessWindows(t, socket), "https://example.com"); err != nil {
		t.Errorf("Open answered %v", err)
	}
	if len(socket.opened) != 1 || socket.opened[0] != "https://example.com" {
		t.Errorf("the socket opened %q, want the URL once", socket.opened)
	}
}

func TestTheSocketsErrorIsAnswered(t *testing.T) {
	refused := errors.New("no browser")
	if err := openURL(spawnOverHeadlessWindows(t, &recordingURLSocket{err: refused}), "https://example.com"); err != refused {
		t.Errorf("Open answered %v, want the socket's error", err)
	}
}

func TestWithNoSocketBoundAURLAnswersErrNoURLOpener(t *testing.T) {
	if err := openURL(spawnOverHeadlessWindows(t, nil), "https://example.com"); err != platform.ErrNoURLOpener {
		t.Errorf("Open answered %v, want ErrNoURLOpener", err)
	}
}

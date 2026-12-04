package canvas_test

import (
	"io/fs"
	"slices"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/render/rendertest"
)

// gatedFS is files whose heldOpen-th open of name, counted from one, opens
// the file and then waits until the gate opens, so a decode of the file is
// held while frames are drawn.
type gatedFS struct {
	files    fs.FS
	name     string
	heldOpen int32
	// openCount counts name's opens; held is closed once the held open
	// waits, and gate once the gate opens.
	openCount atomic.Int32
	held      chan struct{}
	gate      chan struct{}
	openOnce  sync.Once
}

// newGatedFS answers files with the heldOpen-th open of name held at a
// gate, closed until open is called.
func newGatedFS(files fs.FS, name string, heldOpen int32) *gatedFS {
	return &gatedFS{files: files, name: name, heldOpen: heldOpen, held: make(chan struct{}), gate: make(chan struct{})}
}

func (f *gatedFS) Open(name string) (fs.File, error) {
	file, err := f.files.Open(name)
	if name == f.name && f.openCount.Add(1) == f.heldOpen {
		close(f.held)
		<-f.gate
	}
	return file, err
}

func (f *gatedFS) Stat(name string) (fs.FileInfo, error) {
	return fs.Stat(f.files, name)
}

// open opens the gate; it may be called again.
func (f *gatedFS) open() {
	f.openOnce.Do(func() { close(f.gate) })
}

// awaitHeld waits for the held open to reach the gate, failing t once
// rendertest.Timeout passes.
func (f *gatedFS) awaitHeld(t *testing.T) {
	t.Helper()
	select {
	case <-f.held:
	case <-time.After(rendertest.Timeout):
		t.Fatalf("no open of %s reached the gate in %v", f.name, rendertest.Timeout)
	}
}

// rendezvousFS is files whose first open of each of names waits, up to
// rendertest.Timeout, for the first opens of all of them to begin,
// allMet set when they had.
type rendezvousFS struct {
	files      fs.FS
	names      []string
	mutex      sync.Mutex
	openCounts map[string]int
	waiting    atomic.Int32
	allMet     atomic.Bool
}

func (f *rendezvousFS) Open(name string) (fs.File, error) {
	f.mutex.Lock()
	if f.openCounts == nil {
		f.openCounts = map[string]int{}
	}
	f.openCounts[name]++
	first := f.openCounts[name] == 1 && slices.Contains(f.names, name)
	f.mutex.Unlock()
	if first {
		count := int32(len(f.names))
		f.waiting.Add(1)
		for deadline := time.Now().Add(rendertest.Timeout); f.waiting.Load() < count && time.Now().Before(deadline); time.Sleep(time.Millisecond) {
		}
		if f.waiting.Load() >= count {
			f.allMet.Store(true)
		}
	}
	return f.files.Open(name)
}

func (f *rendezvousFS) Stat(name string) (fs.FileInfo, error) {
	return fs.Stat(f.files, name)
}

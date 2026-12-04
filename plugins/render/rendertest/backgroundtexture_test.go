package rendertest_test

import (
	"bytes"
	"fmt"
	"io/fs"
	"slices"
	"sync"
	"sync/atomic"
	"testing"
	"testing/fstest"
	"time"

	"github.com/dvoyni/cog/plugins/gfx/recording"
	"github.com/dvoyni/cog/plugins/platform/filesystems"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/render/rendertest"
)

func TestATextureAcquiredInBackgroundIsDecodedOffTheFrameAndWrittenOnceItsDecodeIsDone(t *testing.T) {
	// albedo.png is acquired in the background twice in the first frame,
	// and its body's decode held at the gate while frames are drawn: it is
	// not written, and TextureDecoded answers false. Once the gate opens,
	// TextureDecoded answers true, and the next frame writes its texels,
	// decoded once.
	h := rendertest.NewHarness(t)
	albedo, albedoTexels := makePNG(t, 5, 3, 255)
	files := newGatedFS(fstest.MapFS{"albedo.png": {Data: albedo}}, "albedo.png", 2)
	defer files.open()
	sRGB := render.TextureOptions{ColorSpace: render.ColorSpaceSRGB}
	var acquired, second render.Texture
	decodedAtAcquire := true
	decoded := &atomic.Bool{}
	h.Spawn(nil, &loaderPlugin{
		files: files,
		duringFrame: func(frameIndex int, inventory render.Inventory, _ render.Frame) {
			if frameIndex == 0 {
				acquired = inventory.AcquireTextureInBackground("albedo.png", sRGB)
				second = inventory.AcquireTextureInBackground("albedo.png", sRGB)
				decodedAtAcquire = inventory.TextureDecoded(acquired)
			}
			decoded.Store(inventory.TextureDecoded(acquired))
		},
	})

	h.Step()
	files.awaitHeld(h)
	h.Step()
	h.Step()
	if decodedAtAcquire || decoded.Load() {
		t.Fatalf("TextureDecoded answered %v at the acquire and %v two frames after, the decode held, want false at both", decodedAtAcquire, decoded.Load())
	}
	if writes := readTextureCalls(h.Calls()).find(recording.CallKindWriteTexture, acquired); len(writes) != 0 {
		t.Fatalf("the texture was written %d times while its decode was held, want none", len(writes))
	}
	files.open()
	stepUntil(t, h, decoded)
	h.Step()

	if second != acquired {
		t.Errorf("the second acquire answered %v, want the first's %v", second, acquired)
	}
	writes := readTextureCalls(h.Calls()).find(recording.CallKindWriteTexture, acquired)
	if len(writes) != 1 {
		t.Fatalf("the texture was written %d times once decoded, want once", len(writes))
	}
	if write := writes[0].arguments.(recording.WriteTextureArguments); !bytes.Equal(write.Data, albedoTexels) {
		t.Errorf("the texture was written %v, want its file's texels %v", write.Data, albedoTexels)
	}
	if opens := files.countOpens(); opens != 2 {
		t.Errorf("albedo.png was opened %d times, want twice: its header at the acquire and its body in the background", opens)
	}
}

func TestAnAcquireOfATextureDecodingInTheBackgroundHasItsBodyWrittenInThatFrame(t *testing.T) {
	// albedo.png is acquired in the background, its decode held at the
	// gate, and acquired at the second frame: that frame decodes its body
	// and writes it before its submit, and TextureDecoded answers true from
	// that acquire. The decode held, once the gate opens, writes nothing.
	h := rendertest.NewHarness(t)
	albedo, albedoTexels := makePNG(t, 4, 2, 255)
	files := newGatedFS(fstest.MapFS{"albedo.png": {Data: albedo}}, "albedo.png", 2)
	defer files.open()
	var background, acquired render.Texture
	decodedAtAcquire := false
	h.Spawn(nil, &loaderPlugin{
		files: files,
		duringFrame: func(frameIndex int, inventory render.Inventory, _ render.Frame) {
			switch frameIndex {
			case 0:
				background = inventory.AcquireTextureInBackground("albedo.png", render.TextureOptions{})
			case 1:
				acquired = inventory.AcquireTexture("albedo.png", render.TextureOptions{})
				decodedAtAcquire = inventory.TextureDecoded(acquired)
			}
		},
	})

	h.Step()
	files.awaitHeld(h)
	h.Step()
	files.open()
	files.awaitReleased(h)
	h.Step()
	h.Step()

	if acquired != background {
		t.Fatalf("the acquire answered %v, want the texture acquired in the background, %v", acquired, background)
	}
	if !decodedAtAcquire {
		t.Error("TextureDecoded answered false after the acquire, want true, its body decoded in the frame")
	}
	calls := h.Calls()
	writes := readTextureCalls(calls).find(recording.CallKindWriteTexture, acquired)
	if len(writes) != 1 {
		t.Fatalf("the texture was written %d times, want once, in the frame of the acquire", len(writes))
	}
	if submits := findCallIndices(calls, recording.CallKindSubmit); len(submits) < 2 || writes[0].index > submits[1] || writes[0].index < submits[0] {
		t.Errorf("the texture was written at call %d, want between the submits of the first frame and of the acquire's, at %v", writes[0].index, submits)
	}
	if write := writes[0].arguments.(recording.WriteTextureArguments); !bytes.Equal(write.Data, albedoTexels) {
		t.Errorf("the texture was written %v, want its file's texels %v", write.Data, albedoTexels)
	}
}

func TestTexturesAcquiredInBackgroundDecodeInParallelOnTheKernelsWorkers(t *testing.T) {
	// Two textures are acquired in the background, and each body's decode
	// waits at the gate until both have begun, which only decodes running
	// at once on the harness's two workers do.
	h := rendertest.NewHarness(t)
	first, _ := makePNG(t, 2, 2, 255)
	second, _ := makePNG(t, 3, 3, 255)
	files := &rendezvousFS{FS: fstest.MapFS{"first.png": {Data: first}, "second.png": {Data: second}}}
	var textures [2]render.Texture
	decoded := &atomic.Bool{}
	h.Spawn(nil, &loaderPlugin{
		files: files,
		duringFrame: func(frameIndex int, inventory render.Inventory, _ render.Frame) {
			if frameIndex == 0 {
				textures[0] = inventory.AcquireTextureInBackground("first.png", render.TextureOptions{})
				textures[1] = inventory.AcquireTextureInBackground("second.png", render.TextureOptions{})
			}
			decoded.Store(inventory.TextureDecoded(textures[0]) && inventory.TextureDecoded(textures[1]))
		},
	})

	stepUntil(t, h, decoded)

	if !files.bothMet.Load() {
		t.Errorf("the two textures' decodes did not run at once within %v", rendertest.Timeout)
	}
}

func TestABodyFailingInItsBackgroundDecodeIsReportedAndWrittenMagenta(t *testing.T) {
	h := rendertest.NewHarness(t)
	h.ExpectReport(render.ReportKindLoadFailed)
	encoded, _ := makePNG(t, 4, 2, 255)
	files := filesystems.NewMemoryFS()
	putFile(t, files, "broken.png", encoded[:len(encoded)-20])
	var broken render.Texture
	decoded := &atomic.Bool{}
	h.Spawn(nil, &loaderPlugin{
		files: files,
		duringFrame: func(frameIndex int, inventory render.Inventory, _ render.Frame) {
			if frameIndex == 0 {
				broken = inventory.AcquireTextureInBackground("broken.png", render.TextureOptions{})
			}
			decoded.Store(inventory.TextureDecoded(broken))
		},
	})

	stepUntil(t, h, decoded)
	h.Step()

	if kinds := makeReportKinds(h); !slices.Equal(kinds, []render.ReportKind{render.ReportKindLoadFailed}) {
		t.Errorf("render reported kinds %v, want the broken body once", kinds)
	}
	writes := readTextureCalls(h.Calls()).find(recording.CallKindWriteTexture, broken)
	if len(writes) != 1 {
		t.Fatalf("the texture was written %d times, want once", len(writes))
	}
	if write := writes[0].arguments.(recording.WriteTextureArguments); !bytes.Equal(write.Data, slices.Repeat([]byte{255, 0, 255, 255}, 4*2)) {
		t.Errorf("the texture was written %v, want 4×2 texels of magenta", write.Data)
	}
}

func TestAReloadOfATextureDecodingInTheBackgroundWritesItsNewFile(t *testing.T) {
	// albedo.png is acquired in the background, its decode held at the
	// gate, then put again with other texels and reloaded: the frame after
	// writes the new texels, and the decode held, once the gate opens,
	// writes nothing over them.
	h := rendertest.NewHarness(t)
	before, _ := makePNG(t, 4, 2, 255)
	after, afterTexels := makePNG(t, 4, 2, 128)
	memory := filesystems.NewMemoryFS()
	putFile(t, memory, "albedo.png", before)
	files := newGatedFS(memory, "albedo.png", 2)
	defer files.open()
	var acquired render.Texture
	h.Spawn(nil, &loaderPlugin{
		files: files,
		duringFrame: func(frameIndex int, inventory render.Inventory, _ render.Frame) {
			switch frameIndex {
			case 0:
				acquired = inventory.AcquireTextureInBackground("albedo.png", render.TextureOptions{})
			case 1:
				putFile(t, memory, "albedo.png", after)
				inventory.ReloadChanged()
			}
		},
	})

	h.Step()
	files.awaitHeld(h)
	h.Step()
	files.open()
	files.awaitReleased(h)
	h.Step()
	h.Step()

	writes := readTextureCalls(h.Calls()).find(recording.CallKindWriteTexture, acquired)
	if len(writes) == 0 {
		t.Fatal("the texture was never written")
	}
	for index, write := range writes {
		if data := write.arguments.(recording.WriteTextureArguments).Data; !bytes.Equal(data, afterTexels) {
			t.Errorf("write %d of %d wrote %v, want the new file's texels %v", index+1, len(writes), data, afterTexels)
		}
	}
}

// stepUntil steps h until done, which a frame's job sets, is set, failing t
// once rendertest.Timeout passes.
func stepUntil(t *testing.T, h *rendertest.Harness, done *atomic.Bool) {
	t.Helper()
	deadline := time.Now().Add(rendertest.Timeout)
	for h.Step(); !done.Load(); h.Step() {
		if time.Now().After(deadline) {
			t.Fatalf("what was awaited was not done in %v", rendertest.Timeout)
		}
	}
}

// gatedFS is files whose heldOpen-th open of name, counted from one, opens
// the file as it is and then waits until the gate opens, so a decode of
// name's body is held while frames are drawn, and reads the file as it was
// when it opened.
type gatedFS struct {
	files    fs.FS
	name     string
	heldOpen int32
	// openCount counts name's opens; held is closed once the held open
	// waits, released once it returns, and gate once the gate opens.
	openCount atomic.Int32
	held      chan struct{}
	released  chan struct{}
	gate      chan struct{}
	openOnce  sync.Once
}

// newGatedFS answers files with the heldOpen-th open of name held at a
// gate, closed until open is called.
func newGatedFS(files fs.FS, name string, heldOpen int32) *gatedFS {
	return &gatedFS{files: files, name: name, heldOpen: heldOpen, held: make(chan struct{}), released: make(chan struct{}), gate: make(chan struct{})}
}

func (f *gatedFS) Open(name string) (fs.File, error) {
	file, err := f.files.Open(name)
	if name == f.name && f.openCount.Add(1) == f.heldOpen {
		close(f.held)
		<-f.gate
		close(f.released)
	}
	return file, err
}

func (f *gatedFS) Stat(name string) (fs.FileInfo, error) {
	return fs.Stat(f.files, name)
}

// open opens the gate, once.
func (f *gatedFS) open() {
	f.openOnce.Do(func() { close(f.gate) })
}

// awaitHeld waits for the held open to reach the gate, as h's WaitForReceive
// does.
func (f *gatedFS) awaitHeld(h *rendertest.Harness) {
	h.WaitForReceive("the held open of "+f.name+" to reach the gate", f.held)
}

// awaitReleased waits for the held open to return past the gate, as h's
// WaitForReceive does, and then for the decode it opened for to end.
func (f *gatedFS) awaitReleased(h *rendertest.Harness) {
	h.WaitForReceive("the held open of "+f.name+" to return", f.released)
	time.Sleep(50 * time.Millisecond)
}

// countOpens answers how many times name was opened.
func (f *gatedFS) countOpens() int {
	return int(f.openCount.Load())
}

// rendezvousFS is files whose second open of each of two names, a
// decode's of its body, waits up to rendertest.Timeout for the other's to
// begin, bothMet set when both had.
type rendezvousFS struct {
	fs.FS
	mutex      sync.Mutex
	openCounts map[string]int
	waiting    atomic.Int32
	bothMet    atomic.Bool
}

func (f *rendezvousFS) Open(name string) (fs.File, error) {
	f.mutex.Lock()
	if f.openCounts == nil {
		f.openCounts = map[string]int{}
	}
	f.openCounts[name]++
	body := f.openCounts[name] == 2
	f.mutex.Unlock()
	if body {
		f.waiting.Add(1)
		for deadline := time.Now().Add(rendertest.Timeout); f.waiting.Load() < 2 && time.Now().Before(deadline); time.Sleep(time.Millisecond) {
		}
		if f.waiting.Load() >= 2 {
			f.bothMet.Store(true)
		}
	}
	return f.FS.Open(name)
}

func TestTexturesDecodingInBackgroundWhileTasksAskAndAcquireThemAreEachWrittenOnce(t *testing.T) {
	// Thirty-two textures are acquired in the background, and while their
	// decode jobs run, each frame's two tasks ask again and again whether
	// each is decoded, and the first frames acquire the first half again:
	// the texture loader's mutex keeps the decodes apart from the
	// questions, the acquires and the decode job's writes, and each
	// texture is written once.
	const textureCount = 32
	h := rendertest.NewHarness(t)
	files := fstest.MapFS{}
	for index := range textureCount {
		encoded, _ := makePNG(t, 64, 64+index, 255)
		files[fmt.Sprintf("background/%d.png", index)] = &fstest.MapFile{Data: encoded}
	}
	var mutex sync.Mutex
	textures := make([]render.Texture, textureCount)
	decoded := &atomic.Bool{}
	h.Spawn(nil, &loaderPlugin{
		files:              files,
		recordingTaskCount: 2,
		duringFrame: func(frameIndex int, inventory render.Inventory, _ render.Frame) {
			mutex.Lock()
			if frameIndex == 0 && textures[0] == (render.Texture{}) {
				for index := range textures {
					textures[index] = inventory.AcquireTextureInBackground(fmt.Sprintf("background/%d.png", index), render.TextureOptions{})
				}
			}
			held := slices.Clone(textures)
			mutex.Unlock()
			if held[0] == (render.Texture{}) {
				return
			}
			if frameIndex == 1 {
				for index := range textureCount / 2 {
					inventory.ReleaseTexture(inventory.AcquireTexture(fmt.Sprintf("background/%d.png", index), render.TextureOptions{}))
				}
			}
			all := true
			for range 16 {
				all = true
				for _, texture := range held {
					all = inventory.TextureDecoded(texture) && all
				}
			}
			decoded.Store(all)
		},
	})

	stepUntil(t, h, decoded)
	h.Step()

	textureCalls := readTextureCalls(h.Calls())
	for index, texture := range textures {
		if writes := textureCalls.find(recording.CallKindWriteTexture, texture); len(writes) != 1 {
			t.Errorf("texture %d was written %d times, want once", index, len(writes))
		}
	}
}

//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative_test

import (
	"bytes"
	"encoding/binary"
	"errors"
	"image"
	"image/color"
	"runtime"
	"strings"
	"testing"

	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/wgpunative"
)

// The draws, dispatches and copies below are the gogpu plugin's tests of the
// same names, on the adapter pixelConfig asks for.

// pixelConfig is gfx's config of the tests that read pixels back: the
// software adapter, WARP on Windows and lavapipe on Linux, skipping the test
// where there is none, and Metal on macOS, which has none.
func pixelConfig() *gfx.Config {
	return &gfx.Config{ForceFallbackAdapter: runtime.GOOS != "darwin"}
}

// TestAKnownSceneOnTheFallbackAdapterMatchesItsExpectedImageThroughRequestCapture
// draws a window cleared to blue, with a white rectangle a scissor rect
// bounds and another a viewport bounds, whose every pixel is exact, and
// compares gfx's capture of it with the image they make.
func TestAKnownSceneOnTheFallbackAdapterMatchesItsExpectedImageThroughRequestCapture(t *testing.T) {
	h := newHarness(t)
	h.mustSpawnWithWindows(pixelConfig(), nil)
	window := h.openShownWindows(1)[0]
	h.mustDrawUntilFramed([]platform.Window{window}, nil)
	var framebuffer platform.Size
	h.pump(func(manager *platform.WindowManager) { framebuffer = manager.FramebufferSize(window) })
	var pipeline gfx.RenderPipeline
	h.readDevice(func(device gfx.Device) { pipeline = createPaintingPipeline(t, device, window) })
	width, height := uint32(framebuffer.Width), uint32(framebuffer.Height)
	scissor := image.Rect(int(width/8), int(height/8), int(width/8+width/4), int(height/8+height/4))
	viewport := image.Rect(int(width/2), int(height/2), int(width/2+width/3), int(height/2+height/4))

	picture := h.capture(window, func(event gfx.DrawEvent, device gfx.Device) {
		encoder, err := device.Encoder(event.Frame, 0, "")
		if err != nil {
			t.Errorf("Encoder answered %v", err)
			return
		}
		view := device.Framebuffer(event.Frame, window)
		pass := encoder.BeginRenderPass(gfx.RenderPassDescriptor{ColorAttachments: []gfx.RenderPassColorAttachment{{
			View: view, LoadOp: gfx.LoadOpClear, StoreOp: gfx.StoreOpStore, ClearValue: gfx.Color{B: 1, A: 1},
		}}})
		pass.SetPipeline(pipeline)
		pass.SetScissorRect(gfx.ScissorRect{X: uint32(scissor.Min.X), Y: uint32(scissor.Min.Y), Width: uint32(scissor.Dx()), Height: uint32(scissor.Dy())})
		pass.Draw(gfx.DrawArgs{VertexCount: 3, InstanceCount: 1})
		pass.End()
		pass = encoder.BeginRenderPass(gfx.RenderPassDescriptor{ColorAttachments: []gfx.RenderPassColorAttachment{{
			View: view, LoadOp: gfx.LoadOpLoad, StoreOp: gfx.StoreOpStore,
		}}})
		pass.SetPipeline(pipeline)
		pass.SetViewport(gfx.Viewport{
			X: float32(viewport.Min.X), Y: float32(viewport.Min.Y), Width: float32(viewport.Dx()), Height: float32(viewport.Dy()), MaxDepth: 1,
		})
		pass.Draw(gfx.DrawArgs{VertexCount: 3, InstanceCount: 1})
		pass.End()
	})
	if size := picture.Bounds().Size(); size != image.Pt(framebuffer.Width, framebuffer.Height) {
		t.Fatalf("the capture is %v, want the window's framebuffer, %v", size, framebuffer)
	}
	white, blue := color.NRGBA{R: 0xFF, G: 0xFF, B: 0xFF, A: 0xFF}, color.NRGBA{B: 0xFF, A: 0xFF}
	checkPicture(t, picture, func(x, y int) color.NRGBA {
		if pixel := image.Pt(x, y); pixel.In(scissor) || pixel.In(viewport) {
			return white
		}
		return blue
	})
}

func TestAStandaloneEncoderFinishesAndSubmits(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		encoder, err := device.CreateCommandEncoder(gfx.CommandEncoderDescriptor{Label: "standalone"})
		if err != nil {
			t.Errorf("CreateCommandEncoder answered %v", err)
			return
		}
		buffer, err := encoder.Finish()
		if err != nil {
			t.Errorf("Finish answered %v", err)
			return
		}
		if err := device.Submit(buffer); err != nil {
			t.Errorf("Submit answered %v", err)
		}
	})
}

func TestEachDrawSamplesATextureAsWritten(t *testing.T) {
	draws := map[string]func(pass gfx.RenderPassEncoder, indirect gfx.Buffer){
		"Draw": func(pass gfx.RenderPassEncoder, _ gfx.Buffer) {
			pass.Draw(gfx.DrawArgs{VertexCount: 3, InstanceCount: 1})
		},
		"DrawIndexed": func(pass gfx.RenderPassEncoder, _ gfx.Buffer) {
			pass.DrawIndexed(gfx.DrawIndexedArgs{IndexCount: 3, InstanceCount: 1})
		},
		"DrawIndirect":             func(pass gfx.RenderPassEncoder, indirect gfx.Buffer) { pass.DrawIndirect(indirect, 0) },
		"DrawIndexedIndirect":      func(pass gfx.RenderPassEncoder, indirect gfx.Buffer) { pass.DrawIndexedIndirect(indirect, 16) },
		"MultiDrawIndirect":        func(pass gfx.RenderPassEncoder, indirect gfx.Buffer) { pass.MultiDrawIndirect(indirect, 0, 1) },
		"MultiDrawIndexedIndirect": func(pass gfx.RenderPassEncoder, indirect gfx.Buffer) { pass.MultiDrawIndexedIndirect(indirect, 16, 1) },
	}
	for name, draw := range draws {
		t.Run(name, func(t *testing.T) {
			h := newHarness(t)
			h.mustSpawn(pixelConfig(), nil)

			var readback gfx.Buffer
			h.readDevice(func(device gfx.Device) { readback = drawSampledTexture(t, device, false, draw) })
			checkTexture(h, readback, sampledTexels)
		})
	}
}

func TestATextureDrawnIntoIsSampledAsDrawnByTheNextPass(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(pixelConfig(), nil)

	var readback gfx.Buffer
	h.readDevice(func(device gfx.Device) {
		encoder, err := device.CreateCommandEncoder(gfx.CommandEncoderDescriptor{})
		if err != nil {
			t.Errorf("CreateCommandEncoder answered %v", err)
			return
		}
		drawn := createTexture(t, device, sampledSide)
		target := createTexture(t, device, sampledSide)
		coverTarget(t, device, encoder, false, createSampledTexture(t, device), drawn, func(pass gfx.RenderPassEncoder) {
			pass.Draw(gfx.DrawArgs{VertexCount: 3, InstanceCount: 1})
		})
		coverTarget(t, device, encoder, false, drawn, target, func(pass gfx.RenderPassEncoder) {
			pass.Draw(gfx.DrawArgs{VertexCount: 3, InstanceCount: 1})
		})
		readback = readTexture(t, device, encoder, target)
	})
	checkTexture(h, readback, sampledTexels)
}

func TestEachDispatchWritesABufferReadBackThroughACopy(t *testing.T) {
	dispatches := map[string]func(pass gfx.ComputePassEncoder, indirect gfx.Buffer){
		"Dispatch":         func(pass gfx.ComputePassEncoder, _ gfx.Buffer) { pass.Dispatch(2, 1, 1) },
		"DispatchIndirect": func(pass gfx.ComputePassEncoder, indirect gfx.Buffer) { pass.DispatchIndirect(indirect, 0) },
	}
	for name, dispatch := range dispatches {
		t.Run(name, func(t *testing.T) {
			h := newHarness(t)
			h.mustSpawn(pixelConfig(), nil)

			var readback gfx.Buffer
			h.readDevice(func(device gfx.Device) { readback = dispatchSquares(t, device, false, dispatch) })
			checkSquares(h, readback)
		})
	}
}

func TestEachCopyIntoATextureReadsBackTheTexelsCopied(t *testing.T) {
	copies := map[string]func(t *testing.T, device gfx.Device, encoder gfx.CommandEncoder, destination gfx.Texture){
		"CopyBufferToTexture": func(t *testing.T, device gfx.Device, encoder gfx.CommandEncoder, destination gfx.Texture) {
			rows := make([]byte, 256*sampledSide)
			for row := range sampledSide {
				copy(rows[256*row:], sampledTexels[4*sampledSide*row:4*sampledSide*(row+1)])
			}
			source := createWrittenBuffer(t, device, gfx.BufferUsageFlagCopySrc, rows)
			encoder.CopyBufferToTexture(source, destination, []gfx.BufferTextureCopy{{
				BufferLayout: gfx.ImageDataLayout{BytesPerRow: 256, RowsPerImage: sampledSide},
				TextureBase:  gfx.ImageCopyTexture{Texture: destination},
				Size:         sampledSize,
			}})
		},
		"CopyTextureToTexture": func(t *testing.T, device gfx.Device, encoder gfx.CommandEncoder, destination gfx.Texture) {
			source := createSampledTexture(t, device)
			encoder.CopyTextureToTexture(source, destination, []gfx.TextureCopy{{
				Source: gfx.ImageCopyTexture{Texture: source}, Destination: gfx.ImageCopyTexture{Texture: destination}, Size: sampledSize,
			}})
		},
	}
	for name, copyInto := range copies {
		t.Run(name, func(t *testing.T) {
			h := newHarness(t)
			h.mustSpawn(pixelConfig(), nil)

			var readback gfx.Buffer
			h.readDevice(func(device gfx.Device) {
				destination := createTexture(t, device, sampledSide)
				encoder, err := device.CreateCommandEncoder(gfx.CommandEncoderDescriptor{})
				if err != nil {
					t.Errorf("CreateCommandEncoder answered %v", err)
					return
				}
				copyInto(t, device, encoder, destination)
				readback = readTexture(t, device, encoder, destination)
			})
			checkTexture(h, readback, sampledTexels)
		})
	}
}

// TestAClearedRangeOfABufferReadsBackAsZeroes also clears no bytes, which
// records nothing, as wgpu-native aborts on a clear of none.
func TestAClearedRangeOfABufferReadsBackAsZeroes(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(pixelConfig(), nil)

	var readback gfx.Buffer
	h.readDevice(func(device gfx.Device) {
		cleared := createWrittenBuffer(t, device, gfx.BufferUsageFlagCopySrc, []byte("sixteen bytes in"))
		encoder, err := device.CreateCommandEncoder(gfx.CommandEncoderDescriptor{})
		if err != nil {
			t.Errorf("CreateCommandEncoder answered %v", err)
			return
		}
		encoder.ClearBuffer(cleared, 4, 8)
		encoder.ClearBuffer(cleared, 0, 0)
		readback = readBuffer(t, device, encoder, cleared, 16)
	})
	if read, want := h.readBack(readback, 16), []byte("sixt\x00\x00\x00\x00\x00\x00\x00\x00s in"); !bytes.Equal(read, want) {
		t.Errorf("the buffer read %q, want %q", read, want)
	}
}

func TestEachPassStateReachesTheDrawAfterIt(t *testing.T) {
	whiteTexel := []byte{255, 255, 255, 255}
	equalStencilFace := gfx.StencilFaceState{Compare: gfx.CompareFunctionEqual}
	states := map[string]struct {
		blend                       gfx.BlendState
		depthStencil                gfx.DepthStencilState
		set                         func(pass gfx.RenderPassEncoder)
		paintedTexel                []byte
		paintedWidth, paintedHeight int
	}{
		"SetViewport": {
			set: func(pass gfx.RenderPassEncoder) {
				pass.SetViewport(gfx.Viewport{Width: 2, Height: sampledSide, MaxDepth: 1})
			},
			paintedTexel: whiteTexel, paintedWidth: 2, paintedHeight: sampledSide,
		},
		"SetScissorRect": {
			set:          func(pass gfx.RenderPassEncoder) { pass.SetScissorRect(gfx.ScissorRect{Width: sampledSide, Height: 2}) },
			paintedTexel: whiteTexel, paintedWidth: sampledSide, paintedHeight: 2,
		},
		"SetBlendConstant": {
			blend: gfx.BlendState{
				Color: gfx.BlendComponent{SrcFactor: gfx.BlendFactorConstant, DstFactor: gfx.BlendFactorZero, Operation: gfx.BlendOperationAdd},
				Alpha: gfx.BlendComponent{SrcFactor: gfx.BlendFactorOne, DstFactor: gfx.BlendFactorZero, Operation: gfx.BlendOperationAdd},
			},
			set:          func(pass gfx.RenderPassEncoder) { pass.SetBlendConstant(gfx.Color{R: 0.2, G: 0.4, B: 0.6, A: 1}) },
			paintedTexel: []byte{51, 102, 153, 255}, paintedWidth: sampledSide, paintedHeight: sampledSide,
		},
		"SetStencilReference": {
			depthStencil: gfx.DepthStencilState{
				Format: gfx.TextureFormatDepth24PlusStencil8, DepthCompare: gfx.CompareFunctionAlways,
				StencilFront: equalStencilFace, StencilBack: equalStencilFace, StencilReadMask: 0xff,
			},
			set:          func(pass gfx.RenderPassEncoder) { pass.SetStencilReference(clearedStencil) },
			paintedTexel: whiteTexel, paintedWidth: sampledSide, paintedHeight: sampledSide,
		},
	}
	for name, state := range states {
		t.Run(name, func(t *testing.T) {
			h := newHarness(t)
			h.mustSpawn(pixelConfig(), nil)

			var readback gfx.Buffer
			h.readDevice(func(device gfx.Device) { readback = paintTarget(t, device, state.blend, state.depthStencil, state.set) })
			texels := make([]byte, 4*sampledSide*sampledSide)
			for y := range state.paintedHeight {
				for x := range state.paintedWidth {
					copy(texels[4*(sampledSide*y+x):], state.paintedTexel)
				}
			}
			checkTexture(h, readback, texels)
		})
	}
}

func TestAPipelineOfAZeroLayoutRunsOverTheLayoutsReflected(t *testing.T) {
	t.Run("render", func(t *testing.T) {
		h := newHarness(t)
		h.mustSpawn(pixelConfig(), nil)

		var readback gfx.Buffer
		h.readDevice(func(device gfx.Device) {
			readback = drawSampledTexture(t, device, true, func(pass gfx.RenderPassEncoder, _ gfx.Buffer) {
				pass.Draw(gfx.DrawArgs{VertexCount: 3, InstanceCount: 1})
			})
		})
		checkTexture(h, readback, sampledTexels)
	})
	t.Run("compute", func(t *testing.T) {
		h := newHarness(t)
		h.mustSpawn(pixelConfig(), nil)

		var readback gfx.Buffer
		h.readDevice(func(device gfx.Device) {
			readback = dispatchSquares(t, device, true, func(pass gfx.ComputePassEncoder, _ gfx.Buffer) { pass.Dispatch(2, 1, 1) })
		})
		checkSquares(h, readback)
	})
}

// TestEachPassWritesItsTimestampsAtItsBoundariesInOrder resolves a render
// pass's timestamps and those of a compute pass dispatching after it, since
// Metal writes none for an empty one, and skips where the adapter has no
// timestamp queries. It resolves them in a submission of their own once the
// passes' has finished, since Metal may write a pass's timestamps after a
// resolve later in its submission has read them, and it compares a pass's
// end with its own beginning alone, since Metal runs passes needing nothing
// of each other at once: WebGPU leaves timestamp values to the
// implementation.
func TestEachPassWritesItsTimestampsAtItsBoundariesInOrder(t *testing.T) {
	h := newHarness(t)
	err := h.spawn(&gfx.Config{RequiredFeatures: gfx.FeatureFlagTimestampQuery}, nil)
	if errors.Is(err, wgpunative.ErrNoAdapter) || err != nil && strings.Contains(err.Error(), "lacks the features") {
		t.Skip(err)
	}
	if err != nil {
		t.Fatal(err)
	}

	var querySet gfx.QuerySet
	var resolved, readback gfx.Buffer
	h.readDevice(func(device gfx.Device) {
		if period := device.TimestampPeriod(); period <= 0 {
			t.Errorf("TimestampPeriod answered %v, want a tick's nanoseconds", period)
		}
		var err error
		if querySet, err = device.CreateQuerySet(gfx.QuerySetDescriptor{Type: gfx.QueryTypeTimestamp, Count: 4}); err != nil {
			t.Errorf("CreateQuerySet answered %v", err)
		}
		resolved = createBuffer(t, device, 32, gfx.BufferUsageFlagQueryResolve|gfx.BufferUsageFlagCopySrc)
		pipeline, group := createSquaresPipeline(t, device, gfx.PipelineLayout{}, createBuffer(t, device, 32, gfx.BufferUsageFlagStorage))
		target, err := device.CreateTextureView(createTexture(t, device, sampledSide), gfx.TextureViewDescriptor{})
		if err != nil {
			t.Errorf("CreateTextureView answered %v", err)
		}
		encoder, err := device.CreateCommandEncoder(gfx.CommandEncoderDescriptor{})
		if err != nil {
			t.Errorf("CreateCommandEncoder answered %v", err)
			return
		}
		encoder.BeginRenderPass(gfx.RenderPassDescriptor{
			ColorAttachments: []gfx.RenderPassColorAttachment{{View: target, LoadOp: gfx.LoadOpClear, StoreOp: gfx.StoreOpStore}},
			TimestampWrites:  gfx.PassTimestampWrites{QuerySet: querySet, BeginningOfPassWriteIndex: 0, EndOfPassWriteIndex: 1},
		}).End()
		pass := encoder.BeginComputePass(gfx.ComputePassDescriptor{
			TimestampWrites: gfx.PassTimestampWrites{QuerySet: querySet, BeginningOfPassWriteIndex: 2, EndOfPassWriteIndex: 3},
		})
		pass.SetPipeline(pipeline)
		pass.SetBindGroup(0, group, nil)
		pass.Dispatch(2, 1, 1)
		pass.End()
		readback = readBuffer(t, device, encoder, resolved, 32)
	})
	h.readBack(readback, 32)
	h.readDevice(func(device gfx.Device) {
		encoder, err := device.CreateCommandEncoder(gfx.CommandEncoderDescriptor{})
		if err != nil {
			t.Errorf("CreateCommandEncoder answered %v", err)
			return
		}
		encoder.ResolveQuerySet(querySet, 0, 4, resolved, 0)
		readback = readBuffer(t, device, encoder, resolved, 32)
	})
	read := h.readBack(readback, 32)
	var timestamps [4]uint64
	for index := range timestamps {
		timestamps[index] = binary.LittleEndian.Uint64(read[8*index:])
	}
	for pass, name := range []string{"render", "compute"} {
		beginning, end := timestamps[2*pass], timestamps[2*pass+1]
		if beginning == 0 || end < beginning {
			t.Errorf("the %s pass's timestamps are %d and %d, want a beginning not zero and an end at or after it", name, beginning, end)
		}
	}
}

// TestWhatWgpuNativeAbortsOnFailsFinishInstead records each command the
// plugin answers in Go, since wgpu-native aborts the process on it: Finish
// answers an error naming it, and nothing is logged.
func TestWhatWgpuNativeAbortsOnFailsFinishInstead(t *testing.T) {
	commands := map[string]struct {
		record func(t *testing.T, device gfx.Device, encoder gfx.CommandEncoder)
		named  string
	}{
		"a render pass on the zero view": {func(t *testing.T, device gfx.Device, encoder gfx.CommandEncoder) {
			encoder.BeginRenderPass(gfx.RenderPassDescriptor{ColorAttachments: []gfx.RenderPassColorAttachment{{
				LoadOp: gfx.LoadOpClear, StoreOp: gfx.StoreOpStore,
			}}}).End()
		}, "holds no texture view"},
		"a color attachment's undefined load op": {func(t *testing.T, device gfx.Device, encoder gfx.CommandEncoder) {
			view := createView(t, device, gfx.TextureFormatRGBA8Unorm, gfx.TextureUsageFlagRenderAttachment)
			encoder.BeginRenderPass(gfx.RenderPassDescriptor{ColorAttachments: []gfx.RenderPassColorAttachment{{
				View: view, StoreOp: gfx.StoreOpStore,
			}}}).End()
		}, "undefined"},
		"an index format of neither width": {func(t *testing.T, device gfx.Device, encoder gfx.CommandEncoder) {
			view := createView(t, device, gfx.TextureFormatRGBA8Unorm, gfx.TextureUsageFlagRenderAttachment)
			pass := encoder.BeginRenderPass(gfx.RenderPassDescriptor{ColorAttachments: []gfx.RenderPassColorAttachment{{
				View: view, LoadOp: gfx.LoadOpClear, StoreOp: gfx.StoreOpStore,
			}}})
			pass.SetIndexBuffer(createBuffer(t, device, 16, gfx.BufferUsageFlagIndex), gfx.IndexFormatUndefined, 0)
			pass.End()
		}, "index format"},
		"a copy of an aspect naming none": {func(t *testing.T, device gfx.Device, encoder gfx.CommandEncoder) {
			texture := createTexture(t, device, sampledSide)
			encoder.CopyTextureToBuffer(texture, createBuffer(t, device, 256*sampledSide, gfx.BufferUsageFlagCopyDst), []gfx.BufferTextureCopy{{
				BufferLayout: gfx.ImageDataLayout{BytesPerRow: 256},
				TextureBase:  gfx.ImageCopyTexture{Texture: texture, Aspect: gfx.TextureAspectDepthOnly + 1},
				Size:         sampledSize,
			}})
		}, "texture aspect"},
		"a copy from the zero buffer": {func(t *testing.T, device gfx.Device, encoder gfx.CommandEncoder) {
			encoder.CopyBufferToBuffer(gfx.Buffer{}, 0, createBuffer(t, device, 16, gfx.BufferUsageFlagCopyDst), 0, 16)
		}, "holds no buffer"},
		"the zero bind group": {func(t *testing.T, device gfx.Device, encoder gfx.CommandEncoder) {
			pass := encoder.BeginComputePass(gfx.ComputePassDescriptor{})
			pass.SetBindGroup(0, gfx.BindGroup{}, nil)
			pass.End()
		}, "holds no bind group"},
	}
	for name, command := range commands {
		t.Run(name, func(t *testing.T) {
			h := newHarness(t)
			h.mustSpawn(nil, nil)

			h.readDevice(func(device gfx.Device) {
				encoder, err := device.CreateCommandEncoder(gfx.CommandEncoderDescriptor{})
				if err != nil {
					t.Errorf("CreateCommandEncoder answered %v", err)
					return
				}
				command.record(t, device, encoder)
				buffer, err := encoder.Finish()
				if err == nil {
					buffer.Release()
				}
				if err == nil || !strings.Contains(err.Error(), command.named) {
					t.Errorf("Finish answered %v, want an error saying %q", err, command.named)
				}
			})
		})
	}
}

// TestACommandBufferWgpuNativeRefusesIsLoggedAndTheDeviceDrawsOn copies past
// a buffer's end, which wgpu-native logs at the finish and at the submit,
// where upstream's release aborts and our fork's reports it.
func TestACommandBufferWgpuNativeRefusesIsLoggedAndTheDeviceDrawsOn(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(pixelConfig(), nil)

	h.readDevice(func(device gfx.Device) {
		encoder, err := device.CreateCommandEncoder(gfx.CommandEncoderDescriptor{})
		if err != nil {
			t.Errorf("CreateCommandEncoder answered %v", err)
			return
		}
		encoder.CopyBufferToBuffer(createBuffer(t, device, 16, gfx.BufferUsageFlagCopySrc), 0, createBuffer(t, device, 16, gfx.BufferUsageFlagCopyDst), 0, 32)
		buffer, err := encoder.Finish()
		if err != nil {
			t.Errorf("Finish answered %v, want wgpu-native's error logged", err)
			return
		}
		if err := device.Submit(buffer); err != nil {
			t.Errorf("Submit answered %v", err)
		}
	})
	if logged := h.takeLogged(); len(logged) == 0 {
		t.Error("nothing was logged of a copy past a buffer's end")
	}
	checkDispatchDrawsOn(h)
}

// TestACommandBufferUsingAMappedBufferIsLoggedAtTheSubmit uses a buffer
// mapped at its creation, named by a copy or bound by a bind group, or one
// whose map is pending, which wgpu-native logs at the submit, where
// upstream's release aborts and our fork's reports it.
func TestACommandBufferUsingAMappedBufferIsLoggedAtTheSubmit(t *testing.T) {
	uses := map[string]func(t *testing.T, device gfx.Device, encoder gfx.CommandEncoder){
		"mapped at its creation, named by a copy": func(t *testing.T, device gfx.Device, encoder gfx.CommandEncoder) {
			encoder.CopyBufferToBuffer(createMappedBuffer(t, device), 0, createBuffer(t, device, 32, gfx.BufferUsageFlagCopyDst), 0, 32)
		},
		"mapped at its creation, bound by a bind group": func(t *testing.T, device gfx.Device, encoder gfx.CommandEncoder) {
			pipeline, group := createSquaresPipeline(t, device, gfx.PipelineLayout{}, createMappedBuffer(t, device))
			pass := encoder.BeginComputePass(gfx.ComputePassDescriptor{})
			pass.SetPipeline(pipeline)
			pass.SetBindGroup(0, group, nil)
			pass.Dispatch(2, 1, 1)
			pass.End()
		},
		"whose map is pending": func(t *testing.T, device gfx.Device, encoder gfx.CommandEncoder) {
			pending := createBuffer(t, device, 32, gfx.BufferUsageFlagMapRead|gfx.BufferUsageFlagCopyDst)
			if err := device.MapBuffer(pending, gfx.MapModeRead, 0, 32); err != nil {
				t.Errorf("MapBuffer answered %v", err)
			}
			encoder.CopyBufferToBuffer(createBuffer(t, device, 32, gfx.BufferUsageFlagCopySrc), 0, pending, 0, 32)
		},
	}
	for name, use := range uses {
		t.Run(name, func(t *testing.T) {
			h := newHarness(t)
			h.mustSpawn(pixelConfig(), nil)

			h.readDevice(func(device gfx.Device) {
				encoder, err := device.CreateCommandEncoder(gfx.CommandEncoderDescriptor{})
				if err != nil {
					t.Errorf("CreateCommandEncoder answered %v", err)
					return
				}
				use(t, device, encoder)
				buffer, err := encoder.Finish()
				if err != nil {
					t.Errorf("Finish answered %v", err)
					return
				}
				if err := device.Submit(buffer); err != nil {
					t.Errorf("Submit answered %v", err)
				}
			})
			logged := h.takeLogged()
			if len(logged) != 1 || !strings.Contains(logged[0].Error(), "still mapped") {
				t.Errorf("logged %v, want wgpu-native's error that the buffer is still mapped", logged)
			}
			checkDispatchDrawsOn(h)
		})
	}
}

// createMappedBuffer creates a 32-byte storage buffer mapped at its
// creation.
func createMappedBuffer(t *testing.T, device gfx.Device) gfx.Buffer {
	buffer, err := device.CreateBuffer(gfx.BufferDescriptor{Size: 32, Usage: gfx.BufferUsageFlagStorage | gfx.BufferUsageFlagCopySrc, MappedAtCreation: true})
	if err != nil {
		t.Errorf("CreateBuffer answered %v", err)
	}
	return buffer
}

// checkDispatchDrawsOn checks that a dispatch still writes its squares, after
// a submit wgpu-native refused.
func checkDispatchDrawsOn(h *harness) {
	h.t.Helper()
	var readback gfx.Buffer
	h.readDevice(func(device gfx.Device) {
		readback = dispatchSquares(h.t, device, false, func(pass gfx.ComputePassEncoder, _ gfx.Buffer) { pass.Dispatch(2, 1, 1) })
	})
	checkSquares(h, readback)
}

// paintingWGSL paints white over every pixel of its target.
const paintingWGSL = `
@vertex
fn corner(@builtin(vertex_index) index: u32) -> @builtin(position) vec4f {
	let corners = array(vec2f(-1, -1), vec2f(3, -1), vec2f(-1, 3));
	return vec4f(corners[index], 0, 1);
}

@fragment
fn paint() -> @location(0) vec4f {
	return vec4f(1);
}
`

// createPaintingPipeline creates a pipeline of paintingWGSL drawing into
// window's framebuffers, in its surface's format.
func createPaintingPipeline(t *testing.T, device gfx.Device, window platform.Window) gfx.RenderPipeline {
	configuration, _ := device.SurfaceConfiguration(window)
	return createRenderPipeline(t, device, paintingWGSL, nil, nil, func(descriptor *gfx.RenderPipelineDescriptor) {
		descriptor.Fragment.Targets[0].Format = configuration.Format
	})
}

// sampledSide is the side, in texels, of the texture drawSampledTexture
// samples and of the target it draws.
const sampledSide = 4

// sampledSize is the size of a texture sampledSide texels square.
var sampledSize = gfx.Extent3D{Width: sampledSide, Height: sampledSide, DepthOrArrayLayers: 1}

// sampledTexels are the texels createSampledTexture writes, each different.
var sampledTexels = func() []byte {
	texels := make([]byte, 4*sampledSide*sampledSide)
	for texel := range sampledSide * sampledSide {
		copy(texels[4*texel:], []byte{byte(16 * texel), byte(255 - 16*texel), byte(texel), 255})
	}
	return texels
}()

// createSampledTexture creates a texture sampledSide texels square holding
// sampledTexels, written at the next submit.
func createSampledTexture(t *testing.T, device gfx.Device) gfx.Texture {
	texture := createTexture(t, device, sampledSide)
	layout := gfx.ImageDataLayout{BytesPerRow: 4 * sampledSide, RowsPerImage: sampledSide}
	if err := device.WriteTexture(gfx.ImageCopyTexture{Texture: texture}, sampledTexels, layout, sampledSize); err != nil {
		t.Errorf("WriteTexture answered %v", err)
	}
	return texture
}

// drawSampledTexture writes sampledTexels into a texture, covers a target of
// the same size with it through coverTarget with draw, given an indirect
// buffer of a draw's arguments at 0 and an indexed draw's at 16, submits,
// copies the target into a buffer of 256-byte rows, and maps that for
// reading. The pipeline's layout is reflected when reflected is true,
// sampledLayout's otherwise.
func drawSampledTexture(t *testing.T, device gfx.Device, reflected bool, draw func(pass gfx.RenderPassEncoder, indirect gfx.Buffer)) gfx.Buffer {
	indices := createWrittenBuffer(t, device, gfx.BufferUsageFlagIndex, []uint32{0, 1, 2})
	indirect := createWrittenBuffer(t, device, gfx.BufferUsageFlagIndirect, []uint32{3, 1, 0, 0, 3, 1, 0, 0, 0})
	target := createTexture(t, device, sampledSide)
	encoder, err := device.CreateCommandEncoder(gfx.CommandEncoderDescriptor{})
	if err != nil {
		t.Errorf("CreateCommandEncoder answered %v", err)
		return gfx.Buffer{}
	}
	coverTarget(t, device, encoder, reflected, createSampledTexture(t, device), target, func(pass gfx.RenderPassEncoder) {
		pass.SetIndexBuffer(indices, gfx.IndexFormatUint32, 0)
		draw(pass, indirect)
	})
	return readTexture(t, device, encoder, target)
}

// coverTarget records into encoder a render pass covering target, sampledSide
// texels square and cleared to transparent black, with picture through
// coveringWGSL, from a vertex buffer of corners, with draw. The pipeline's
// layout is reflected when reflected is true, sampledLayout's otherwise.
func coverTarget(t *testing.T, device gfx.Device, encoder gfx.CommandEncoder, reflected bool, picture, target gfx.Texture, draw func(pass gfx.RenderPassEncoder)) {
	pictureView, err := device.CreateTextureView(picture, gfx.TextureViewDescriptor{})
	if err != nil {
		t.Errorf("CreateTextureView answered %v", err)
	}
	sampler, err := device.CreateSampler(gfx.SamplerDescriptor{})
	if err != nil {
		t.Errorf("CreateSampler answered %v", err)
	}
	var groups []gfx.BindGroupLayout
	if !reflected {
		groupLayout, err := device.CreateBindGroupLayout(gfx.BindGroupLayoutDescriptor{Entries: sampledLayout.Entries[1:]})
		if err != nil {
			t.Errorf("CreateBindGroupLayout answered %v", err)
		}
		groups = []gfx.BindGroupLayout{groupLayout}
	}
	corner := gfx.VertexBufferLayout{ArrayStride: 8, Attributes: []gfx.VertexAttribute{{Format: gfx.VertexFormatFloat32x2}}}
	pipeline := createRenderPipeline(t, device, wgpunative.CoveringWGSL, groups, []gfx.VertexBufferLayout{corner}, nil)
	if reflected {
		groups = []gfx.BindGroupLayout{device.RenderPipelineBindGroupLayout(pipeline, 0)}
	}
	group, err := device.CreateBindGroup(gfx.BindGroupDescriptor{Layout: groups[0], Entries: []gfx.BindGroupEntry{
		{Binding: 1, TextureView: pictureView}, {Binding: 2, Sampler: sampler},
	}})
	if err != nil {
		t.Errorf("CreateBindGroup answered %v", err)
	}
	corners := createWrittenBuffer(t, device, gfx.BufferUsageFlagVertex, []float32{-1, -1, 3, -1, -1, 3})
	recordIntoTarget(t, device, encoder, target, gfx.RenderPassDepthStencilAttachment{}, func(pass gfx.RenderPassEncoder) {
		pass.SetPipeline(pipeline)
		pass.SetBindGroup(0, group, nil)
		pass.SetVertexBuffer(0, corners, 0)
		draw(pass)
	})
}

// clearedStencil is the stencil value paintTarget clears its depth-stencil
// attachment to.
const clearedStencil = 1

// paintTarget paints paintingWGSL over a target sampledSide texels square,
// cleared to transparent black, with set's pass state, through a pipeline of
// blend and depthStencil. A depth-stencil format draws with an attachment of
// it, its stencil cleared to clearedStencil. It submits, copies the target
// into a buffer of 256-byte rows, and maps that for reading.
func paintTarget(t *testing.T, device gfx.Device, blend gfx.BlendState, depthStencil gfx.DepthStencilState, set func(pass gfx.RenderPassEncoder)) gfx.Buffer {
	pipeline := createRenderPipeline(t, device, paintingWGSL, nil, nil, func(descriptor *gfx.RenderPipelineDescriptor) {
		descriptor.Fragment.Targets[0].Blend = blend
		descriptor.DepthStencil = depthStencil
	})
	var attachment gfx.RenderPassDepthStencilAttachment
	if depthStencil.Format != 0 {
		texture, err := device.CreateTexture(gfx.TextureDescriptor{Size: sampledSize, Format: depthStencil.Format, Usage: gfx.TextureUsageFlagRenderAttachment})
		if err != nil {
			t.Errorf("CreateTexture answered %v", err)
		}
		view, err := device.CreateTextureView(texture, gfx.TextureViewDescriptor{})
		if err != nil {
			t.Errorf("CreateTextureView answered %v", err)
		}
		attachment = gfx.RenderPassDepthStencilAttachment{
			View: view, DepthLoadOp: gfx.LoadOpClear, DepthStoreOp: gfx.StoreOpDiscard, DepthClearValue: 1,
			StencilLoadOp: gfx.LoadOpClear, StencilStoreOp: gfx.StoreOpDiscard, StencilClearValue: clearedStencil,
		}
	}
	target := createTexture(t, device, sampledSide)
	encoder, err := device.CreateCommandEncoder(gfx.CommandEncoderDescriptor{})
	if err != nil {
		t.Errorf("CreateCommandEncoder answered %v", err)
		return gfx.Buffer{}
	}
	recordIntoTarget(t, device, encoder, target, attachment, func(pass gfx.RenderPassEncoder) {
		pass.SetPipeline(pipeline)
		set(pass)
		pass.Draw(gfx.DrawArgs{VertexCount: 3, InstanceCount: 1})
	})
	return readTexture(t, device, encoder, target)
}

// recordIntoTarget records into encoder draw in a render pass on target,
// cleared to transparent black, and depthStencil.
func recordIntoTarget(t *testing.T, device gfx.Device, encoder gfx.CommandEncoder, target gfx.Texture, depthStencil gfx.RenderPassDepthStencilAttachment, draw func(pass gfx.RenderPassEncoder)) {
	targetView, err := device.CreateTextureView(target, gfx.TextureViewDescriptor{})
	if err != nil {
		t.Errorf("CreateTextureView answered %v", err)
	}
	pass := encoder.BeginRenderPass(gfx.RenderPassDescriptor{
		ColorAttachments:       []gfx.RenderPassColorAttachment{{View: targetView, LoadOp: gfx.LoadOpClear, StoreOp: gfx.StoreOpStore}},
		DepthStencilAttachment: depthStencil,
	})
	draw(pass)
	pass.End()
}

// readTexture copies texture, sampledSide texels square, after encoder's
// commands into a buffer of 256-byte rows, submits, and maps that for
// reading.
func readTexture(t *testing.T, device gfx.Device, encoder gfx.StandaloneCommandEncoder, texture gfx.Texture) gfx.Buffer {
	readback := createBuffer(t, device, 256*sampledSide, gfx.BufferUsageFlagMapRead|gfx.BufferUsageFlagCopyDst)
	encoder.CopyTextureToBuffer(texture, readback, []gfx.BufferTextureCopy{{
		BufferLayout: gfx.ImageDataLayout{BytesPerRow: 256, RowsPerImage: sampledSide},
		TextureBase:  gfx.ImageCopyTexture{Texture: texture},
		Size:         sampledSize,
	}})
	submitAndMap(t, device, encoder, readback, 256*sampledSide)
	return readback
}

// readBuffer copies size bytes of buffer after encoder's commands into a
// buffer, submits, and maps that for reading.
func readBuffer(t *testing.T, device gfx.Device, encoder gfx.StandaloneCommandEncoder, buffer gfx.Buffer, size uint64) gfx.Buffer {
	readback := createBuffer(t, device, size, gfx.BufferUsageFlagMapRead|gfx.BufferUsageFlagCopyDst)
	encoder.CopyBufferToBuffer(buffer, 0, readback, 0, size)
	submitAndMap(t, device, encoder, readback, size)
	return readback
}

// dispatchSquares dispatches squaresWGSL with dispatch, given an indirect
// buffer of 2, 1 and 1 workgroups, into a storage buffer of 8 squares,
// submits, copies it into a buffer, and maps that for reading. The
// pipeline's layout is reflected when reflected is true, explicit otherwise.
func dispatchSquares(t *testing.T, device gfx.Device, reflected bool, dispatch func(pass gfx.ComputePassEncoder, indirect gfx.Buffer)) gfx.Buffer {
	var layout gfx.PipelineLayout
	if !reflected {
		groupLayout, err := device.CreateBindGroupLayout(gfx.BindGroupLayoutDescriptor{Entries: []gfx.BindGroupLayoutEntry{{
			Binding: 0, Visibility: gfx.ShaderStageFlagCompute, Buffer: gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeStorage},
		}}})
		if err != nil {
			t.Errorf("CreateBindGroupLayout answered %v", err)
		}
		if layout, err = device.CreatePipelineLayout(gfx.PipelineLayoutDescriptor{BindGroupLayouts: []gfx.BindGroupLayout{groupLayout}}); err != nil {
			t.Errorf("CreatePipelineLayout answered %v", err)
		}
	}
	squares := createBuffer(t, device, 32, gfx.BufferUsageFlagStorage|gfx.BufferUsageFlagCopySrc)
	pipeline, group := createSquaresPipeline(t, device, layout, squares)
	indirect := createWrittenBuffer(t, device, gfx.BufferUsageFlagIndirect, []uint32{2, 1, 1})

	encoder, err := device.CreateCommandEncoder(gfx.CommandEncoderDescriptor{})
	if err != nil {
		t.Errorf("CreateCommandEncoder answered %v", err)
		return gfx.Buffer{}
	}
	pass := encoder.BeginComputePass(gfx.ComputePassDescriptor{})
	pass.SetPipeline(pipeline)
	pass.SetBindGroup(0, group, nil)
	dispatch(pass, indirect)
	pass.End()
	return readBuffer(t, device, encoder, squares, 32)
}

// createSquaresPipeline creates squaresWGSL's pipeline over layout, the zero
// layout reflected, and a bind group of squares at its binding 0.
func createSquaresPipeline(t *testing.T, device gfx.Device, layout gfx.PipelineLayout, squares gfx.Buffer) (gfx.ComputePipeline, gfx.BindGroup) {
	module, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: squaresWGSL})
	if err != nil {
		t.Errorf("CreateShaderModule answered %v", err)
	}
	pipeline, err := device.CreateComputePipeline(gfx.ComputePipelineDescriptor{Layout: layout, Module: module, EntryPoint: "square"})
	if err != nil {
		t.Errorf("CreateComputePipeline answered %v", err)
	}
	group, err := device.CreateBindGroup(gfx.BindGroupDescriptor{Layout: device.ComputePipelineBindGroupLayout(pipeline, 0), Entries: []gfx.BindGroupEntry{{Binding: 0, Buffer: squares}}})
	if err != nil {
		t.Errorf("CreateBindGroup answered %v", err)
	}
	return pipeline, group
}

// checkTexture reads back readback, a texture sampledSide texels square
// copied into 256-byte rows, and checks that it holds texels row by row.
func checkTexture(h *harness, readback gfx.Buffer, texels []byte) {
	h.t.Helper()
	read := h.readBack(readback, 256*sampledSide)
	for row := range sampledSide {
		rowRead := read[256*row : 256*row+4*sampledSide]
		rowWanted := texels[4*sampledSide*row : 4*sampledSide*(row+1)]
		if !bytes.Equal(rowRead, rowWanted) {
			h.t.Errorf("row %d read % x, want % x", row, rowRead, rowWanted)
		}
	}
}

// checkSquares reads back readback, dispatchSquares', and checks that it
// holds the squares of 0 to 7.
func checkSquares(h *harness, readback gfx.Buffer) {
	h.t.Helper()
	read := h.readBack(readback, 32)
	want := make([]byte, 0, 32)
	for index := range uint32(8) {
		want = binary.LittleEndian.AppendUint32(want, index*index)
	}
	if !bytes.Equal(read, want) {
		h.t.Errorf("the dispatch wrote % x, want the squares of 0 to 7, % x", read, want)
	}
}

// createWrittenBuffer creates a buffer of usage, and CopyDst, holding
// values, a slice of fixed-size numbers, little-endian. The write lands at
// the next submit.
func createWrittenBuffer(t *testing.T, device gfx.Device, usage gfx.BufferUsageFlags, values any) gfx.Buffer {
	written, err := binary.Append(nil, binary.LittleEndian, values)
	if err != nil {
		t.Errorf("encoding %v answered %v", values, err)
	}
	buffer := createBuffer(t, device, uint64(len(written)), usage|gfx.BufferUsageFlagCopyDst)
	if err := device.WriteBuffer(buffer, 0, written); err != nil {
		t.Errorf("WriteBuffer answered %v", err)
	}
	return buffer
}

// submitAndMap finishes encoder, submits it and maps size bytes of readback
// for reading.
func submitAndMap(t *testing.T, device gfx.Device, encoder gfx.StandaloneCommandEncoder, readback gfx.Buffer, size uint64) {
	buffer, err := encoder.Finish()
	if err != nil {
		t.Errorf("Finish answered %v", err)
		return
	}
	if err := device.Submit(buffer); err != nil {
		t.Errorf("Submit answered %v", err)
	}
	if err := device.MapBuffer(readback, gfx.MapModeRead, 0, size); err != nil {
		t.Errorf("MapBuffer answered %v", err)
	}
}

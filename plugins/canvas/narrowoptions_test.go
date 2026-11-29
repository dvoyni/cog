package canvas_test

import (
	"maps"
	"math"
	"slices"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/canvas/canvastest"
	"github.com/dvoyni/cog/plugins/platform"
)

func TestANarrowedListsLayerAndOrderReplaceEachEntrysAndItsClipIsIntersectedWithTheEntrys(t *testing.T) {
	h := canvastest.NewHarness(t)
	h.Spawn(nil, nil, &fileMounter{files: makeGateFiles(t)})
	h.OpenWindow(platform.Size{Width: 64, Height: 48})
	narrowClip := m.Rect{X: -20, Y: -20, Width: 30, Height: 30}
	ownClip := m.Rect{X: -5, Y: -30, Width: 30, Height: 40}
	// The part both the narrowed list's clip and the entries' own hold.
	sharedClip := m.Rect{X: -5, Y: -20, Width: 15, Height: 30}
	shapeRect := m.Rect{X: -10, Y: -10, Width: 20, Height: 20}
	tree := canvas.MeshFileFromFile(gateTreePath)
	triangles := makeSquareTriangles(12)
	sprites := []canvas.Sprite{{Size: m.Vec2{X: 8, Y: 8}, Layer: 7, Order: 8, Clip: ownClip}, {Size: m.Vec2{X: 8, Y: 8}, Layer: 9}}
	meshes := []canvas.Mesh{{File: tree, Layer: 7, Order: 8, Clip: ownClip}, {File: tree, Layer: 9}}
	recordedSprites := slices.Clone(sprites)
	recordedMeshes := slices.Clone(meshes)
	h.Record(func(list canvas.CommandList) {
		narrowedList := list.Narrowed(canvas.NarrowOptions{Layer: 3, Order: -2, Clip: narrowClip})
		narrowedList.DrawShape(canvas.Shape{Rect: shapeRect, Layer: 7, Order: 8, Clip: ownClip})
		narrowedList.DrawShape(canvas.Shape{Rect: shapeRect, Layer: 9})
		narrowedList.DrawSprite(canvas.Sprite{Size: m.Vec2{X: 8, Y: 8}, Layer: 7, Order: 8, Clip: ownClip})
		narrowedList.DrawSprites(sprites)
		narrowedList.DrawText(canvas.Text{String: "a", Size: 8, Layer: 7, Order: 8, Clip: ownClip})
		narrowedList.DrawTriangles(canvas.DrawTrianglesOptions{Layer: 7, Order: 8, Clip: ownClip}, triangles)
		narrowedList.DrawMesh(canvas.Mesh{File: tree, Layer: 7, Order: 8, Clip: ownClip})
		narrowedList.DrawMeshes(meshes)
		// The list narrowed from is left as it was.
		list.DrawShape(canvas.Shape{Rect: shapeRect, Layer: 7, Order: 8, Clip: ownClip})
	})

	h.Step()

	entries := findEntriesInRecordingOrder(h.Frames()[0])
	if len(entries) != 11 {
		t.Fatalf("the frame holds %d entries, want the 10 of the narrowed list and the 1 of the list it was narrowed from", len(entries))
	}
	wantClips := []m.Rect{sharedClip, narrowClip, sharedClip, sharedClip, narrowClip, sharedClip, sharedClip, sharedClip, sharedClip, narrowClip}
	for index, entry := range entries[:10] {
		if entry.Layer != 3 || entry.Order != -2 || findEntryClip(entry) != wantClips[index] {
			t.Errorf("entry %d of the narrowed list, of kind %d, is of layer %d, order %d, clip %v, want 3, -2 and %v", index, entry.Kind, entry.Layer, entry.Order, findEntryClip(entry), wantClips[index])
		}
	}
	if last := entries[10]; last.Layer != 7 || last.Order != 8 || findEntryClip(last) != ownClip {
		t.Errorf("the entry of the list narrowed from is of layer %d, order %d, clip %v, want its own, 7, 8 and %v", last.Layer, last.Order, findEntryClip(last), ownClip)
	}
	if !slices.Equal(sprites, recordedSprites) || !slices.Equal(meshes, recordedMeshes) {
		t.Errorf("the slices recorded in bulk are %+v and %+v, want them as the caller gave them, %+v and %+v", sprites, meshes, recordedSprites, recordedMeshes)
	}
}

func TestAnEntryDrawsNothingWhereItsClipAndTheNarrowedClipDoNotOverlapAndAZeroClipMeansNone(t *testing.T) {
	// A fill over everything the camera sees, so only a clip keeps it out.
	coveringRect := m.Rect{X: -100, Y: -100, Width: 200, Height: 200}
	leftClip := m.Rect{X: -10, Y: -10, Width: 10, Height: 10}
	rightClip := m.Rect{X: 5, Y: -10, Width: 10, Height: 10}
	cases := []struct {
		name                string
		narrowClip, ownClip m.Rect
		drawn               bool
		wantClip            m.Rect
	}{
		{name: "clips apart", narrowClip: leftClip, ownClip: rightClip},
		{name: "clips touching along an edge", narrowClip: leftClip, ownClip: m.Rect{Y: -10, Width: 10, Height: 10}},
		// What both hold is the rectangle at the origin of no size, the zero
		// one, which would mean no clip.
		{name: "clips touching at the origin", narrowClip: leftClip, ownClip: m.Rect{Width: 10, Height: 10}},
		{name: "a narrowed clip of no area", narrowClip: m.Rect{X: 3, Y: 3}},
		{name: "a clip of no area of its own", ownClip: m.Rect{X: 3, Y: 3, Width: 5}},
		{name: "no narrowed clip", ownClip: rightClip, drawn: true, wantClip: rightClip},
		{name: "no clip of its own", narrowClip: leftClip, drawn: true, wantClip: leftClip},
		{name: "neither", drawn: true},
		{name: "a clip of a negative size", narrowClip: m.Rect{X: -10, Y: -10, Width: 30, Height: 20}, ownClip: m.Rect{X: 15, Y: 10, Width: -10, Height: -20}, drawn: true, wantClip: m.Rect{X: 5, Y: -10, Width: 10, Height: 20}},
	}
	for _, camera := range []canvas.Camera{{}, {Rotation: math.Pi / 4}} {
		h := canvastest.NewHarness(t)
		h.Spawn(nil, nil)
		h.OpenWindow(platform.Size{Width: 64, Height: 48})
		h.Record(func(list canvas.CommandList) {
			list.SetCamera(camera)
			for _, clips := range cases {
				list.Narrowed(canvas.NarrowOptions{Clip: clips.narrowClip}).DrawShape(canvas.Shape{Rect: coveringRect, Clip: clips.ownClip})
			}
		})

		h.Step()

		drawn := map[int]m.Rect{}
		for _, entry := range findDrawnEntries(h.Frames()[0]) {
			drawn[entry.IndexInCommandList] = entry.Shape.Clip
		}
		for index, clips := range cases {
			clip, isDrawn := drawn[index]
			if isDrawn != clips.drawn || isDrawn && clip != clips.wantClip {
				t.Errorf("through a camera turned %g, %s: narrowed to %v, a fill clipped to %v is drawn: %v, clipped to %v, want drawn %v, clipped to %v", camera.Rotation, clips.name, clips.narrowClip, clips.ownClip, isDrawn, clip, clips.drawn, clips.wantClip)
			}
		}
	}
}

func TestNarrowingANarrowedListTakesTheLaterLayerAndOrderAndKeepsWithinEveryClip(t *testing.T) {
	h := canvastest.NewHarness(t)
	h.Spawn(nil, nil)
	h.OpenWindow(platform.Size{Width: 64, Height: 48})
	shapeRect := m.Rect{X: -30, Y: -20, Width: 60, Height: 40}
	firstClip := m.Rect{X: -20, Y: -20, Width: 30, Height: 30}
	secondClip := m.Rect{X: -5, Y: -30, Width: 30, Height: 40}
	sharedClip := m.Rect{X: -5, Y: -20, Width: 15, Height: 30}
	distantClip := m.Rect{X: 20, Y: 0, Width: 5, Height: 5}
	h.Record(func(list canvas.CommandList) {
		outerList := list.Narrowed(canvas.NarrowOptions{Layer: 1, Order: 2, Clip: firstClip})
		innerList := outerList.Narrowed(canvas.NarrowOptions{Layer: 3, Order: 4, Clip: secondClip})
		innerList.DrawShape(canvas.Shape{Rect: shapeRect})
		// No clip given keeps those before, and zero is a layer and order.
		innerList.Narrowed(canvas.NarrowOptions{}).DrawShape(canvas.Shape{Rect: shapeRect})
		innerList.Narrowed(canvas.NarrowOptions{Clip: distantClip}).DrawShape(canvas.Shape{Rect: shapeRect})
		// Nothing widens clips that held nothing together.
		innerList.Narrowed(canvas.NarrowOptions{Clip: distantClip}).Narrowed(canvas.NarrowOptions{Clip: shapeRect}).DrawShape(canvas.Shape{Rect: shapeRect})
		outerList.DrawShape(canvas.Shape{Rect: shapeRect})
	})

	h.Step()

	frame := h.Frames()[0]
	drawn := map[int]canvas.InspectedEntry{}
	for _, entry := range findDrawnEntries(frame) {
		drawn[entry.IndexInCommandList] = entry
	}
	want := map[int]struct {
		layer, order int32
		clip         m.Rect
	}{0: {3, 4, sharedClip}, 1: {0, 0, sharedClip}, 4: {1, 2, firstClip}}
	if len(drawn) != len(want) {
		t.Errorf("the frame drew %d of the 5 entries, %+v, want those at %v alone", len(drawn), drawn, slices.Sorted(maps.Keys(want)))
	}
	for index, entry := range want {
		if got := drawn[index]; got.Layer != entry.layer || got.Order != entry.order || got.Shape.Clip != entry.clip {
			t.Errorf("entry %d drew at layer %d, order %d, clipped to %v, want %d, %d and %v", index, got.Layer, got.Order, got.Shape.Clip, entry.layer, entry.order, entry.clip)
		}
	}
}

func TestSetCameraOnANarrowedListPanics(t *testing.T) {
	h := canvastest.NewHarness(t)
	h.Spawn(nil, nil)
	h.OpenWindow(platform.Size{Width: 64, Height: 48})
	var recovered any
	h.Record(func(list canvas.CommandList) {
		defer func() { recovered = recover() }()
		list.Narrowed(canvas.NarrowOptions{}).SetCamera(canvas.Camera{})
	})

	h.Step()

	if recovered == nil {
		t.Errorf("a camera was set on a narrowed list, want a panic")
	}
	if cameras := h.Frames()[0].Cameras; len(cameras) != 0 {
		t.Errorf("the frame was seen through %+v, want no camera set", cameras)
	}
}

// findEntryClip answers the clip of the record entry inspects.
func findEntryClip(entry canvas.InspectedEntry) m.Rect {
	switch entry.Kind {
	case canvas.EntryKindShape:
		return entry.Shape.Clip
	case canvas.EntryKindSprite:
		return entry.Sprite.Clip
	case canvas.EntryKindText:
		return entry.Text.Clip
	case canvas.EntryKindTriangles:
		return entry.TrianglesOptions.Clip
	}
	return entry.Mesh.Clip
}

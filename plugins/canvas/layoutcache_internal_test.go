package canvas

import (
	"fmt"
	"slices"
	"testing"
)

func TestALayoutIsFreedAtTheEndOfTheFrameItHasGoneUnusedForTheIdleFrames(t *testing.T) {
	// Each layout is used in its frames and is then freed at the end of the
	// frame idleFrames after its last, whichever frames it was looked at in
	// between.
	for _, idleFrames := range []int{1, 2, 3, 120, expiryBucketCount, 3000} {
		t.Run(fmt.Sprintf("idle=%d", idleFrames), func(t *testing.T) {
			cache := newTestLayoutCache(idleFrames)
			usedFrames := map[string][]int{
				"once":                  {0},
				"later":                 {5},
				"every frame":           {0, 1, 2, 3, 4, 5, 6, 7},
				"as it would be freed":  {0, idleFrames},
				"just before":           {0, idleFrames - 1},
				"again and again":       {0, idleFrames, 2 * idleFrames, 3*idleFrames - 1},
				"again once freed":      {0, idleFrames + 1},
				"at a third, then half": {1, 1 + idleFrames/3, 1 + idleFrames/3 + idleFrames/2},
			}
			lastUsedFrames := map[string]int{}
			for frame := range 5*idleFrames + 10 {
				for text, frames := range usedFrames {
					if !slices.Contains(frames, frame) {
						continue
					}
					input := layoutInput{text: text}
					if cache.find(input) == nil {
						cache.add(input, TextLayout{})
					}
					lastUsedFrames[text] = frame
				}

				cache.endFrame()

				for text, lastUsed := range lastUsedFrames {
					_, held := cache.layouts[layoutInput{text: text}]
					if want := frame-lastUsed < idleFrames; held != want {
						t.Fatalf("the layout %q, last used in frame %d, is held %v at the end of frame %d, want %v", text, lastUsed, held, frame, want)
					}
				}
			}
		})
	}
}

func TestALayoutUsedFrameAfterFrameIsKeptWithoutAllocating(t *testing.T) {
	cache := newTestLayoutCache(120)
	var inputs []layoutInput
	for index := range 100 {
		inputs = append(inputs, layoutInput{text: fmt.Sprintf("Label %d", index)})
		cache.add(inputs[index], TextLayout{})
	}

	// Each run is 500 frames, which each layout's idle frames pass four
	// times.
	allocations := testing.AllocsPerRun(10, func() {
		for range 500 {
			for _, input := range inputs {
				if cache.find(input) == nil {
					t.Fatalf("the layout %q, used every frame, is freed", input.text)
				}
			}
			cache.endFrame()
		}
	})

	if allocations != 0 {
		t.Errorf("500 frames of %d layouts used in each allocate %v times, want none", len(inputs), allocations)
	}
}

// newTestLayoutCache answers an empty cache whose layouts are freed once
// unused for idleFrames frames.
func newTestLayoutCache(idleFrames int) *layoutCache {
	return &layoutCache{layouts: map[layoutInput]*cachedLayout{}, idleFrames: uint64(idleFrames)}
}

// BenchmarkLayoutCacheEndFrame benchmarks the end of a frame of 1,000
// labels, each of a text of its own every frame, so as many layouts are
// freed as are made, reporting the time per label: at more and more idle
// frames, and so more and more layouts held, up to the default 120.
func BenchmarkLayoutCacheEndFrame(b *testing.B) {
	const labelCount = 1000
	for _, idleFrames := range []int{2, 30, 120} {
		b.Run(fmt.Sprintf("idle=%d", idleFrames), func(b *testing.B) {
			cache := newTestLayoutCache(idleFrames)
			nextLabel := 0
			addLabels := func() {
				for range labelCount {
					cache.add(layoutInput{text: fmt.Sprintf("Label %06d", nextLabel)}, TextLayout{})
					nextLabel++
				}
			}
			for range idleFrames + 1 {
				addLabels()
				cache.endFrame()
			}
			b.ReportAllocs()
			for b.Loop() {
				b.StopTimer()
				addLabels()
				b.StartTimer()
				cache.endFrame()
			}
			b.ReportMetric(float64(b.Elapsed().Nanoseconds())/float64(b.N*labelCount), "ns/label")
			b.ReportMetric(float64(len(cache.layouts)), "layouts")
		})
	}
}

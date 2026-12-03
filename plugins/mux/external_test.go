package mux_test

import (
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mux"
)

// A game's update outside mux, which names WriteTimeline and ElevateTimeline
// and tweens and calls back on the writing side, directly and through a
// sequence. Compiling it is the test: Go 1.27's compiler deadlocked importing
// mux for such a package while a method of writeTimeline named the alias.
var _ = func(handle kernel.Write[mux.Timeline[board, boardDepth]], tile mux.Path[board, float32]) {
	var timeline mux.WriteTimeline[board, boardDepth] = mux.ElevateTimeline(handle)
	timeline.Tween(tile, timeline.Now(), 0, 1, time.Second, mux.EasingLinear)
	timeline.Call(timeline.End(tile), func(model *board, _ mux.WriteTimeline[board, boardDepth]) {
		model.Settled = true
	})
	sequence := timeline.MakeSequence(timeline.Now())
	sequence.Call(func(model *board, _ mux.WriteTimeline[board, boardDepth]) {
		model.Settled = false
	})
}

// board is the game's model.
type board struct {
	Tile    float32
	Settled bool
}

// boardDepth is the board's depth, which every mux model declares.
type boardDepth [1]int64

package render

import (
	"fmt"
	"time"
)

// PassTiming is how long the GPU took to run one pass or compute pass of a
// frame timed while Frame.SetPassTimings(true) held: the order of the
// command list it was recorded in, math.MinInt32 for render's own, its
// label, and the time from its beginning to its end.
type PassTiming struct {
	Order    Order
	Label    string
	Duration time.Duration
}

// describe answers t as an inspection's text writes it: its list's order,
// or render's own list, its pass's label and its duration.
func (t PassTiming) describe() string {
	list := fmt.Sprintf("list order %d", t.Order)
	if t.Order == ownOrder {
		list = "render's own list"
	}
	return fmt.Sprintf("%s, pass %q: %v", list, t.Label, t.Duration)
}

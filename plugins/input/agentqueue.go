package input

import (
	"time"

	"github.com/dvoyni/cog/plugins/platform"
)

// agentQueue is the private resource of the input_send calls whose steps are
// still to be folded, in the order they came: queueSend adds each, and
// ProcessInput folds their steps as they fall due and takes out each it
// answers or whose call gave up.
type agentQueue struct {
	calls []agentCall
}

// agentCall is one input_send call in the agentQueue.
type agentCall struct {
	slot sendSlot
	// windows is the window each of the call's steps acts in, as
	// resolveWindows answered them when the call was queued.
	windows []platform.Window
	// nextStep is the index of the first step not yet folded, and due the
	// time from which it is: the zero Time, at once, until a delay sets it.
	nextStep int
	due      time.Time
	// gaveUp is whether the call had given up as the last run looked.
	gaveUp bool
}

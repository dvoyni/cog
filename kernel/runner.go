package kernel

import (
	"sync"
	"sync/atomic"

	"github.com/dvoyni/cog/kernel/container"
)

// runner runs a kernel's jobs once their locks are held: pinned ones on
// the main thread, every other on the kernel's own workers. It also counts
// every job and publication still outstanding, so the kernel can drain: stop
// taking work, and wait out what it has.
//
// Until the kernel is live it holds its pinned jobs back from the main
// thread, which may be the very goroutine running Spawn: a Spawn that fails,
// or that Terminate refuses, runs them itself as it drains, and one that
// succeeds hands them to the main thread as it returns.
type runner struct {
	// kernel owns the runner: its task table is what a job is run through, and
	// its supervisor runs its pinned jobs.
	kernel *Kernel

	// ready is every job whose locks are held, or that locks nothing,
	// waiting for a worker. Pinned jobs go to the Supervisor instead.
	ready container.Queue[uint32]

	// background is every job of a task run in the background whose
	// dependencies have finished, not yet admitted to the lock combiner, so
	// it holds and reserves no lock. A worker that finds ready empty admits
	// the oldest, unless one admitted is still waiting for its locks, which
	// admittedBackgroundCount counts, 0 or 1: a lock held long keeps back one
	// background job, not the lot. One whose locks are held goes to ready.
	background              container.Queue[uint32]
	admittedBackgroundCount atomic.Int32

	// workers is every goroutine running jobs. A worker that finds ready
	// empty counts itself in idle and parks on wake, which has a slot per
	// worker: a job made ready while one is idle puts a token in it, so a
	// worker that parks after the job was pushed still wakes. stop is closed
	// to end them. wake, stop and drained are made by start.
	workers sync.WaitGroup
	idle    atomic.Int32
	wake    chan struct{}
	stop    chan struct{}

	// outstanding counts every job not yet finished and every publication
	// still running. closed is set as the kernel drains, and from then on add
	// answers false; the last outstanding job or publication then puts a
	// token in drained.
	outstanding atomic.Int64
	closed      atomic.Bool
	drained     chan struct{}

	// holdingPinnedJobs is set until the kernel is live, and while it is, a
	// pinned job made ready goes into heldPinnedJobs and puts a token in
	// heldWake, so a drain on Spawn's goroutine runs it. handOverPinnedJobs
	// closes heldPinnedJobs, so a push it refuses goes to the main thread
	// instead and no job is missed; holdingPinnedJobs only spares a live
	// kernel's pinned jobs the queue's lock. newKernel sets holdingPinnedJobs
	// and makes heldWake.
	holdingPinnedJobs atomic.Bool
	heldPinnedJobs    container.Queue[uint32]
	heldWake          chan struct{}
}

// handOverPinnedJobs hands every pinned job held so far to the main thread, and
// every later one as it is made ready.
func (r *runner) handOverPinnedJobs() {
	for _, slot := range r.heldPinnedJobs.Close(nil) {
		r.kernel.supervisor.pushPinned(r.kernel, r.kernel.graph.handle(slot))
	}
	r.holdingPinnedJobs.Store(false)
}

// start starts workerCount workers, which run ready jobs until drain ends
// them.
func (r *runner) start(workerCount int) {
	r.wake = make(chan struct{}, workerCount)
	r.stop = make(chan struct{})
	r.drained = make(chan struct{}, 1)
	for range workerCount {
		r.workers.Go(r.work)
	}
}

// add counts n more outstanding jobs or publications, and answers whether the
// kernel still takes work: false once drain has begun. Each of the n is
// settled once finished, whatever add answered. It counts before it checks,
// so drain never finds nothing outstanding while a publication add let
// through still runs.
func (r *runner) add(n int) bool {
	r.outstanding.Add(int64(n))
	return !r.closed.Load()
}

// settle marks one outstanding job or publication finished, waking drain at
// the last once the kernel is draining.
func (r *runner) settle() {
	if r.outstanding.Add(-1) == 0 && r.closed.Load() {
		select {
		case r.drained <- struct{}{}:
		default: // drain already has a token
		}
	}
}

// makeReady hands on the job in slot, a job of task whose locks are held: to
// the main thread if task is pinned there, otherwise to a worker. A job of a
// task run in the background lets the next be admitted, and wakes a second
// idle worker to admit it.
func (r *runner) makeReady(slot, task uint32) {
	locks := r.kernel.taskLocks[task]
	if locks.pinnedToMainThread {
		if r.holdingPinnedJobs.Load() && r.heldPinnedJobs.Push(slot) {
			select {
			case r.heldWake <- struct{}{}:
			default: // the drain already has a token
			}
			return
		}
		r.kernel.supervisor.pushPinned(r.kernel, r.kernel.graph.handle(slot))
		return
	}
	r.ready.Push(slot)
	r.wakeIdle()
	if locks.inBackground {
		r.admittedBackgroundCount.Store(0)
		if r.background.Len() > 0 {
			r.wakeIdle()
		}
	}
}

// holdInBackground keeps the job in slot, of a task run in the background
// whose dependencies have finished, until a worker admits it.
func (r *runner) holdInBackground(slot uint32) {
	r.background.Push(slot)
	r.wakeIdle()
}

// wakeIdle wakes a worker if one is idle.
func (r *runner) wakeIdle() {
	if r.idle.Load() > 0 {
		select {
		case r.wake <- struct{}{}:
		default: // every worker already has a token
		}
	}
}

// admitBackground admits the oldest background job to the lock combiner,
// unless none waits or one admitted still waits for its locks, and answers
// whether it did.
func (r *runner) admitBackground() bool {
	if !r.admittedBackgroundCount.CompareAndSwap(0, 1) {
		return false
	}
	slot, ok := r.background.Pop()
	if !ok {
		r.admittedBackgroundCount.Store(0)
		return false
	}
	r.kernel.combiner.admit(slot, r.kernel.graph.task(slot))
	return true
}

// runPinned runs pinned job on the calling goroutine, the main thread, and
// finishes it as a worker would. Supervisor.TickMainThread calls it for each
// job the kernel handed over.
func (r *runner) runPinned(job JobHandle) {
	r.run(job.slot)
}

// run runs the job in slot on the calling goroutine, and finishes it.
func (r *runner) run(slot uint32) {
	r.kernel.tasks[r.kernel.graph.task(slot)].runJob(r.kernel, slot)
}

// drain makes add answer false from now on, blocks until every job and
// publication still outstanding has finished, then ends the workers. While
// the runner holds its pinned jobs, drain runs on Spawn's goroutine, and runs
// them there as they are made ready.
//
// A token in drained only says the count was 0 at some moment, not that it
// still is: a settle that brings it to 0 before closed is set may read
// closed only after a publication add let through has counted itself, and
// put its token in while that publication runs. So drain looks at the count
// again after each token, and waits on while anything is outstanding. A count
// of 0 seen after closed was set is final for what add let through, since
// each settle follows its own add, and every add let through counted itself
// before closed was set.
func (r *runner) drain() {
	r.closed.Store(true)
	for r.outstanding.Load() != 0 {
		r.awaitDrained()
	}
	close(r.stop)
	r.workers.Wait()
}

// awaitDrained blocks until drain's token, running the held pinned jobs as
// they are made ready. Once the runner no longer holds them, nothing wakes it
// but the token.
func (r *runner) awaitDrained() {
	for {
		select {
		case <-r.drained:
			return
		case <-r.heldWake:
			// On Spawn's goroutine, finishing each as a worker would.
			for _, slot := range r.heldPinnedJobs.Drain(nil) {
				r.run(slot)
			}
		}
	}
}

// work is one worker: it runs ready jobs until stop is closed, a background
// job only when no other is ready, parking on wake while there is none.
func (r *runner) work() {
	for {
		if slot, ok := r.ready.Pop(); ok {
			r.run(slot)
			continue
		}
		if r.admitBackground() {
			continue
		}
		// Counted idle before looking again, so a job pushed in between, or
		// a background job made admissible, is either seen here or wakes
		// this worker.
		r.idle.Add(1)
		if r.ready.Len() == 0 && (r.admittedBackgroundCount.Load() != 0 || r.background.Len() == 0) {
			select {
			case <-r.wake:
			case <-r.stop:
				return
			}
		}
		r.idle.Add(-1)
	}
}

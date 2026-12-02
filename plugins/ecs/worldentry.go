package ecs

import (
	"context"
	"reflect"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// worldEntry is one world of the list, as a capability's body reaches it
// without its type.
type worldEntry struct {
	// name is the short name of the world's ID type, "Game" for type Game
	// [2]uint64, and qualifiedName that name after its package's path, which
	// tells apart two world types of one name.
	name          string
	qualifiedName string
	// publishCall publishes call as the world's private event, whose handler
	// schedules the task of the capability called, and answers the job the
	// handler returned.
	publishCall func(k *kernel.Kernel, call worldCall) kernel.JobHandle
}

// registerWorldCalls registers, in configurator, world W's tasks answering an
// agent's capabilities, each holding W's barrier, and the handler of W's
// worldCallEvent that schedules them, and answers W's entry in the list.
func registerWorldCalls[W WorldID](configurator *kernel.Configurator) worldEntry {
	tasks := worldCallTasks[W]{
		census:  configurator.RegisterTask1(answerCensus[W]),
		entity:  configurator.RegisterTask1(answerEntity[W]),
		query:   configurator.RegisterTask1(answerQuery[W]),
		spawn:   configurator.RegisterTask1(answerSpawn[W]),
		despawn: configurator.RegisterTask1(answerDespawn[W]),
		update:  configurator.RegisterTask1(answerUpdate[W]),
	}
	configurator.Subscribe(tasks.schedule)
	t := reflect.TypeFor[W]()
	return worldEntry{
		name:          t.Name(),
		qualifiedName: t.PkgPath() + "." + t.Name(),
		publishCall: func(k *kernel.Kernel, call worldCall) kernel.JobHandle {
			_, done := k.Publish(worldCallEvent[W]{call: call})
			return done
		},
	}
}

// call publishes call to the world and waits for the answer of slot, the slot
// call carries, under ctx: once the job serving it has ended unanswered, its
// body having panicked or the kernel stopping, it answers
// capability.ErrUnanswered, and once ctx has ended, context.Cause(ctx).
func (e worldEntry) call[Req, Resp any](ctx context.Context, k *kernel.Kernel, call worldCall, slot capability.Slot[Req, Resp]) (Resp, error) {
	signal := kernel.NewSignal()
	k.Notify(signal, e.publishCall(k, call))
	select {
	case <-signal.C():
		// The job has ended: it answered the slot before it did, or never will.
		ended, cancel := context.WithCancelCause(ctx)
		cancel(capability.ErrUnanswered)
		return slot.Wait(ended)
	case <-ctx.Done():
		return slot.Wait(ctx)
	}
}

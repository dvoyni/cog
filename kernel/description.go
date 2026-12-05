package kernel

import (
	"fmt"
	"reflect"
	"runtime"
	"strings"
)

// Description is what a kernel tells of its own composition, as
// Kernel.Describe answers it: its plugins, resources, sockets, tasks and
// events, each part in the order it was registered, and the contention
// between its tasks. The kernel records it as
// plugins register in Init, and it no longer changes from Start on.
//
// It does not tell which tasks a handler schedules: that is code, not a
// declaration, so a handler that seems to schedule nothing may schedule much.
//
// Types are reflect.Types, which String names by TypeName; tasks and handlers
// are named from their function, as the compiler names it with the import
// path cut to the package's name: input.processEvents, or a closure's
// ui.(*Plugin[...]).Init.func3.
type Description struct {
	// Plugins are the kernel's plugins, in the order given to Spawn.
	Plugins []PluginName
	// Resources are the kernel's resources, in the order initialized.
	Resources []ResourceDescription
	// Sockets are the kernel's sockets, in the order declared.
	Sockets []SocketDescription
	// Tasks are the kernel's tasks, in the order registered.
	Tasks []TaskDescription
	// Events are the events subscribed to, in the order first subscribed.
	Events []EventDescription
	// Contention is which of the Tasks can never run at the same time.
	Contention ContentionDescription
}

// ResourceDescription is one resource of a Description.
type ResourceDescription struct {
	Type reflect.Type
	// Plugin initialized the resource.
	Plugin PluginName
}

// SocketDescription is one socket of a Description.
type SocketDescription struct {
	Type reflect.Type
	// Declarer is the plugin that declared the socket.
	Declarer PluginName
	// Exclusive is set for a socket taking one binding, from
	// DeclareExclusiveSocket, and Optional for one that may have none.
	Exclusive, Optional bool
	// Binders are the plugins binding the socket, one per binding, in plugin
	// order, and Wrappers those wrapping it, one per wrap.
	Binders, Wrappers []PluginName
	// Overrider is the plugin whose OverrideSocket replaced the Binders'
	// bindings, or filled the socket when there are none, and whose value
	// the declarer gets; it is empty when no plugin overrode the socket.
	Overrider PluginName
}

// TaskDescription is one task of a Description.
type TaskDescription struct {
	// Name is the task's function: the function RegisterTask0 to
	// RegisterTask8 took, or the constructor RegisterTask took.
	Name string
	// Plugin registered the task.
	Plugin PluginName
	// Reads and Writes are the resources the task locks, in the order
	// initialized, with the locks of the tasks it uses and of its Parameters
	// folded in. A resource written is not among those read.
	Reads, Writes []reflect.Type
	// PinnedToMainThread is set for a task whose jobs run on the main thread.
	PinnedToMainThread bool
	// InBackground is set for a task run in the background, whose jobs a
	// worker takes only when no other job is ready.
	InBackground bool
}

// EventDescription is one event of a Description.
type EventDescription struct {
	Type reflect.Type
	// Handlers are the event's handlers, in the order they run.
	Handlers []HandlerDescription
	// Orders are the OrderSubscriptions declarations of the event, in the
	// order declared.
	Orders []SubscriptionOrder
}

// HandlerDescription is one handler of an EventDescription.
type HandlerDescription struct {
	// Name is the handler's SubscriptionFunc.
	Name string
	// Plugin subscribed the handler.
	Plugin PluginName
}

// SubscriptionOrder is one OrderSubscriptions declaration of an
// EventDescription: the handler at Before in its Handlers runs before the
// handler at After.
type SubscriptionOrder struct {
	Before, After int
}

// String writes d as text, every part under a heading saying what its lines
// hold, a part with nothing in it as none, and closing with what d does not
// tell.
func (d Description) String() string {
	var text strings.Builder
	text.WriteString("plugins, in the order given to Spawn:\n")
	for _, plugin := range d.Plugins {
		fmt.Fprintf(&text, "  %s\n", plugin)
	}
	writeNoneIfEmpty(&text, len(d.Plugins))

	text.WriteString("resources, each with the plugin that initialized it:\n")
	for _, resource := range d.Resources {
		fmt.Fprintf(&text, "  %s (%s)\n", TypeName(resource.Type), resource.Plugin)
	}
	writeNoneIfEmpty(&text, len(d.Resources))

	text.WriteString("sockets, each with the plugin that declared it:\n")
	for _, socket := range d.Sockets {
		bindingLimit := "any number of bindings"
		if socket.Exclusive {
			bindingLimit = "exclusive"
		}
		requirement := "required"
		if socket.Optional {
			requirement = "optional"
		}
		fmt.Fprintf(&text, "  %s (%s): %s, %s, bound by %s", TypeName(socket.Type), socket.Declarer, bindingLimit, requirement, joinPluginNames(socket.Binders))
		if socket.Overrider != "" {
			fmt.Fprintf(&text, ", overridden by %s", socket.Overrider)
		}
		if len(socket.Wrappers) > 0 {
			fmt.Fprintf(&text, ", wrapped by %s", joinPluginNames(socket.Wrappers))
		}
		text.WriteString("\n")
	}
	writeNoneIfEmpty(&text, len(d.Sockets))

	text.WriteString("tasks, each with the plugin that registered it and its locks, those of the tasks it uses and of its parameters folded in:\n")
	for _, task := range d.Tasks {
		var locks []string
		if len(task.Reads) > 0 {
			locks = append(locks, "reads "+joinTypeNames(task.Reads))
		}
		if len(task.Writes) > 0 {
			locks = append(locks, "writes "+joinTypeNames(task.Writes))
		}
		if len(locks) == 0 {
			locks = append(locks, "locks nothing")
		}
		if task.PinnedToMainThread {
			locks = append(locks, "pinned to the main thread")
		}
		if task.InBackground {
			locks = append(locks, "run in the background")
		}
		fmt.Fprintf(&text, "  %s (%s): %s\n", task.Name, task.Plugin, strings.Join(locks, ", "))
	}
	writeNoneIfEmpty(&text, len(d.Tasks))

	text.WriteString("events, each with its handlers in the order they run, each with the plugin that subscribed it:\n")
	for _, event := range d.Events {
		fmt.Fprintf(&text, "  %s\n", TypeName(event.Type))
		for _, handler := range event.Handlers {
			fmt.Fprintf(&text, "    %s (%s)\n", handler.Name, handler.Plugin)
		}
		for _, order := range event.Orders {
			fmt.Fprintf(&text, "    ordered: %s before %s\n", event.Handlers[order.Before].Name, event.Handlers[order.After].Name)
		}
	}
	writeNoneIfEmpty(&text, len(d.Events))

	d.Contention.write(&text, d.Tasks)

	text.WriteString("Which tasks a handler schedules is not told: that is code, not a declaration, so a handler may schedule any task.\n")
	return text.String()
}

// writeNoneIfEmpty writes a part's none line when it has no entries.
func writeNoneIfEmpty(text *strings.Builder, entryCount int) {
	if entryCount == 0 {
		text.WriteString("  none\n")
	}
}

// joinPluginNames writes plugins as a list, none when there are none.
func joinPluginNames(plugins []PluginName) string {
	if len(plugins) == 0 {
		return "none"
	}
	names := make([]string, len(plugins))
	for i, plugin := range plugins {
		names[i] = string(plugin)
	}
	return strings.Join(names, ", ")
}

// joinTypeNames writes types as a list, each named by TypeName.
func joinTypeNames(types []reflect.Type) string {
	names := make([]string, len(types))
	for i, t := range types {
		names[i] = TypeName(t)
	}
	return strings.Join(names, ", ")
}

// listLockedResources answers the type of every one of resources mask locks,
// its bits indexing resources, in the order initialized, or nil when it locks
// none.
func listLockedResources(mask []uint64, resources []ResourceDescription) []reflect.Type {
	var types []reflect.Type
	for index, resource := range resources {
		if word, bit := maskPosition(index); word < len(mask) && mask[word]&bit != 0 {
			types = append(types, resource.Type)
		}
	}
	return types
}

// nameFunction names function, a func value, as a description does: the name
// the compiler gives it with its import path cut to the package's name. A
// function's own name holds no slash, a generic one's type arguments reading
// [...], so the path ends at the last slash.
func nameFunction(function any) string {
	name := runtime.FuncForPC(reflect.ValueOf(function).Pointer()).Name()
	return name[strings.LastIndexByte(name, '/')+1:]
}

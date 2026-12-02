package kernel

import (
	"fmt"
	"reflect"
)

// dispatcher holds the handlers of one event type E, in subscription order
// until sortHandlers sorts them, and runs them in that order on every publication.
type dispatcher[E any] struct {
	handlers []SubscriptionFunc[E]
	// handlerDescriptions describe handlers, in the same order.
	handlerDescriptions []HandlerDescription
	// orders are the OrderSubscriptions declarations, as handler indexes:
	// orders[i].Before runs before orders[i].After.
	orders []SubscriptionOrder
}

// publish runs every handler in order on ex, each receiving the event and out
// dependency the one before returned, the first receiving event and in, and
// answers what the last returned.
func (d *dispatcher[E]) publish(kernel *Kernel, ex *Executor, in JobHandle, event E) (E, JobHandle) {
	for _, handler := range d.handlers {
		event, in = handler(kernel, ex, in, event)
	}
	return event, in
}

// eventDispatcher is what every dispatcher shares, so that init sorts each
// event's handlers without knowing its type.
type eventDispatcher interface {
	sortHandlers()
	describe() EventDescription
}

// sortHandlers sorts handlers, and their descriptions alike, to satisfy every
// declaration in orders, keeping subscription order wherever none decides,
// and panics on a cycle. orders then name handlers by their sorted indexes.
func (d *dispatcher[E]) sortHandlers() {
	count := len(d.handlers)
	// waiting counts, per handler, the handlers still to run before it.
	waiting := make([]int, count)
	followers := make([][]int, count)
	for _, order := range d.orders {
		followers[order.Before] = append(followers[order.Before], order.After)
		waiting[order.After]++
	}
	sorted := make([]SubscriptionFunc[E], 0, count)
	sortedDescriptions := make([]HandlerDescription, 0, count)
	// positions holds, per handler, its index once sorted, -1 until placed.
	positions := make([]int, count)
	for i := range positions {
		positions[i] = -1
	}
	for len(sorted) < count {
		next := -1
		for i := range count {
			if positions[i] < 0 && waiting[i] == 0 {
				next = i
				break
			}
		}
		if next < 0 {
			panic(fmt.Sprintf("kernel: the handlers of %v are ordered in a cycle", reflect.TypeFor[E]()))
		}
		positions[next] = len(sorted)
		sorted = append(sorted, d.handlers[next])
		sortedDescriptions = append(sortedDescriptions, d.handlerDescriptions[next])
		for _, after := range followers[next] {
			waiting[after]--
		}
	}
	for i, order := range d.orders {
		d.orders[i] = SubscriptionOrder{Before: positions[order.Before], After: positions[order.After]}
	}
	d.handlers = sorted
	d.handlerDescriptions = sortedDescriptions
}

// describe answers E's description: its handlers and their orders.
func (d *dispatcher[E]) describe() EventDescription {
	return EventDescription{Type: reflect.TypeFor[E](), Handlers: d.handlerDescriptions, Orders: d.orders}
}

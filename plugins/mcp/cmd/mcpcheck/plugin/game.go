package plugin

// Game is the check's ecs world, which ecs_world names Game: it holds the
// counters.
type Game [1]uint64

// CounterName is the name Counter is registered under, by which the ecs tools
// name it.
const CounterName = "counter"

// Counter is the component of a counter, which the window shows and each update
// counts up by one.
type Counter struct {
	// Value is the count, which the ecs tools read and write as Value.
	Value int
}

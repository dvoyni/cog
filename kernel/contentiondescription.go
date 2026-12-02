package kernel

import (
	"cmp"
	"fmt"
	"math/bits"
	"reflect"
	"slices"
	"strings"
)

// listedTaskPairLimit is how many contending task pairs a
// ContentionDescription lists; it counts the rest.
const listedTaskPairLimit = 10

// ContentionDescription is the contention of a Description: which of its
// tasks can never run at the same time. Two tasks contend when one writes a
// resource the other reads or writes, so their jobs never overlap. That is how
// shared state works, not a defect: it is read to find what serialises.
//
// It tells the static fact, from the tasks' lock sets alone: which tasks run
// together depends on what is scheduled.
type ContentionDescription struct {
	// Contended is set when some task pair contends.
	Contended bool
	// Resources are the resources some task pair contends on, the one the
	// most pairs contend on first, ties in the order initialized.
	Resources []ResourceContention
	// TaskPairs are the ten contending task pairs sharing the most
	// resources, the most first, ties in the order the tasks registered.
	TaskPairs []TaskPairContention
	// OmittedTaskPairCount counts the contending task pairs past TaskPairs.
	OmittedTaskPairCount int
}

// makeContentionDescription answers the contention of tasks, each one's lock
// masks, whose bits index resources.
func makeContentionDescription(tasks []*taskLocks, resources []ResourceDescription) ContentionDescription {
	var contention ContentionDescription
	for index, resource := range resources {
		word, bit := maskPosition(index)
		entry := ResourceContention{Type: resource.Type}
		for task, locks := range tasks {
			if word >= len(locks.writes) {
				continue
			}
			if locks.writes[word]&bit != 0 {
				entry.Writers = append(entry.Writers, task)
			} else if locks.reads[word]&bit != 0 {
				entry.ReaderCount++
			}
		}
		writerCount := len(entry.Writers)
		entry.PairCount = writerCount*(writerCount-1)/2 + writerCount*entry.ReaderCount
		if entry.PairCount > 0 {
			contention.Resources = append(contention.Resources, entry)
		}
	}
	slices.SortStableFunc(contention.Resources, func(a, b ResourceContention) int {
		return cmp.Compare(b.PairCount, a.PairCount)
	})

	var pairs []contendingTaskPair
	var mask []uint64
	for first, firstLocks := range tasks {
		for second := first + 1; second < len(tasks); second++ {
			mask = appendContendedMask(mask[:0], firstLocks, tasks[second])
			resourceCount := 0
			for _, word := range mask {
				resourceCount += bits.OnesCount64(word)
			}
			if resourceCount > 0 {
				pairs = append(pairs, contendingTaskPair{first: first, second: second, resourceCount: resourceCount})
			}
		}
	}
	slices.SortStableFunc(pairs, func(a, b contendingTaskPair) int {
		return cmp.Compare(b.resourceCount, a.resourceCount)
	})
	listedCount := min(len(pairs), listedTaskPairLimit)
	for _, pair := range pairs[:listedCount] {
		contendedMask := appendContendedMask(nil, tasks[pair.first], tasks[pair.second])
		contention.TaskPairs = append(contention.TaskPairs, TaskPairContention{First: pair.first, Second: pair.second, Resources: listLockedResources(contendedMask, resources)})
	}
	contention.OmittedTaskPairCount = len(pairs) - listedCount
	contention.Contended = len(pairs) > 0
	return contention
}

// write writes c as text into text, naming its tasks from tasks.
func (c ContentionDescription) write(text *strings.Builder, tasks []TaskDescription) {
	text.WriteString("contention, the tasks that never run at the same time because one writes a resource the other reads or writes, which is how shared state works and not a defect:\n")
	if !c.Contended {
		text.WriteString("  none\n")
		return
	}
	text.WriteString("  resources, the one the most task pairs contend on first, each with the tasks writing it and how many read it:\n")
	for _, resource := range c.Resources {
		writers := make([]string, len(resource.Writers))
		for i, writer := range resource.Writers {
			writers[i] = tasks[writer].Name
		}
		fmt.Fprintf(text, "    %s: %s, written by %s, read by %s\n", TypeName(resource.Type), countNoun(resource.PairCount, "pair"), strings.Join(writers, ", "), countNoun(resource.ReaderCount, "task"))
	}
	text.WriteString("  task pairs, the pair sharing the most resources first, each with the resources it contends on:\n")
	for _, pair := range c.TaskPairs {
		fmt.Fprintf(text, "    %s and %s: %s\n", tasks[pair.First].Name, tasks[pair.Second].Name, joinTypeNames(pair.Resources))
	}
	if c.OmittedTaskPairCount > 0 {
		fmt.Fprintf(text, "    and %s not listed\n", countNoun(c.OmittedTaskPairCount, "pair"))
	}
}

// ResourceContention is one resource of a ContentionDescription.
type ResourceContention struct {
	Type reflect.Type
	// PairCount counts the task pairs contending on the resource: every two
	// of its writers, and every writer with every reader.
	PairCount int
	// Writers are the tasks writing the resource, each an index in the
	// Description's Tasks.
	Writers []int
	// ReaderCount counts the tasks reading the resource.
	ReaderCount int
}

// TaskPairContention is one contending task pair of a ContentionDescription:
// the tasks at First and Second in the Description's Tasks, First the one
// registered earlier, and the resources they contend on, in the order
// initialized.
type TaskPairContention struct {
	First, Second int
	Resources     []reflect.Type
}

// appendContendedMask appends to mask the lock mask of the resources the
// tasks of first and second contend on: those one writes and the other reads
// or writes.
func appendContendedMask(mask []uint64, first, second *taskLocks) []uint64 {
	for word := range min(len(first.writes), len(second.writes)) {
		mask = append(mask, first.writes[word]&(second.reads[word]|second.writes[word])|first.reads[word]&second.writes[word])
	}
	return mask
}

// countNoun writes count of noun, plural unless count is one.
func countNoun(count int, noun string) string {
	if count == 1 {
		return "1 " + noun
	}
	return fmt.Sprintf("%d %ss", count, noun)
}

// contendingTaskPair is a contending task pair while a ContentionDescription
// is made: the tasks at first and second, and how many resources they contend
// on.
type contendingTaskPair struct {
	first, second, resourceCount int
}

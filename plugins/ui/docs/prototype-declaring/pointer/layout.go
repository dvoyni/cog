package pointer

import (
	"fmt"
	"strings"
)

// Slots prints, for every element with children, where in the buffer they lie.
func (f *Frame) Slots() string {
	slot := func(e *Element) int {
		for index := range f.elements {
			if &f.elements[index] == e {
				return index
			}
		}
		return -1
	}
	var out strings.Builder
	var walk func(e *Element)
	walk = func(e *Element) {
		if e.firstChild == nil {
			return
		}
		fmt.Fprintf(&out, "%s:%d in slot %d, children in slots", e.kind, e.id.Index, slot(e))
		for child := e.firstChild; child != nil; child = child.nextSibling {
			fmt.Fprintf(&out, " %d", slot(child))
		}
		out.WriteByte('\n')
		for child := e.firstChild; child != nil; child = child.nextSibling {
			walk(child)
		}
	}
	for _, root := range f.roots {
		walk(root)
	}
	return out.String()
}

// Compact copies the tree breadth first into a second buffer, which puts the
// children of every element side by side, and answers its first root.
func (f *Frame) Compact() *Element {
	f.compact = f.compact[:0]
	for _, root := range f.roots {
		f.compact = append(f.compact, *root)
	}
	for index := 0; index < len(f.compact); index++ {
		e := &f.compact[index]
		var previous *Element
		for child := e.firstChild; child != nil; child = child.nextSibling {
			f.compact = append(f.compact, *child)
			copied := &f.compact[len(f.compact)-1]
			if previous == nil {
				e.firstChild = copied
			} else {
				previous.nextSibling = copied
			}
			previous = copied
		}
		e.lastChild = previous
	}
	return &f.compact[0]
}

// Root answers the first root as it was declared.
func (f *Frame) Root() *Element { return f.roots[0] }

// Measure stands for the bottom-up sizing pass: it reads a few properties spread
// over each element and its children's results.
func Measure(e *Element) float32 {
	sum := e.Measured() + 1
	for child := e.firstChild; child != nil; child = child.nextSibling {
		sum += Measure(child)
	}
	e.measured = sum
	return sum
}

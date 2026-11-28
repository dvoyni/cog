// Package chain keeps v1's meaning, every call answering a new value and none
// changing an old one, without copying the properties: an Element names the
// last of a chain of small records the Frame holds, and a call appends one.
// Adding a root folds the chains into elements. PROTOTYPE (cog#978): throwaway.
package chain

import (
	"strings"

	"declaring/common"
)

type op uint8

const (
	opDeclare op = iota
	opChild
	opVisual
	opID
	opPadding
	opGap
	opMaxWidth
	opChildrenAlignment
	opLayer
	opIgnoreLayout
	opIgnoreClip
)

var kinds = [...]string{"", "row", "column", "overlay", "spacer", "button"}

const (
	kindLeaf = iota
	kindRow
	kindColumn
	kindOverlay
	kindSpacer
	kindButton
)

type record struct {
	previous int32
	argument int32
	value    float32
	op       op
}

// Element is an immutable value. The zero Element is no element, and a
// container skips it.
type Element struct {
	frame *Frame
	head  int32
}

type node struct {
	common.Props
	kind                    string
	id                      common.ID
	visual                  common.Visual
	firstChild, nextSibling int32
}

type Frame struct {
	records []record
	ids     []common.ID
	visuals []common.Visual
	nodes   []node
	roots   []int32
	replay  []int32
	arenas  common.Arenas
}

// Add folds root's chain, and its children's, into the frame's elements.
func (f *Frame) Add(root Element) { f.roots = append(f.roots, f.fold(root.head)) }

func (f *Frame) Reset() {
	f.records = f.records[:0]
	f.ids = f.ids[:0]
	f.visuals = f.visuals[:0]
	f.nodes = f.nodes[:0]
	f.roots = f.roots[:0]
	f.arenas.Reset()
}

func (f *Frame) Row(children ...Element) Element { return f.declare(kindRow).Children(children...) }
func (f *Frame) Column(children ...Element) Element {
	return f.declare(kindColumn).Children(children...)
}
func (f *Frame) Spacer() Element { return f.declare(kindSpacer) }

func (f *Frame) Overlay(children ...Element) Element {
	return f.declare(kindOverlay).Children(children...)
}

func (f *Frame) Button(id common.ID, children ...Element) Element {
	return f.declare(kindButton).ID(id).Children(children...)
}

func (f *Frame) Image(params common.ImageParams) Element {
	return f.Visual(common.Image{}, params)
}

func (f *Frame) Label(params common.LabelParams) Element {
	return f.Visual(common.Label{}, params)
}

func (f *Frame) Visual[P any](visual common.ParamVisual[P], params P) Element {
	return f.declare(kindLeaf).Visual(visual, params)
}

func (e Element) Visual[P any](visual common.ParamVisual[P], params P) Element {
	f := e.frame
	f.visuals = append(f.visuals, f.arenas.Put(common.Bound[P]{Visual: visual, Params: params}))
	return e.push(record{op: opVisual, argument: int32(len(f.visuals) - 1)})
}

// Children answers e with children after the ones it has.
func (e Element) Children(children ...Element) Element {
	for _, child := range children {
		if child.frame != nil {
			e = e.push(record{op: opChild, argument: child.head})
		}
	}
	return e
}

func (e Element) ID(id common.ID) Element {
	f := e.frame
	f.ids = append(f.ids, id)
	return e.push(record{op: opID, argument: int32(len(f.ids) - 1)})
}

func (e Element) Padding(value float32) Element { return e.push(record{op: opPadding, value: value}) }
func (e Element) Gap(value float32) Element     { return e.push(record{op: opGap, value: value}) }
func (e Element) MaxWidth(value float32) Element {
	return e.push(record{op: opMaxWidth, value: value})
}
func (e Element) Layer(value int) Element { return e.push(record{op: opLayer, argument: int32(value)}) }
func (e Element) IgnoreLayout() Element   { return e.push(record{op: opIgnoreLayout}) }
func (e Element) IgnoreClip() Element     { return e.push(record{op: opIgnoreClip}) }

func (e Element) ChildrenAlignment(value common.Alignment) Element {
	return e.push(record{op: opChildrenAlignment, argument: int32(value)})
}

// Dump prints the declared tree.
func (f *Frame) Dump() string {
	var out strings.Builder
	var walk func(index int32, depth int)
	walk = func(index int32, depth int) {
		n := &f.nodes[index]
		common.Line(&out, depth, n.kind, n.id, &n.Props, n.visual)
		for child := n.firstChild; child >= 0; child = f.nodes[child].nextSibling {
			walk(child, depth+1)
		}
	}
	for _, root := range f.roots {
		walk(root, 0)
	}
	return out.String()
}

// Records answers how many records the frame holds.
func (f *Frame) Records() int { return len(f.records) }

func (f *Frame) declare(kind int32) Element {
	f.records = append(f.records, record{previous: -1, op: opDeclare, argument: kind})
	return Element{frame: f, head: int32(len(f.records) - 1)}
}

// fold makes an element of the chain ending at head. The chain links newest to
// oldest, so it is stacked first and replayed in the order of the calls.
func (f *Frame) fold(head int32) int32 {
	index := int32(len(f.nodes))
	f.nodes = append(f.nodes, node{firstChild: -1, nextSibling: -1})
	mark := len(f.replay)
	for at := head; at >= 0; at = f.records[at].previous {
		f.replay = append(f.replay, at)
	}
	last := int32(-1)
	for position := len(f.replay) - 1; position >= mark; position-- {
		r := f.records[f.replay[position]]
		if r.op == opChild {
			child := f.fold(r.argument)
			if last < 0 {
				f.nodes[index].firstChild = child
			} else {
				f.nodes[last].nextSibling = child
			}
			last = child
			continue
		}
		n := &f.nodes[index]
		switch r.op {
		case opDeclare:
			n.kind = kinds[r.argument]
		case opVisual:
			n.visual = f.visuals[r.argument]
		case opID:
			n.id = f.ids[r.argument]
		case opPadding:
			n.SetPadding(r.value)
		case opGap:
			n.SetGap(r.value)
		case opMaxWidth:
			n.SetMaxWidth(r.value)
		case opChildrenAlignment:
			n.SetChildrenAlignment(common.Alignment(r.argument))
		case opLayer:
			n.SetLayer(int(r.argument))
		case opIgnoreLayout:
			n.SetIgnoreLayout()
		case opIgnoreClip:
			n.SetIgnoreClip()
		}
	}
	f.replay = f.replay[:mark]
	return index
}

func (e Element) push(r record) Element {
	r.previous = e.head
	f := e.frame
	f.records = append(f.records, r)
	return Element{frame: f, head: int32(len(f.records) - 1)}
}

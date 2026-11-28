// Package checked is the pointer shape behind a small value: elements lie whole in
// chunks that never move and are linked by pointer, and the caller holds the
// pointer with the number of the frame it was made in, so an element of an earlier
// frame is refused. I is the game's own ID type, kept by value. This is the shape
// chosen. PROTOTYPE (cog#978): throwaway.
package checked

import (
	"strings"

	"declaring/common"
)

const chunkLength = 256

// Element names one element of the frame being declared. The zero Element is no
// element, and a container skips it.
type Element[I comparable] struct {
	node  *node[I]
	frame uint32
}

type node[I comparable] struct {
	common.Props
	kind                               string
	id                                 I
	named                              bool
	visual                             common.Visual
	owner                              *Frame[I]
	firstChild, lastChild, nextSibling *node[I]
	parented                           bool
}

type Frame[I comparable] struct {
	chunks []*[chunkLength]node[I]
	used   int
	number uint32
	roots  []*node[I]
	arenas common.Arenas
}

// New takes the next element, adding a chunk when the ones there are, are full.
func (f *Frame[I]) New() Element[I] {
	chunk, at := f.used/chunkLength, f.used%chunkLength
	if chunk == len(f.chunks) {
		f.chunks = append(f.chunks, new([chunkLength]node[I]))
	}
	f.used++
	n := &f.chunks[chunk][at]
	*n = node[I]{owner: f}
	return Element[I]{node: n, frame: f.number}
}

func (f *Frame[I]) Add(root Element[I]) { f.roots = append(f.roots, root.live()) }

func (f *Frame[I]) Reset() {
	f.number++
	f.used = 0
	f.roots = f.roots[:0]
	f.arenas.Reset()
}

func (f *Frame[I]) Row(children ...Element[I]) Element[I] {
	return f.declare("row").Children(children...)
}
func (f *Frame[I]) Column(children ...Element[I]) Element[I] {
	return f.declare("column").Children(children...)
}
func (f *Frame[I]) Overlay(children ...Element[I]) Element[I] {
	return f.declare("overlay").Children(children...)
}
func (f *Frame[I]) Spacer() Element[I] { return f.declare("spacer") }

func (f *Frame[I]) Button(id I, children ...Element[I]) Element[I] {
	e := f.declare("button").Children(children...)
	e.node.id, e.node.named = id, true
	return e
}

func (f *Frame[I]) Image(params common.ImageParams) Element[I] {
	return f.Visual(common.Image{}, params)
}

func (f *Frame[I]) Label(params common.LabelParams) Element[I] {
	return f.Visual(common.Label{}, params)
}

func (f *Frame[I]) Visual[P any](visual common.ParamVisual[P], params P) Element[I] {
	return f.New().Visual(visual, params)
}

func (e Element[I]) Visual[P any](visual common.ParamVisual[P], params P) Element[I] {
	n := e.live()
	n.visual = n.owner.arenas.Put(common.Bound[P]{Visual: visual, Params: params})
	return e
}

// Children makes children e's, after the ones it has.
func (e Element[I]) Children(children ...Element[I]) Element[I] {
	parent := e.live()
	for _, each := range children {
		if each.node == nil {
			continue
		}
		child := each.live()
		if child.parented {
			panic("checked: an element was given a second parent")
		}
		child.parented = true
		if parent.lastChild == nil {
			parent.firstChild = child
		} else {
			parent.lastChild.nextSibling = child
		}
		parent.lastChild = child
	}
	return e
}

func (e Element[I]) Padding(value float32) Element[I]  { e.live().SetPadding(value); return e }
func (e Element[I]) Gap(value float32) Element[I]      { e.live().SetGap(value); return e }
func (e Element[I]) MaxWidth(value float32) Element[I] { e.live().SetMaxWidth(value); return e }
func (e Element[I]) Layer(value int) Element[I]        { e.live().SetLayer(value); return e }
func (e Element[I]) IgnoreLayout() Element[I]          { e.live().SetIgnoreLayout(); return e }
func (e Element[I]) IgnoreClip() Element[I]            { e.live().SetIgnoreClip(); return e }

func (e Element[I]) ChildrenAlignment(value common.Alignment) Element[I] {
	e.live().SetChildrenAlignment(value)
	return e
}

// Dump prints the declared tree.
func (f *Frame[I]) Dump() string {
	var out strings.Builder
	var walk func(n *node[I], depth int)
	walk = func(n *node[I], depth int) {
		var id common.ID
		if n.named {
			id, _ = any(n.id).(common.ID)
		}
		common.Line(&out, depth, n.kind, id, &n.Props, n.visual)
		for child := n.firstChild; child != nil; child = child.nextSibling {
			walk(child, depth+1)
		}
	}
	for _, root := range f.roots {
		walk(root, 0)
	}
	return out.String()
}

func (f *Frame[I]) declare(kind string) Element[I] {
	e := f.New()
	e.node.kind = kind
	return e
}

// live answers e's element, refusing one of an earlier frame.
func (e Element[I]) live() *node[I] {
	if e.frame != e.node.owner.number {
		panic("checked: an element of an earlier frame was used")
	}
	return e.node
}

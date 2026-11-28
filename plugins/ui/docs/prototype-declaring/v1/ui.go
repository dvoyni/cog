// Package v1 is the baseline: v1's call shape, as it is. Package functions, a
// value Element, variadic children it keeps, and a visual boxed into an
// interface. PROTOTYPE (cog#978): throwaway.
package v1

import (
	"strings"

	"declaring/common"
)

type Element struct {
	common.Props
	kind     string
	id       common.ID
	visual   common.Visual
	children []Element
}

type Frame struct{ roots []Element }

func (f *Frame) Add(root Element) { f.roots = append(f.roots, root) }
func (f *Frame) Reset()           { f.roots = f.roots[:0] }

func Row(children ...Element) Element     { return Element{kind: "row", children: children} }
func Column(children ...Element) Element  { return Element{kind: "column", children: children} }
func Overlay(children ...Element) Element { return Element{kind: "overlay", children: children} }
func Spacer() Element                     { return Element{kind: "spacer"} }

func Button(id common.ID, children ...Element) Element {
	return Element{kind: "button", id: id, children: children}
}

func Image(params common.ImageParams) Element {
	return Element{}.Visual(common.Image{}, params)
}

func Label(params common.LabelParams) Element {
	return Element{}.Visual(common.Label{}, params)
}

func (e Element) Visual[P any](visual common.ParamVisual[P], params P) Element {
	e.visual = common.Bound[P]{Visual: visual, Params: params}
	return e
}

func (e Element) Children(children ...Element) Element {
	e.children = append(e.children[:len(e.children):len(e.children)], children...)
	return e
}

func (e Element) Padding(value float32) Element  { e.SetPadding(value); return e }
func (e Element) Gap(value float32) Element      { e.SetGap(value); return e }
func (e Element) MaxWidth(value float32) Element { e.SetMaxWidth(value); return e }
func (e Element) Layer(value int) Element        { e.SetLayer(value); return e }
func (e Element) IgnoreLayout() Element          { e.SetIgnoreLayout(); return e }
func (e Element) IgnoreClip() Element            { e.SetIgnoreClip(); return e }

func (e Element) ChildrenAlignment(value common.Alignment) Element {
	e.SetChildrenAlignment(value)
	return e
}

// Dump prints the declared tree.
func (f *Frame) Dump() string {
	var out strings.Builder
	var walk func(e *Element, depth int)
	walk = func(e *Element, depth int) {
		common.Line(&out, depth, e.kind, e.id, &e.Props, e.visual)
		for index := range e.children {
			walk(&e.children[index], depth+1)
		}
	}
	for index := range f.roots {
		walk(&f.roots[index], 0)
	}
	return out.String()
}

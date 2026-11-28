package common

import "fmt"

// Visual is what an element holds, its params already bound. Describe stands for
// measuring and drawing.
type Visual interface {
	Describe() string
}

// ParamVisual is v1's: a stateless visual taking one element's params. A game
// writes its own by implementing it, with no registration.
type ParamVisual[P any] interface {
	Describe(params P) string
}

// Bound pairs a ParamVisual with one element's params, as v1's boundVisual does.
type Bound[P any] struct {
	Visual ParamVisual[P]
	Params P
}

func (b Bound[P]) Describe() string { return b.Visual.Describe(b.Params) }

type ImageParams struct{ Path string }

type Image struct{}

func (Image) Describe(p ImageParams) string { return "image " + p.Path }

type LabelParams struct {
	Text string
	Size float32
}

type Label struct{}

func (Label) Describe(p LabelParams) string { return fmt.Sprintf("label %q %v", p.Text, p.Size) }

type PanelParams struct{ Tint uint32 }

type Panel struct{}

func (Panel) Describe(p PanelParams) string { return fmt.Sprintf("panel #%08x", p.Tint) }

// Durability stands for a visual of the game's own, which ui knows nothing of.
type DurabilityParams struct{ Ratio float32 }

type Durability struct{}

func (Durability) Describe(p DurabilityParams) string { return fmt.Sprintf("durability %v", p.Ratio) }

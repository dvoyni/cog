package ui

import "github.com/dvoyni/cog/libs/m"

// interactions is the Interactions ui installs, with the trees it reads.
type interactions[ID comparable] struct {
	// drawing is what is drawn, which ui's own draw task reads as any reader of
	// Interactions does.
	drawing drawingState[ID]
}

// Rect answers the rectangle of the first element with id in the trees last laid
// out, and whether there is one.
func (i *interactions[ID]) Rect(id ID) (m.Rect, bool) {
	for index := range i.drawing.trees {
		if rect, ok := i.drawing.trees[index].elements.Rect(id); ok {
			return rect, true
		}
	}
	return m.Rect{}, false
}

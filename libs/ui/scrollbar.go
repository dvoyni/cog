package ui

// scrollbar is what shows where a scroll area is along one axis, and moves it.
type scrollbar[I comparable, M, D, T any] struct {
	// track and thumb are the elements it is made of, nil where the area was given none.
	track *declaredElement[I, M, D, T]
	thumb *declaredElement[I, M, D, T]
}

// isShown is whether it shows, as it does where the last layout found something to scroll along the
// axis.
func (scrollbar *scrollbar[I, M, D, T]) isShown() bool {
	return scrollbar.track != nil && !scrollbar.track.isLeftOut
}

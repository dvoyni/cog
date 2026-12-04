package input

// PointerKind is what drove a window's pointer: a mouse or touch.
type PointerKind uint8

const (
	// PointerKindMouse is a mouse, the zero PointerKind.
	PointerKindMouse PointerKind = iota
	// PointerKindTouch is touch, which a finger mouse is.
	PointerKindTouch
)

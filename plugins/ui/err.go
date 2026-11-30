package ui

// ReportKind names what kind of mistake a Report is, for a test to name the
// reports it expects.
type ReportKind uint8

const (
	// ReportKindDeclaredOutsideEvent is a root added, or a camera given, while no
	// update is declaring: by a task not hung off DeclareEvent, or by one not
	// joined to it that runs before its Ready or once layout has begun. The root
	// or the camera is refused. It is reported once for each tree.
	ReportKindDeclaredOutsideEvent ReportKind = iota + 1
	// ReportKindLayerNotTaken is an element with a visual on a layer its tree's
	// camera does not take, which is not drawn. It is reported once for each tree
	// and layer.
	ReportKindLayerNotTaken
	// ReportKindCameraUneven is a tree's camera that is turned, mirrored, or shows
	// different pixels to a unit on X and Y, whose trees are laid out at the X scale
	// and in floating point. It is reported once for the first tree given it.
	ReportKindCameraUneven
)

// Report is a mistake ui found while running and carried past, logged through the
// kernel's LogErrOnce, so each is logged once for its subject, and typed, so a
// test can tell which it is.
type Report struct {
	Kind ReportKind
	Err  error
}

// Error answers the report's message.
func (r Report) Error() string { return r.Err.Error() }

// Unwrap answers the report's error.
func (r Report) Unwrap() error { return r.Err }

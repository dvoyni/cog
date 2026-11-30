package ui

import "errors"

// ErrScrollAreaWithoutID is Tree.AppendReports' report of an element that scrolls and has no
// ID. It stays at its start, since nothing can tell where it is to be.
var ErrScrollAreaWithoutID = errors.New("ui: an element with no ID scrolls: it needs one, and stays at its start without it")

// ErrFocusKeeperWithoutID is Tree.AppendReports' report of an element that is to keep focus
// inside it and has no ID. It keeps none, since nothing can tell it from one declared before.
var ErrFocusKeeperWithoutID = errors.New("ui: an element with no ID is to keep focus inside it: it needs one, and keeps none without it")

package ui

import (
	"slices"
	"time"

	"github.com/dvoyni/cog/libs/m"
)

// HoverTracker keeps what the pointer rests on, or what has focus, and for how long, so that a
// game knows when to show a tooltip. The game holds it, calls Update once an update, in
// ReactEvent, and asks Hovered as it declares. The zero HoverTracker is ready, and shows things
// at once.
type HoverTracker[ID comparable] struct {
	// Dwell is how long the pointer rests on something, or focus on it, until it is shown, zero
	// for not at all. It is meant to be set once.
	Dwell time.Duration

	// subject is what was rested on as of the last Update, restTime how long it has been, and
	// isDoneWaiting whether that was once long enough, which a move straight to another element
	// or another fallback leaves so.
	subject       hoverSubject[ID]
	restTime      time.Duration
	isDoneWaiting bool
	// fallback and fallbackPosition are what SetFallbackTooltip was given last.
	fallback         string
	fallbackPosition m.Vec2
}

// Update takes what is rested on from interactions, the update's, and counts timePassed, the
// time since the last Update, towards the dwell where it is what it was. In ReactEvent, what
// Hovered then answers is the update's own.
//
// While focus is in use, as Interactions.FocusInUse says, it is the element that has focus, and
// otherwise what the pointer is on, a part of an element, as its scrollbar, not being it. Where the
// pointers of several windows are each on an element, the last told of counts.
//
// Moving straight from one element to another shows the other at once where the first was
// shown, and restarts the dwell otherwise, so that crossing a row of them shows nothing.
// Leaving every element, as in a gap between two, has the next wait the dwell out again.
func (tracker *HoverTracker[ID]) Update(interactions Interactions[ID], timePassed time.Duration) {
	var subject hoverSubject[ID]
	id, isFocusInUse := interactions.FocusInUse()
	switch {
	case isFocusInUse:
		subject.id = m.Some(id)
	case tracker.fallback != "":
		subject.fallback = tracker.fallback
		subject.position = tracker.fallbackPosition
	default:
		for _, interaction := range slices.Backward(interactions.All()) {
			if interaction.Kind == InteractionHover && interaction.Part == PartNone {
				subject.id = m.Some(interaction.ID)
				break
			}
		}
	}
	switch {
	case subject.isEmpty() || subject.isFallback() != tracker.subject.isFallback():
		// What a fallback lies on is often an element that covers the scene, with no tooltip
		// of its own. The time the pointer spends on that must not spare a fallback its dwell.
		tracker.isDoneWaiting = false
		tracker.restTime = 0
	case subject != tracker.subject:
		tracker.restTime = 0
	default:
		tracker.restTime += timePassed
	}
	tracker.isDoneWaiting = tracker.isDoneWaiting || tracker.restTime >= tracker.Dwell
	tracker.subject = subject
}

// Hovered answers whether an element with id is rested on and the dwell is over, as Update
// says. By the pointer none is while there is a fallback.
func (tracker *HoverTracker[ID]) Hovered(id ID) bool {
	return tracker.isDoneWaiting && tracker.subject.id == m.Some(id)
}

// SetFallbackTooltip says what the pointer is on where that is no element, as a sprite the
// game draws and tests the pointer against itself. It counts from the next Update. An empty
// text is for nothing: the game sets it as the pointer leaves, and as an element comes to
// lie over the sprite, which the tracker cannot tell.
//
// text is the tooltip's, and tells one fallback from another: with another text the pointer
// has moved on, as from one element to another. position is where the tooltip goes, in
// whatever units the game likes: FallbackTooltip answers it as it was set last, so a tooltip
// that is shown follows the pointer. The dwell counts only while it stays the same, as
// nothing tells how far a fallback reaches.
//
// A fallback goes before any element under the pointer, as that is often one that covers
// the whole scene. It counts for nothing while focus is in use. Going from an element to a
// fallback, or back, waits the dwell out again.
func (tracker *HoverTracker[ID]) SetFallbackTooltip(text string, position m.Vec2) {
	tracker.fallback = text
	tracker.fallbackPosition = position
}

// FallbackTooltip answers the fallback's text and position once the pointer has rested on it
// for the dwell, and an empty text otherwise.
func (tracker *HoverTracker[ID]) FallbackTooltip() (text string, position m.Vec2) {
	if !tracker.isDoneWaiting || !tracker.subject.isFallback() {
		return "", m.Vec2{}
	}
	return tracker.subject.fallback, tracker.fallbackPosition
}

// hoverSubject is what is rested on: an element, a fallback or neither.
type hoverSubject[ID comparable] struct {
	id m.Maybe[ID]
	// fallback is the fallback's text, and position where it is, as what moves is not at
	// rest on it.
	fallback string
	position m.Vec2
}

// isEmpty is whether it is neither.
func (subject *hoverSubject[ID]) isEmpty() bool {
	return !subject.id.Present() && !subject.isFallback()
}

// isFallback is whether the pointer is on a fallback.
func (subject *hoverSubject[ID]) isFallback() bool { return subject.fallback != "" }

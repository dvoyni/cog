package ui

import (
	"slices"
	"time"

	"github.com/dvoyni/cog/libs/m"
)

// HoverTracker keeps what the pointer rests on and for how long, so that a game knows when
// to show a tooltip. The game holds it, calls Update once an update, in ReactEvent, and asks
// Hovered as it declares. The zero HoverTracker is ready, and shows things at once.
type HoverTracker[ID comparable] struct {
	// Dwell is how long the pointer rests on something until it is shown, zero for not at
	// all. It is meant to be set once.
	Dwell time.Duration

	// subject is what the pointer was on as of the last Update, restTime how long it has
	// rested there, and isDoneWaiting whether that was once long enough, which a move
	// straight to another element or another fallback leaves so.
	subject       hoverSubject[ID]
	restTime      time.Duration
	isDoneWaiting bool
	// fallback and fallbackPosition are what SetFallbackTooltip was given last.
	fallback         string
	fallbackPosition m.Vec2
}

// Update takes what the pointer is on from interactions, the update's, and counts
// timePassed, the time since the last Update, towards the dwell where the pointer has stayed
// there. In ReactEvent, what Hovered then answers is the update's own. Where the pointers of
// several windows are each on an element, the last told of counts.
//
// Moving straight from one element to another shows the other at once where the first was
// shown, and restarts the dwell otherwise, so that crossing a row of them shows nothing.
// Leaving every element, as in a gap between two, has the next wait the dwell out again.
func (tracker *HoverTracker[ID]) Update(interactions Interactions[ID], timePassed time.Duration) {
	var subject hoverSubject[ID]
	if tracker.fallback != "" {
		subject.fallback = tracker.fallback
		subject.position = tracker.fallbackPosition
	} else {
		for _, interaction := range slices.Backward(interactions.All()) {
			if interaction.Kind == InteractionHover {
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

// Hovered answers whether the pointer is on an element with id and is done waiting, as
// Update says. It is on none while there is a fallback.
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
// the whole scene. Going from an element to a fallback, or back, waits the dwell out again.
func (tracker *HoverTracker[ID]) SetFallbackTooltip(text string, position m.Vec2) {
	tracker.fallback = text
	tracker.fallbackPosition = position
}

// FallbackTooltip answers the fallback's text and position once the pointer is done waiting
// on it, and an empty text otherwise.
func (tracker *HoverTracker[ID]) FallbackTooltip() (text string, position m.Vec2) {
	if !tracker.isDoneWaiting || !tracker.subject.isFallback() {
		return "", m.Vec2{}
	}
	return tracker.subject.fallback, tracker.fallbackPosition
}

// hoverSubject is what a pointer is on: an element, a fallback or neither.
type hoverSubject[ID comparable] struct {
	id m.Maybe[ID]
	// fallback is the fallback's text, and position where it is, as what moves is not at
	// rest on it.
	fallback string
	position m.Vec2
}

// isEmpty is whether the pointer is on neither.
func (subject *hoverSubject[ID]) isEmpty() bool {
	return !subject.id.Present() && !subject.isFallback()
}

// isFallback is whether the pointer is on a fallback.
func (subject *hoverSubject[ID]) isFallback() bool { return subject.fallback != "" }

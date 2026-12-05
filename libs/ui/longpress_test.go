package ui_test

import (
	"testing"
	"time"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/libs/ui"
)

// newLongPressingPlayer answers a player whose interface tells of a long press after 400 ms, and
// whose updates each take 100 ms.
func newLongPressingPlayer(t *testing.T) *player {
	player := newPlayer(t)
	player.state.SetLongPressTime(400 * time.Millisecond)
	player.timePassed = 100 * time.Millisecond
	return player
}

func TestAHoldKeptStillForTheLongPressTimeIsALongPressAndNoClick(t *testing.T) {
	trees := placeBoxes(2)
	for _, button := range []ui.PointerButton{ui.ButtonLeft, ui.ButtonRight} {
		player := newLongPressingPlayer(t)
		withButton := func(made interaction) interaction {
			made.Button = button
			return made
		}
		player.press(button, 5, 5)
		player.expect(player.update(trees), withButton(makeInteraction(1, ui.InteractionDown, 5, 5)))
		player.moveTo(8, 7)
		for range 3 {
			player.expect(player.update(trees))
		}

		// Within the threshold still, and wherever it is now.
		player.moveTo(9, 5)
		player.expect(player.update(trees), withButton(makeInteraction(1, ui.InteractionLongPress, 9, 5)))
		player.expect(player.update(trees))

		player.release(button, 9, 5)
		player.expect(player.update(trees), withButton(makeInteraction(1, ui.InteractionUp, 9, 5)))

		// The next click is a first.
		player.click(button, 5, 5)
		player.expect(player.update(trees),
			withButton(makeInteraction(1, ui.InteractionDown, 5, 5)),
			withButton(makeInteraction(1, ui.InteractionUp, 5, 5)),
			withButton(makeInteraction(1, ui.InteractionClick, 5, 5)),
		)
	}
}

// All that happened since the last update happened at one time, the release as long after the
// press as the update is.
func TestAHoldReleasedInTheUpdateItsTimeIsReachedIsALongPress(t *testing.T) {
	trees := placeBoxes(1)
	player := newLongPressingPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	player.update(trees)
	player.timePassed = 400 * time.Millisecond
	player.release(ui.ButtonLeft, 5, 5)
	player.expect(player.update(trees),
		makeInteraction(1, ui.InteractionLongPress, 5, 5),
		makeInteraction(1, ui.InteractionUp, 5, 5),
	)
}

func TestAHoldMovedPastTheThresholdBeforeTheTimeIsNoLongPress(t *testing.T) {
	player := newLongPressingPlayer(t)
	trees := placeBoxes(3)
	player.press(ui.ButtonLeft, 5, 5)
	player.update(trees)
	// Back within the threshold, it is too late.
	player.moveTo(5, 9.5)
	player.update(trees)
	player.moveTo(5, 5)
	for range 5 {
		player.expect(player.update(trees))
	}
	player.release(ui.ButtonLeft, 5, 5)
	player.expect(player.update(trees),
		makeInteraction(1, ui.InteractionUp, 5, 5),
		makeInteraction(1, ui.InteractionClick, 5, 5),
	)

	// A drag goes on as one, and ends as one.
	draggables := placeDraggables(3)
	press := m.Vec2{X: 5, Y: 5}
	player.press(ui.ButtonLeft, 5, 5)
	player.moveTo(15, 5)
	player.update(draggables)
	for range 5 {
		player.expect(player.update(draggables), makeDragInteraction(1, ui.InteractionDrag, 15, 5, press, m.Vec2{}, m.Some[gameID](2)))
	}
	player.release(ui.ButtonLeft, 15, 5)
	player.expect(player.update(draggables),
		makeDragInteraction(1, ui.InteractionDragEnd, 15, 5, press, m.Vec2{}, m.Some[gameID](2)),
		makeInteraction(1, ui.InteractionUp, 15, 5),
	)
}

func TestALongPressMovedPastTheThresholdDragsADraggableTarget(t *testing.T) {
	trees := placeDraggables(3)
	press := m.Vec2{X: 5, Y: 5}
	player := newLongPressingPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	player.update(trees)
	player.timePassed = 400 * time.Millisecond
	player.expect(player.update(trees), makeInteraction(1, ui.InteractionLongPress, 5, 5))

	player.moveTo(15, 5)
	player.expect(player.update(trees),
		makeDragInteraction(1, ui.InteractionDragStart, 15, 5, press, m.Vec2{}, m.Some[gameID](2)),
		makeDragInteraction(1, ui.InteractionDrag, 15, 5, press, m.Vec2{X: 10}, m.Some[gameID](2)),
	)
	player.release(ui.ButtonLeft, 25, 5)
	player.expect(player.update(trees),
		makeDragInteraction(1, ui.InteractionDragEnd, 25, 5, press, m.Vec2{X: 10}, m.Some[gameID](3)),
		makeInteraction(1, ui.InteractionUp, 25, 5),
	)

	// Moved off a target that is not draggable, its release clicks nothing still.
	boxes := placeBoxes(2)
	player.press(ui.ButtonLeft, 5, 5)
	player.update(boxes)
	player.expect(player.update(boxes), makeInteraction(1, ui.InteractionLongPress, 5, 5))
	player.moveTo(15, 5)
	player.update(boxes)
	player.release(ui.ButtonLeft, 5, 5)
	player.expect(player.update(boxes), makeInteraction(1, ui.InteractionUp, 5, 5))
}

func TestAHoldLostBeforeTheLongPressTimeIsCancelledAsAnyIs(t *testing.T) {
	trees := placeBoxes(1)
	player := newLongPressingPlayer(t)
	player.press(ui.ButtonLeft, 5, 5)
	player.update(trees)
	player.loseButton(ui.ButtonLeft)
	player.expect(player.update(trees), makeInteraction(1, ui.InteractionCancel, 5, 5))
	for range 5 {
		player.expect(player.update(trees))
	}
}

func TestNavigationsPressHeldIsNoLongPress(t *testing.T) {
	trees := placeBoxes(1)
	player := newLongPressingPlayer(t)
	player.settleFocus(player.requestFocus(1), trees)
	player.pressAction(ui.NavigationPress)
	player.update(trees)
	for range 5 {
		player.expect(player.update(trees))
	}
}

func TestWithTheLongPressTimeZeroAHoldIsNeverALongPress(t *testing.T) {
	trees := placeBoxes(1)
	player := newLongPressingPlayer(t)
	player.state.SetLongPressTime(0)
	player.press(ui.ButtonLeft, 5, 5)
	player.update(trees)
	player.timePassed = time.Hour
	player.expect(player.update(trees))
	player.release(ui.ButtonLeft, 5, 5)
	player.expect(player.update(trees),
		makeInteraction(1, ui.InteractionUp, 5, 5),
		makeInteraction(1, ui.InteractionClick, 5, 5),
	)

	expectPanic(t, "-1ns", func() { player.state.SetLongPressTime(-1) })
}

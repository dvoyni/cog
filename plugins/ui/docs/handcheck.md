# ui: hand check

What no test without a window shows. Each part runs `cmd/uidemo` in the repository with
the screen it names. The window stays open until you close it, so read a part's steps
first.

## Colour panels

1. Run `go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen panels`. A window
   titled `uidemo` opens, 960 by 640 points, dark blue-grey to its edges, without flicker.
2. Look at the top. A lighter bar runs across it, the same distance from the window's
   top and sides, and holds three panels in a row: red, green and blue. Red and blue are
   equally wide, and green twice as wide as either.
3. Look at the blue panel's upper right corner. A small yellow square covers it, sticking
   out of the panel above and to the right, over the bar, and nothing cuts it.
4. Look at the left, under the bar. A column holds eight rows of one width, each with a
   yellow square at its left and a green strip at its right. Each strip is longer than the
   one above it, and the last reaches almost to its yellow square.
5. Look at the middle. A grid of three by three fills all the room between the column and
   the box at the right, its cells equally large, red and blue in turn.
6. Look at the right. A tall box holds a white square in its exact middle, and a red one
   in its lower right corner, cut off at the box's edges and not showing past them.
7. Look closely at any panel's edges. They are sharp, with no blurred or half-lit line of
   pixels, at any display scale.
8. Drag the window's corner to make it larger and smaller. The bar stays as wide as the
   window, the grid takes the room that changes, the column and the box keep their widths,
   and the edges stay sharp.
9. Make the window half as wide. The three panels of the bar keep their shares, and the
   grid's columns stay equal.
10. Minimize the window and restore it. It shows what it showed before.
11. Close the window. The command ends by itself within a second.
12. Run the command with `-screen nosuch`. It opens no window, prints that no screen is
    named `nosuch`, with the names there are, and ends.

## Images

1. Run `go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen images`. A window
   opens with five rows of pictures from its upper left corner.
2. Look at the first row. It shows a yellow arrow to the right on a blue sky with a black
   outline, eight times, each over a grey panel that shows evenly around it: small; twice
   as large; squeezed into a square; whole inside a square, with grey above and below it;
   filling a square with its left and right sides cut off; pointing left; turned a little
   clockwise, its corners past the panel; and dark red.
3. Look at the second row. Four dice show one pip to four, with sharp texels. A fifth
   shows four pips with blurred edges.
4. Look at the third row. It shows panels with rounded corners: one that is corners alone;
   a wide one; one as wide whose corners are twice as large; an olive one around a green
   box, the same distance from it on every side; and one with nothing in its middle, which
   shows a blue box.
5. Look at the fourth row. It shows frames with a yellow stud in each corner, slanted
   stripes along each side and blue dots on paper in the middle: one that is four studs
   alone; a wide one; one whose studs, stripes and dots are twice as large; and one with
   nothing in its middle. The stripes run on along each side with no seam between tiles.
6. Look at the fifth row. An arrow, a panel, a frame and a square are all shades of grey,
   and a second arrow after them is in colour.
7. Make the window half as wide. The pictures keep their sizes, and those that stick out
   of the window are cut off at its edge.
8. Close the window. The command ends by itself within a second, having logged no error.

## States

1. Run `go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen states`. The window
   holds three lighter rows of cards, one under another, every card of one size: eight in
   the first two rows and four in the third. Each card holds a dark frame.
2. Look at the first row. From left to right its cards are grey-blue, dark grey, green,
   violet, turquoise, blue, near white and orange: the plain card, then one in each state,
   disabled, active, focused, hovered, pressed, editing and the demo's own. The first
   card's frame is empty, and each other holds one dark bar, a place further right than
   the bar of the card before.
3. Look at the frames of that row. Those of the last three cards, pressed, editing and the
   demo's own, are thick, and the rest thin. Every frame is as large as the others.
4. Look at the second row. It has the first row's colours and frames, though each card is
   in every state the one before it is in: the bars grow from none to seven.
5. Look at the third row, whose cards inherit hovered and active from it. The first card
   is turquoise with two bars, the second, without hovered, green with the first of them,
   and the third, in the demo's own state alone, orange with one bar far right and a thick
   frame.
6. Look at the third row's last card. It is turquoise with two bars, and from the middle
   of its bottom edge another card hangs, sticking out of the row, that is grey-blue with
   no bar: what floats takes no state of its anchor's.

## Labels

1. Run `go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen labels`. A window titled
   `uidemo` opens, 960 by 640 points, with white and yellow text on dark boxes.
2. Look at the box at the top left. It is 300 points wide and holds three rows as wide as
   each other: `Sword` and `Healing potion` on one line each, and `A map of the northern
   marshes, torn along one edge` on several, its row taller by as much. No word is split, and
   nothing sticks out of the box.
3. Look at the box under it. The first line reads `Markup: yellow red yellow`, with `red` in
   red and the two others in yellow. The second has a red and a blue word.
4. Look at `Outlined`. Its letters are white with an even red edge around each. `Shadowed`,
   under it, has a black shadow to its lower right.
5. Look at the two last lines of that box. The letters of `Letters apart` stand clearly apart,
   and the two green lines `Lines` and `apart` are twice as far from each other as the lines
   of the map's row.
6. Look at the yellow paragraph at the top right. It fills the width of its column and breaks
   between words.
7. Look at the boxes under it. `start` lies at the left of its box, `centre` in the middle,
   `end` at the right, and `the start, right to left` at the right. Each is halfway down its
   box. In the last box, 100 points wide, `a line cut by its box` starts at the left and is cut
   at the box's right edge.
8. Look at the last box. `Large`, `middling` and `small` stand on one line, whatever their
   sizes.
9. Drag the window's right edge slowly to the left and back. The paragraph takes more lines
   and fewer, what lies under it moves down and up, no word of it is split or shows past the
   window's edge, and no line flickers between two places.
10. Close the window. The command ends by itself within a second.

## Buttons

1. Run `go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen buttons`. The window is
   dark with a lighter box at the left, holding five buttons one under another, each with a
   name and `0`, and one at the right that says `the pointer is the interface's:` and `true`
   or `false`.
2. Move the pointer over a button, over the left box beside it and over the dark middle. The
   right box says `true` over the first two and `false` over the middle, and `false` with
   the pointer outside the window.
3. Press the left button on `plain` and hold it. The button darkens at once, and a line
   appears in the right box: `plain: down, button 0`, with where the pointer is.
4. Move the pointer off the button without releasing. It stays dark, and the right box says
   `true` over the dark middle too.
5. Release there. The button is light again, a line says `plain: up`, and its count is still
   `0`.
6. Click `plain` three times, fast. Its count is `3`, and each click added three lines, down,
   up and click, the box keeping the last twelve.
7. Click `plain` with the right button. Lines say `button 1`, and the count stays.
8. Click `disabled`, which is grey. Nothing changes, and no line appears.
9. Click `covered` on its blue part and then on the red square over its right end. The first
   counts, the second does nothing.
10. Click `under a film` on the green square over its right end. It counts.
11. Look at `cut`, which is cut off at the right, in the middle of its box. Click what shows
    of it, and then just right of where it is cut. The first counts, the second does not.
12. Press a button, hold it, and close the window with Alt+F4 or the like. The command ends
    by itself within a second.

## Focus

A gamepad, where there is one, does the steps' arrows with its d-pad. On macOS without cgo
add `-tags nofakecgo` to the command.

1. Run `go run github.com/dvoyni/cog/plugins/ui/cmd/uidemo -screen focus`. The window holds
   a grid of blue cells in three columns, `cell 1` to `cell 8`, the fifth grey and the last
   row short, a tall blue cell at its right, a cell `right: cell 1` under it, two green
   buttons, and a box at the right that reads `focus is on nothing`.
2. Press the arrow keys. Nothing changes.
3. Click `focus cell 1`. The box reads `focus is on cell 1` and `in: cell 1`, and no cell
   changes its colour.
4. Press the down arrow. `cell 1` turns violet, and focus stays on it.
5. Press the down arrow again. `cell 4` is violet instead, and the box lists `out: cell 1` and
   `in: cell 4`.
6. Press the right arrow. `cell 6` is violet: `cell 5` is disabled and passed over.
7. Press the right arrow. `tall` is violet. Press it again: focus stays.
8. Press the left arrow. Focus is on `cell 6`: of the two cells beside `tall`, the one whose
   middle is nearer to its middle.
9. Press the down arrow until focus moves no more. It ends on `right: cell 1`.
10. Press the right arrow. Focus is on `cell 1`.
11. Hold the down arrow. Focus moves at once, waits a little under half a second, and then
    moves on ten times a second until it is on `right: cell 1`.
12. Press Tab several times, slowly. Focus goes through the cells in the order of their
    numbers, `cell 5` left out, then `right: cell 1`, `tall` and `cell 1` again. Backspace
    goes the other way.
13. Move the mouse. The violet cell turns blue. Press any arrow: the same cell is violet again,
    and focus has not moved.
14. Push W, A, S and D, or a gamepad's left stick. They move focus as the arrows do, a stick
    once it is pushed half way.
15. Click `clear the focus`. The box reads `focus is on nothing`, and the arrows do nothing.
16. Close the window. The command ends by itself within a second.
